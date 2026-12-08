#include "clang_ast_mapper.hpp"

#include "clang_ast_classifier.hpp"
#include "function_identity.hpp"

#include "clang/AST/ASTContext.h"
#include "clang/AST/ASTTypeTraits.h"
#include "clang/AST/Attr.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/ExprConcepts.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Index/USRGeneration.h"
#include "clang/Lex/Lexer.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/raw_ostream.h"

#include <string>
#include <utility>

namespace mycpptools::clang_frontend {

static bool isKnownNothrow(const clang::FunctionDecl &Callee) {
  if (Callee.hasAttr<clang::NoThrowAttr>())
    return true;
  const auto *Type = Callee.getType()->getAs<clang::FunctionProtoType>();
  if (!Type)
    return false;
  const auto Spec = Type->getExceptionSpecType();
  return !clang::isUnresolvedExceptionSpec(Spec) &&
         Spec != clang::EST_Unparsed && Type->isNothrow();
}

static std::optional<bool>
knownConditionalOutcome(const clang::ConditionalOperator &Conditional,
                        const clang::ASTContext &Context) {
  const auto &Condition = *Conditional.getCond();
  if (Condition.isValueDependent() || Condition.isTypeDependent() ||
      Condition.HasSideEffects(Context))
    return std::nullopt;
  clang::Expr::EvalResult Result;
  if (Condition.EvaluateAsInt(Result, Context) && !Result.HasSideEffects &&
      !Result.HasUndefinedBehavior)
    return Result.Val.getInt().getBoolValue();
  return std::nullopt;
}

static bool containsPotentiallyThrowingOperation(const clang::Stmt *Statement,
                                                 clang::ASTContext &Context) {
  if (Statement == nullptr)
    return false;

  if (const auto *Default = llvm::dyn_cast<clang::CXXDefaultArgExpr>(Statement))
    return containsPotentiallyThrowingOperation(Default->getExpr(), Context);
  if (const auto *Default =
          llvm::dyn_cast<clang::CXXDefaultInitExpr>(Statement))
    return containsPotentiallyThrowingOperation(Default->getExpr(), Context);

  if (const auto *Call = llvm::dyn_cast<clang::CallExpr>(Statement)) {
    if (Call->isUnevaluatedBuiltinCall(Context))
      return false;
    const clang::FunctionDecl *Callee = Call->getDirectCallee();
    if (!Callee || !isKnownNothrow(*Callee))
      return true;
  }
  if (const auto *Construction =
          llvm::dyn_cast<clang::CXXConstructExpr>(Statement);
      Construction && !isKnownNothrow(*Construction->getConstructor()))
    return true;
  if (llvm::isa<clang::CXXNewExpr, clang::CXXDeleteExpr,
                clang::CXXDynamicCastExpr, clang::CXXThrowExpr>(Statement))
    return true;
  if (const auto *TypeId = llvm::dyn_cast<clang::CXXTypeidExpr>(Statement))
    return TypeId->isPotentiallyEvaluated();
  if (llvm::isa<clang::OffsetOfExpr, clang::UnaryExprOrTypeTraitExpr,
                clang::ExpressionTraitExpr, clang::CXXUuidofExpr,
                clang::CXXNoexceptExpr, clang::RequiresExpr>(Statement))
    return false;

  for (const clang::Stmt *Child : Statement->children()) {
    if (containsPotentiallyThrowingOperation(Child, Context))
      return true;
  }
  return false;
}

ClangAstMapper::ClangAstMapper(clang::ASTContext &Context) : Context(Context) {}

std::size_t
ClangAstMapper::symbolFor(const clang::ValueDecl &Declaration) const {
  return Symbols.try_emplace(Declaration.getCanonicalDecl(), Symbols.size())
      .first->second;
}

static clang::PrintingPolicy
graphPrintingPolicy(const clang::ASTContext &Context) {
  auto Policy = Context.getPrintingPolicy();
  Policy.AnonymousTagLocations = false;
  return Policy;
}

static clang::PrintingPolicy
graphTypePrintingPolicy(const clang::ASTContext &Context) {
  auto Policy = graphPrintingPolicy(Context);
  // Preserve the existing type and signature spelling in graph labels.
  Policy.UseVoidForZeroParams = true;
  Policy.Bool = false;
  return Policy;
}

static std::optional<ast::ExceptionMatchType>
exceptionMatchType(clang::QualType Type, const clang::ASTContext &Context) {
  Type = Type.getNonReferenceType().getCanonicalType().getUnqualifiedType();
  if (Type->isDependentType())
    return std::nullopt;
  ast::ExceptionMatchType Match;
  if (Type->isBuiltinType() &&
      (Type->isIntegerType() || Type->isRealFloatingType()))
    Match.ArithmeticKey = Type.getAsString(graphTypePrintingPolicy(Context));
  return Match;
}

static std::string printExpression(const clang::Expr &Expression,
                                   const clang::ASTContext &Context) {
  std::string Text;
  llvm::raw_string_ostream Output(Text);
  Expression.printPretty(Output, nullptr, graphPrintingPolicy(Context));
  return Text;
}

static llvm::StringRef contextualMacro(clang::SourceLocation Location,
                                       const clang::ASTContext &Context) {
  const auto &Sources = Context.getSourceManager();
  while (Location.isMacroID()) {
    const auto Name = clang::Lexer::getImmediateMacroName(
        Location, Sources, Context.getLangOpts());
    if (Name == "__FILE__" || Name == "__BASE_FILE__" ||
        Name == "__FILE_NAME__" || Name == "__DATE__" || Name == "__TIME__" ||
        Name == "__TIMESTAMP__")
      return Name;
    Location = Sources.getImmediateMacroCallerLoc(Location);
  }
  return {};
}

static llvm::StringRef contextualLiteral(const clang::Expr &Expression,
                                         const clang::ASTContext &Context) {
  const auto *String = llvm::dyn_cast<clang::StringLiteral>(&Expression);
  if (!String)
    return {};
  for (unsigned Index = 0; Index < String->getNumConcatenated(); ++Index) {
    const auto Name = contextualMacro(String->getStrTokenLoc(Index), Context);
    if (!Name.empty())
      return Name;
  }
  return {};
}

static std::string arrayBound(const clang::ConstantArrayType &Array) {
  llvm::SmallString<32> Bound;
  Array.getSize().toString(Bound, 10, false);
  return Bound.str().str();
}

static void mapExpressionForm(const clang::Expr &Expression,
                              clang::ASTContext &Context,
                              ast::AstNodeMetadata &Metadata) {
  Metadata.HasVoidType = Expression.getType()->isVoidType();
  if (Expression.isLValue())
    Metadata.Category = ast::ValueCategory::LValue;
  else if (Expression.isXValue())
    Metadata.Category = ast::ValueCategory::XValue;
  if (const auto *List = llvm::dyn_cast<clang::InitListExpr>(&Expression)) {
    Metadata.Form = ast::ExpressionForm::InitializerList;
    if (const auto *Array = Context.getAsConstantArrayType(List->getType()))
      Metadata.ArrayExtent = arrayBound(*Array);
    Metadata.FillsRemainingElements = List->hasArrayFiller();
  } else if (llvm::isa<clang::ImplicitValueInitExpr>(&Expression))
    Metadata.Form = ast::ExpressionForm::ValueInitialize;
  else if (llvm::isa<clang::ArraySubscriptExpr>(&Expression))
    Metadata.Form = ast::ExpressionForm::Subscript;
  else if (llvm::isa<clang::CXXConstructExpr>(&Expression))
    Metadata.Form = ast::ExpressionForm::Construct;
  else if (llvm::isa<clang::OpaqueValueExpr>(&Expression))
    Metadata.Form = ast::ExpressionForm::OpaqueValue;
  else if (llvm::isa<clang::CXXThisExpr>(&Expression))
    Metadata.Form = ast::ExpressionForm::This;
}

static void mapRangeBounds(const clang::Expr &Initializer,
                           clang::ASTContext &Context,
                           ast::RangeForSemantics &Result) {
  const auto Type = Initializer.getType();
  if (const auto *Array = Context.getAsConstantArrayType(Type)) {
    Result.Lookup = ast::RangeLookup::Array;
    Result.ArrayBound = arrayBound(*Array);
  } else if (const auto *Dependent =
                 Context.getAsDependentSizedArrayType(Type)) {
    Result.Lookup = ast::RangeLookup::Array;
    Result.HasDependentArrayBound = true;
    if (Dependent->getSizeExpr())
      Result.ArrayBound = printExpression(*Dependent->getSizeExpr(), Context);
  }

  if (Result.Lookup == ast::RangeLookup::Array) {
    const auto *Array = Context.getAsArrayType(Type);
    Result.BeginType = Context.getPointerType(Array->getElementType())
                           .getAsString(graphTypePrintingPolicy(Context));
    Result.EndType = Result.BeginType;
  }
}

static ast::RangeForSemantics
mapRangeFor(const clang::CXXForRangeStmt &RangeFor,
            clang::ASTContext &Context) {
  ast::RangeForSemantics Result;
  const auto *Begin = RangeFor.getBeginStmt();
  const auto *End = RangeFor.getEndStmt();
  const auto *Condition = RangeFor.getCond();
  const auto *Increment = RangeFor.getInc();
  const auto *LoopVariable = RangeFor.getLoopVariable();
  Result.BeginMayThrow = containsPotentiallyThrowingOperation(Begin, Context);
  Result.EndMayThrow = containsPotentiallyThrowingOperation(End, Context);
  Result.ConditionMayThrow =
      containsPotentiallyThrowingOperation(Condition, Context);
  Result.ElementMayThrow =
      containsPotentiallyThrowingOperation(RangeFor.getLoopVarStmt(), Context);
  Result.IncrementMayThrow =
      containsPotentiallyThrowingOperation(Increment, Context);

  const auto *Initializer = RangeFor.getRangeInit();
  mapRangeBounds(*Initializer, Context, Result);
  if (const auto *Range = RangeFor.getRangeStmt()) {
    Result.RangeType = llvm::cast<clang::VarDecl>(Range->getSingleDecl())
                           ->getType()
                           .getAsString(graphTypePrintingPolicy(Context));
  } else {
    const auto Type = Initializer->getType();
    Result.RangeType =
        (Initializer->isLValue() ? Context.getLValueReferenceType(Type)
                                 : Context.getRValueReferenceType(Type))
            .getAsString(graphTypePrintingPolicy(Context));
  }

  if (Begin && End) {
    const auto *BeginVar = llvm::cast<clang::VarDecl>(Begin->getSingleDecl());
    const auto *EndVar = llvm::cast<clang::VarDecl>(End->getSingleDecl());
    Result.BeginType =
        BeginVar->getType().getAsString(graphTypePrintingPolicy(Context));
    Result.EndType =
        EndVar->getType().getAsString(graphTypePrintingPolicy(Context));
    if (Result.Lookup != ast::RangeLookup::Array && BeginVar->getInit()) {
      const auto *Call = BeginVar->getInit()->IgnoreImplicit();
      if (llvm::isa<clang::CXXMemberCallExpr>(Call))
        Result.Lookup = ast::RangeLookup::Member;
      else if (llvm::isa<clang::CallExpr>(Call))
        Result.Lookup = ast::RangeLookup::Adl;
    }
  }
  if (Result.Lookup == ast::RangeLookup::Dependent) {
    Result.BeginMayThrow |= !Begin;
    Result.EndMayThrow |= !End;
    Result.ConditionMayThrow |= !Condition;
    Result.ElementMayThrow |= !LoopVariable->getInit();
    Result.IncrementMayThrow |= !Increment;
  } else if (Result.Lookup == ast::RangeLookup::Array &&
             !LoopVariable->getInit()) {
    // Dependent array traversal itself uses built-in pointer operations.
    Result.ElementMayThrow |= !LoopVariable->getType()->isReferenceType() &&
                              LoopVariable->getType()->isDependentType();
  }
  return Result;
}

static ast::OperandOrder
operatorOperandOrder(const clang::CXXOperatorCallExpr &Operator) {
  switch (Operator.getOperator()) {
  case clang::OO_Equal:
  case clang::OO_PlusEqual:
  case clang::OO_MinusEqual:
  case clang::OO_StarEqual:
  case clang::OO_SlashEqual:
  case clang::OO_PercentEqual:
  case clang::OO_CaretEqual:
  case clang::OO_AmpEqual:
  case clang::OO_PipeEqual:
  case clang::OO_LessLessEqual:
  case clang::OO_GreaterGreaterEqual:
    return ast::OperandOrder::RightToLeft;
  case clang::OO_LessLess:
  case clang::OO_GreaterGreater:
  case clang::OO_Subscript:
  case clang::OO_ArrowStar:
  case clang::OO_AmpAmp:
  case clang::OO_PipePipe:
  case clang::OO_Comma:
    return ast::OperandOrder::LeftToRight;
  case clang::OO_Call:
    return ast::OperandOrder::LeftToRight;
  default:
    return ast::OperandOrder::Unspecified;
  }
}

ast::AstNode ClangAstMapper::makeNode(const clang::Decl &Declaration) const {
  ast::AstNodeMetadata Metadata;
  Metadata.ConcreteKind = Declaration.getDeclKindName();
  Metadata.Source = sourceRange(Declaration.getSourceRange());

  if (const auto *Named = llvm::dyn_cast<clang::NamedDecl>(&Declaration)) {
    const std::string Name = Named->getNameAsString();
    if (!Name.empty())
      Metadata.Name = Name;

    const std::string QualifiedName = Named->getQualifiedNameAsString();
    if (!QualifiedName.empty())
      Metadata.QualifiedName = QualifiedName;
  }

  if (const auto *Value = llvm::dyn_cast<clang::ValueDecl>(&Declaration)) {
    Metadata.TypeName =
        Value->getType().getAsString(graphTypePrintingPolicy(Context));
    Metadata.Symbol = symbolFor(*Value);
  }
  if (const auto *Variable = llvm::dyn_cast<clang::VarDecl>(&Declaration)) {
    Metadata.Declarator = Variable->getNameAsString();
    auto DeclaratorType = Variable->getType();
    if (const auto *Reference = DeclaratorType->getAs<clang::ReferenceType>();
        Reference && Reference->getPointeeType()->isArrayType())
      DeclaratorType = DeclaratorType.getCanonicalType();
    DeclaratorType.getAsStringInternal(Metadata.Declarator,
                                       graphPrintingPolicy(Context));
    if (const auto *Decomposition =
            llvm::dyn_cast<clang::DecompositionDecl>(Variable)) {
      Metadata.Declarator =
          Variable->getTypeSourceInfo()
              ? Variable->getTypeSourceInfo()->getType().getAsString(
                    graphPrintingPolicy(Context))
              : Variable->getType().getAsString(
                    graphTypePrintingPolicy(Context));
      Metadata.Declarator += " [";
      for (const auto *Binding : Decomposition->bindings()) {
        if (!Metadata.Bindings.empty())
          Metadata.Declarator += ", ";
        const auto Name = Binding->getNameAsString();
        Metadata.Declarator += Name;
        Metadata.Bindings.push_back(
            {Name,
             Binding->getType().getAsString(graphTypePrintingPolicy(Context)),
             symbolFor(*Binding)});
        const auto *Holding = Binding->getHoldingVar();
        Metadata.BindingsMayThrow |=
            containsPotentiallyThrowingOperation(Binding->getBinding(),
                                                 Context) ||
            (Holding && containsPotentiallyThrowingOperation(Holding->getInit(),
                                                             Context)) ||
            (!Binding->getBinding() && Variable->getType()->isDependentType());
      }
      Metadata.Declarator += "]";
    }
    switch (Variable->getInitStyle()) {
    case clang::VarDecl::CInit:
      Metadata.Initialization = ast::InitializationKind::Copy;
      break;
    case clang::VarDecl::CallInit:
      Metadata.Initialization = ast::InitializationKind::Direct;
      break;
    case clang::VarDecl::ListInit:
      Metadata.Initialization = ast::InitializationKind::List;
      break;
    case clang::VarDecl::ParenListInit:
      Metadata.Initialization = ast::InitializationKind::Direct;
      break;
    }
  }

  if (const auto *Function = llvm::dyn_cast<clang::FunctionDecl>(&Declaration))
    Metadata.IsNonThrowingFunction = isKnownNothrow(*Function);
  if (llvm::isa<clang::CXXConstructorDecl>(Declaration))
    Metadata.FunctionCategory = ast::FunctionKind::Constructor;
  else if (llvm::isa<clang::CXXDestructorDecl>(Declaration))
    Metadata.FunctionCategory = ast::FunctionKind::Destructor;

  std::string Label = Declaration.getDeclKindName();
  if (Metadata.Name) {
    Label += " ";
    Label += *Metadata.Name;
  }

  return ast::AstNode{classifyAstNode(Declaration), std::move(Metadata),
                      ast::AstNodeDisplay{std::move(Label)}};
}

ast::AstNode ClangAstMapper::makeNode(const clang::Stmt &Statement) const {
  ast::AstNodeMetadata Metadata;
  Metadata.ConcreteKind = Statement.getStmtClassName();
  Metadata.Source = sourceRange(Statement.getSourceRange());

  if (const auto *Expression = llvm::dyn_cast<clang::Expr>(&Statement)) {
    Metadata.TypeName =
        Expression->getType().getAsString(graphTypePrintingPolicy(Context));
    mapExpressionForm(*Expression, Context, Metadata);
  }

  const ast::AstNodeKind Kind = classifyAstNode(Statement);
  std::string Label = Statement.getStmtClassName();
  Metadata.IsEmptyStatement = llvm::isa<clang::NullStmt>(&Statement);

  Metadata.MayThrow =
      llvm::isa<clang::CallExpr, clang::CXXNewExpr, clang::CXXDeleteExpr,
                clang::CXXDynamicCastExpr>(Statement);
  if (const auto *Construction =
          llvm::dyn_cast<clang::CXXConstructExpr>(&Statement))
    Metadata.MayThrow = !isKnownNothrow(*Construction->getConstructor());
  if (const auto *List = llvm::dyn_cast<clang::InitListExpr>(&Statement))
    Metadata.MayThrow =
        containsPotentiallyThrowingOperation(List->getArrayFiller(), Context);
  if (const auto *Default =
          llvm::dyn_cast<clang::CXXDefaultArgExpr>(&Statement)) {
    Metadata.MayThrow = containsPotentiallyThrowingOperation(Default, Context);
    Metadata.SemanticSpelling = "default argument";
  }
  if (const auto *Default =
          llvm::dyn_cast<clang::CXXDefaultInitExpr>(&Statement)) {
    Metadata.MayThrow = containsPotentiallyThrowingOperation(Default, Context);
    Metadata.SemanticSpelling = "default member initializer";
  }
  if (const auto *Call = llvm::dyn_cast<clang::CallExpr>(&Statement)) {
    Metadata.EvaluationOrder = ast::OperandOrder::CalleeFirst;
    if (const auto *Operator = llvm::dyn_cast<clang::CXXOperatorCallExpr>(Call))
      Metadata.EvaluationOrder = operatorOperandOrder(*Operator);
    if (const clang::FunctionDecl *Callee = Call->getDirectCallee()) {
      Metadata.DoesNotReturn = Callee->isNoReturn();
      Metadata.MayThrow = !isKnownNothrow(*Callee);
      const std::string Name = Callee->getQualifiedNameAsString();
      if (!Name.empty()) {
        Metadata.Name = Name;
        Label += " ";
        Label += Name;
      }
    }
  }

  if (llvm::isa<clang::ArraySubscriptExpr>(&Statement))
    Metadata.EvaluationOrder = ast::OperandOrder::LeftToRight;
  Metadata.IsTransparent =
      llvm::isa<clang::ParenExpr, clang::ConstantExpr, clang::ExprWithCleanups>(
          Statement);
  Metadata.ChildrenAreUnevaluated =
      llvm::isa<clang::OffsetOfExpr, clang::UnaryExprOrTypeTraitExpr,
                clang::ExpressionTraitExpr, clang::CXXUuidofExpr,
                clang::CXXNoexceptExpr, clang::RequiresExpr>(Statement);
  if (const auto *TypeId = llvm::dyn_cast<clang::CXXTypeidExpr>(&Statement)) {
    Metadata.MayThrow = TypeId->isPotentiallyEvaluated();
    Metadata.ChildrenAreUnevaluated = !TypeId->isPotentiallyEvaluated();
  }
  if (const auto *Call = llvm::dyn_cast<clang::CallExpr>(&Statement);
      Call != nullptr && Call->isUnevaluatedBuiltinCall(Context)) {
    Metadata.MayThrow = false;
    Metadata.DoesNotReturn = false;
    Metadata.ChildrenAreUnevaluated = true;
  }

  if (const auto *LabelStatement =
          llvm::dyn_cast<clang::LabelStmt>(&Statement)) {
    const std::string Name = LabelStatement->getName();
    Metadata.Name = Name;
    Label += " ";
    Label += Name;
  } else if (const auto *Goto = llvm::dyn_cast<clang::GotoStmt>(&Statement)) {
    Metadata.TargetLabel = Goto->getLabel()->getNameAsString();
    Label += " ";
    Label += *Metadata.TargetLabel;
  } else if (const auto *Address =
                 llvm::dyn_cast<clang::AddrLabelExpr>(&Statement)) {
    Metadata.TargetLabel = Address->getLabel()->getNameAsString();
    Label += " ";
    Label += *Metadata.TargetLabel;
  }

  if (const auto *Catch = llvm::dyn_cast<clang::CXXCatchStmt>(&Statement)) {
    const auto *Declaration = Catch->getExceptionDecl();
    Metadata.IsCatchAll = Declaration == nullptr;
    if (Declaration) {
      const auto Type = Declaration->getType();
      Metadata.ExceptionType =
          Type.getAsString(graphTypePrintingPolicy(Context));
      Metadata.ExceptionMatch = exceptionMatchType(Type, Context);
      Metadata.CatchCopiesObject =
          !Type->isReferenceType() &&
          (Type->isRecordType() || Type->isDependentType());
      Metadata.CatchCopyMayThrow =
          Metadata.CatchCopiesObject &&
          (Type->isDependentType() || containsPotentiallyThrowingOperation(
                                          Declaration->getInit(), Context));
    } else {
      Metadata.ExceptionType = "...";
    }
  }
  if (const auto *Throw = llvm::dyn_cast<clang::CXXThrowExpr>(&Statement)) {
    if (const auto *Operand = Throw->getSubExpr())
      Metadata.ExceptionMatch = exceptionMatchType(Operand->getType(), Context);
  }

  if (const auto *Case = llvm::dyn_cast<clang::CaseStmt>(&Statement)) {
    std::string CaseLabel = sourceText(Case->getLHS()->getSourceRange());
    if (Case->getRHS() != nullptr) {
      CaseLabel += " ... ";
      CaseLabel += sourceText(Case->getRHS()->getSourceRange());
    }
    if (!CaseLabel.empty())
      Metadata.CaseLabel = std::move(CaseLabel);
  }

  if (const auto *If = llvm::dyn_cast<clang::IfStmt>(&Statement);
      If != nullptr && If->isConstexpr()) {
    const std::optional<const clang::Stmt *> Selected =
        If->getNondiscardedCase(Context);
    if (!Selected)
      Metadata.ConstexprSelection = ast::ConstexprBranchSelection::Dependent;
    else if (*Selected == If->getThen())
      Metadata.ConstexprSelection = ast::ConstexprBranchSelection::Then;
    else
      Metadata.ConstexprSelection = ast::ConstexprBranchSelection::Else;
  }

  const auto *Opaque = llvm::dyn_cast<clang::OpaqueValueExpr>(&Statement);
  if (const auto *Conditional =
          llvm::dyn_cast<clang::ConditionalOperator>(&Statement))
    Metadata.KnownConditionalOutcome =
        knownConditionalOutcome(*Conditional, Context);
  if (const auto *Conditional =
          llvm::dyn_cast<clang::BinaryConditionalOperator>(&Statement))
    Opaque = Conditional->getOpaqueValue();
  if (Opaque)
    Metadata.OpaqueIdentity =
        OpaqueValues.try_emplace(Opaque, OpaqueValues.size()).first->second;

  if (const auto *Choose = llvm::dyn_cast<clang::ChooseExpr>(&Statement)) {
    if (Choose->isConditionDependent())
      Metadata.ConstexprSelection = ast::ConstexprBranchSelection::Dependent;
    else if (Choose->isConditionTrue())
      Metadata.ConstexprSelection = ast::ConstexprBranchSelection::Then;
    else
      Metadata.ConstexprSelection = ast::ConstexprBranchSelection::Else;
  }

  if (const auto *Assembly = llvm::dyn_cast<clang::GCCAsmStmt>(&Statement)) {
    Metadata.IsAsmGoto = Assembly->isAsmGoto();
    for (unsigned Index = 0; Index < Assembly->getNumLabels(); ++Index)
      Metadata.TargetLabels.push_back(Assembly->getLabelName(Index).str());
  }

  if (const auto *RangeFor = llvm::dyn_cast<clang::CXXForRangeStmt>(&Statement))
    Metadata.RangeFor = mapRangeFor(*RangeFor, Context);

  if (const auto *Reference = llvm::dyn_cast<clang::DeclRefExpr>(&Statement)) {
    Metadata.Symbol = symbolFor(*Reference->getDecl());
    Metadata.IsFunctionDesignator =
        llvm::isa<clang::FunctionDecl>(Reference->getDecl());
    Metadata.QualifiedName = Reference->getDecl()->getQualifiedNameAsString();
    const std::string Name = Reference->getDecl()->getNameAsString();
    if (!Name.empty()) {
      Metadata.Name = Name;
      Label += " ";
      Label += Name;
    }
  } else if (const auto *Member =
                 llvm::dyn_cast<clang::MemberExpr>(&Statement)) {
    Metadata.Symbol = symbolFor(*Member->getMemberDecl());
    Metadata.Operator = Member->isArrow() ? "->" : ".";
    const std::string Name = Member->getMemberDecl()->getNameAsString();
    if (!Name.empty()) {
      Metadata.Name = Name;
      Label += " ";
      Label += Name;
    }
  } else if (const auto *Binary =
                 llvm::dyn_cast<clang::BinaryOperator>(&Statement)) {
    Metadata.Operator = Binary->getOpcodeStr().str();
    if (Binary->getOpcode() == clang::BO_Shl ||
        Binary->getOpcode() == clang::BO_Shr || Binary->isPtrMemOp())
      Metadata.EvaluationOrder = ast::OperandOrder::LeftToRight;
    Label += " ";
    Label += *Metadata.Operator;
  } else if (const auto *Unary =
                 llvm::dyn_cast<clang::UnaryOperator>(&Statement)) {
    Metadata.Operator =
        clang::UnaryOperator::getOpcodeStr(Unary->getOpcode()).str();
    Label += " ";
    Label += *Metadata.Operator;
    Metadata.SemanticSpelling = Unary->isPostfix() ? "postfix" : "prefix";
  } else if (const auto *Cast = llvm::dyn_cast<clang::CastExpr>(&Statement)) {
    Metadata.Operator = Cast->getCastKindName();
    if (const auto *Explicit = llvm::dyn_cast<clang::ExplicitCastExpr>(Cast))
      Metadata.ExplicitCastType = Explicit->getTypeAsWritten().getAsString(
          graphPrintingPolicy(Context));
    if (const auto *Named = llvm::dyn_cast<clang::CXXNamedCastExpr>(Cast))
      Metadata.SemanticSpelling = Named->getCastName();
    else if (llvm::isa<clang::CStyleCastExpr>(Cast))
      Metadata.SemanticSpelling = "c-style";
    else if (llvm::isa<clang::CXXFunctionalCastExpr>(Cast))
      Metadata.SemanticSpelling = "functional";
  } else if (Kind == ast::AstNodeKind::LiteralExpression) {
    const auto &Literal = llvm::cast<clang::Expr>(Statement);
    std::string Value;
    const auto Name = contextualLiteral(Literal, Context);
    if (Name.empty()) {
      Value = printExpression(Literal, Context);
    } else {
      const auto &Sources = Context.getSourceManager();
      Value = sourceText({Sources.getExpansionLoc(Literal.getBeginLoc()),
                          Sources.getExpansionLoc(Literal.getEndLoc())});
      if (Value.empty())
        Value = Name.str();
    }
    if (!Value.empty()) {
      Metadata.Value = Value;
      Label += " ";
      Label += Value;
    }
  }

  if (const auto *Expression = llvm::dyn_cast<clang::Expr>(&Statement);
      Expression && !Metadata.Form && Metadata.SemanticSpelling.empty() &&
      (Kind == ast::AstNodeKind::OtherExpression ||
       Kind == ast::AstNodeKind::LambdaExpression) &&
      Metadata.Source &&
      Metadata.Source->EndOffset - Metadata.Source->BeginOffset <= 256) {
    const auto &Sources = Context.getSourceManager();
    Metadata.SemanticSpelling =
        sourceText({Sources.getExpansionLoc(Expression->getBeginLoc()),
                    Sources.getExpansionLoc(Expression->getEndLoc())});
  }

  ast::AstNodeDisplay Display{std::move(Label)};
  const bool UsesSourceLabel =
      llvm::isa<clang::CompoundAssignOperator, clang::ReturnStmt>(Statement);
  const bool IsExpression = llvm::isa<clang::Expr>(Statement);
  if ((UsesSourceLabel || IsExpression) && Metadata.Source &&
      Metadata.Source->EndOffset - Metadata.Source->BeginOffset <= 80) {
    std::string Snippet = sourceText(Statement.getSourceRange());
    if (Snippet.size() <= 80 &&
        Snippet.find_first_of("\r\n") == std::string::npos) {
      if (UsesSourceLabel)
        Display.SourceSnippet = Snippet;
      if (IsExpression)
        Display.ExpressionSnippet = std::move(Snippet);
    }
  }
  return ast::AstNode{Kind, std::move(Metadata), std::move(Display)};
}

ast::AstEdgeRole ClangAstMapper::edgeRole(const clang::DynTypedNode &Parent,
                                          const clang::Decl &Child) const {
  return classifyAstEdge(Parent, Child);
}

ast::AstEdgeRole ClangAstMapper::edgeRole(const clang::DynTypedNode &Parent,
                                          const clang::Stmt &Child) const {
  return classifyAstEdge(Parent, Child);
}

source::FunctionInfo
ClangAstMapper::makeFunctionInfo(const clang::FunctionDecl &Function) const {
  std::string Name = Function.getNameAsString();
  if (Name.empty())
    Name = "<anonymous>";

  std::string QualifiedName = Function.getQualifiedNameAsString();
  if (QualifiedName.empty())
    QualifiedName = Name;

  std::string Signature =
      Function.getType().getAsString(graphTypePrintingPolicy(Context));

  llvm::SmallString<128> Usr;
  const bool HasUsr = !clang::index::generateUSRForDecl(&Function, Usr);
  const clang::SourceManager &Sources = Context.getSourceManager();
  const clang::SourceLocation Location =
      Sources.getExpansionLoc(Function.getLocation());
  const std::optional<std::size_t> ExpansionOffset =
      Location.isValid()
          ? std::optional<std::size_t>(Sources.getFileOffset(Location))
          : std::nullopt;
  const std::string FileName =
      Location.isValid() ? Sources.getFilename(Location).str() : std::string{};

  return source::FunctionInfo{
      makeFunctionId(HasUsr ? Usr.str().str() : std::string{}, QualifiedName,
                     FileName, ExpansionOffset),
      std::move(Name), std::move(QualifiedName), std::move(Signature),
      sourceRange(Function.getSourceRange())};
}

std::optional<source::SourceRange>
ClangAstMapper::sourceRange(clang::SourceRange Range) const {
  if (Range.isInvalid())
    return std::nullopt;

  const clang::SourceManager &Sources = Context.getSourceManager();
  clang::SourceLocation Begin = Sources.getExpansionLoc(Range.getBegin());
  clang::SourceLocation End = Sources.getExpansionLoc(Range.getEnd());
  if (Begin.isInvalid() || End.isInvalid())
    return std::nullopt;

  End =
      clang::Lexer::getLocForEndOfToken(End, 0, Sources, Context.getLangOpts());
  if (End.isInvalid() || Sources.getFileID(Begin) != Sources.getFileID(End) ||
      !Sources.isWrittenInMainFile(Begin) || !Sources.isWrittenInMainFile(End))
    return std::nullopt;

  return source::SourceRange{Sources.getFileOffset(Begin),
                             Sources.getFileOffset(End)};
}

std::string ClangAstMapper::sourceText(clang::SourceRange Range) const {
  if (Range.isInvalid())
    return {};

  const clang::SourceManager &Sources = Context.getSourceManager();
  bool Invalid = false;
  const llvm::StringRef Text =
      clang::Lexer::getSourceText(clang::CharSourceRange::getTokenRange(Range),
                                  Sources, Context.getLangOpts(), &Invalid);
  return Invalid ? std::string{} : Text.str();
}

} // namespace mycpptools::clang_frontend
