#pragma once

#include "mycpptools/graph/directed_graph.hpp"
#include "mycpptools/source/function_info.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mycpptools::ast {

enum class AstNodeKind {
  FunctionDeclaration,
  ParameterDeclaration,
  VariableDeclaration,
  FieldDeclaration,
  RecordDeclaration,
  OtherDeclaration,

  CompoundStatement,
  DeclarationStatement,
  IfStatement,
  ConstexprIfStatement,
  SwitchStatement,
  CaseStatement,
  DefaultStatement,
  ForStatement,
  RangeForStatement,
  WhileStatement,
  DoStatement,
  ReturnStatement,
  BreakStatement,
  ContinueStatement,
  GotoStatement,
  IndirectGotoStatement,
  LabelStatement,
  TryStatement,
  CatchStatement,
  AsmStatement,
  CoroutineBodyStatement,
  CoReturnStatement,
  OtherStatement,

  LambdaExpression,
  ThrowExpression,
  CoAwaitExpression,
  CoYieldExpression,
  CallExpression,
  BinaryExpression,
  UnaryExpression,
  ConditionalExpression,
  CompileTimeConditionalExpression,
  DeclarationReferenceExpression,
  AddressOfLabelExpression,
  MemberExpression,
  CastExpression,
  LiteralExpression,
  OtherExpression,
};

enum class AstEdgeRole {
  Child,
  Declaration,
  Parameter,
  Body,
  Initializer,
  Condition,
  Increment,
  ThenBranch,
  ElseBranch,
  LeftOperand,
  RightOperand,
  Operand,
  Callee,
  Argument,
  ReturnValue,
  Range,
  LoopVariable,
  CaseValue,
  CaseRangeEnd,
  CaseBody,
  DefaultBody,
  LabelBody,
  LambdaBody,
  TryBody,
  Handler,
  CatchBody,
  ExceptionDeclaration,
  ThrownValue,
};

enum class ConstexprBranchSelection {
  Then,
  Else,
  Dependent,
};

enum class FunctionKind {
  Ordinary,
  Constructor,
  Destructor,
};

enum class InitializationKind { Copy, Direct, List };

enum class ExpressionForm {
  Subscript,
  Construct,
  InitializerList,
  ValueInitialize,
  OpaqueValue,
  This,
};

enum class ValueCategory { PrValue, LValue, XValue };

enum class OperandOrder { Unspecified, LeftToRight, RightToLeft, CalleeFirst };

enum class RangeLookup { Dependent, Array, Member, Adl };

struct DeclaredBinding {
  std::string Name;
  std::string Type;
  std::size_t Symbol;
};

struct ExceptionMatchType {
  // A known, non-arithmetic type has no arithmetic key. A dependent type
  // has no ExceptionMatchType metadata at all.
  std::optional<std::string> ArithmeticKey;
};

struct RangeForSemantics {
  bool BeginMayThrow = false;
  bool EndMayThrow = false;
  bool ConditionMayThrow = false;
  bool ElementMayThrow = false;
  bool IncrementMayThrow = false;
  RangeLookup Lookup = RangeLookup::Dependent;
  std::string ArrayBound = {};
  std::string RangeType = {};
  std::string BeginType = {};
  std::string EndType = {};
  bool HasDependentArrayBound = false;
};

[[nodiscard]] std::string_view toString(AstNodeKind Kind) noexcept;
[[nodiscard]] std::string_view toString(AstEdgeRole Role) noexcept;

struct AstNodeMetadata {
  // Exact parser node name for presentation and diagnostics only. Analysis
  // code must use AstNodeKind instead of interpreting this string.
  std::string ConcreteKind;
  std::optional<std::string> Name;
  std::optional<std::string> QualifiedName;
  std::optional<std::string> TypeName;
  std::optional<std::string> Value;
  std::optional<std::string> Operator;
  std::optional<std::string> TargetLabel;
  std::vector<std::string> TargetLabels;
  std::optional<std::string> CaseLabel;
  std::optional<std::string> ExceptionType;
  std::optional<ConstexprBranchSelection> ConstexprSelection;
  std::optional<bool> KnownConditionalOutcome = {};
  std::optional<RangeForSemantics> RangeFor;
  std::optional<source::SourceRange> Source;
  FunctionKind FunctionCategory = FunctionKind::Ordinary;
  bool IsAsmGoto = false;
  bool IsCatchAll = false;
  bool IsTransparent = false;
  bool HasVoidType = false;
  bool MayThrow = false;
  bool DoesNotReturn = false;
  bool ChildrenAreUnevaluated = false;
  std::optional<std::size_t> Symbol = {};
  std::optional<InitializationKind> Initialization = {};
  std::optional<ExpressionForm> Form = {};
  std::string Declarator = {};
  std::string SemanticSpelling = {};
  bool IsEmptyStatement = false;
  ValueCategory Category = ValueCategory::PrValue;
  std::string ArrayExtent = {};
  bool FillsRemainingElements = false;
  std::optional<std::size_t> OpaqueIdentity = {};
  OperandOrder EvaluationOrder = OperandOrder::Unspecified;
  std::vector<DeclaredBinding> Bindings = {};
  bool BindingsMayThrow = false;
  bool IsNonThrowingFunction = false;
  bool IsFunctionDesignator = false;
  std::string ExplicitCastType = {};
  std::optional<ExceptionMatchType> ExceptionMatch = {};
  bool CatchCopiesObject = false;
  bool CatchCopyMayThrow = false;
};

struct AstNodeDisplay {
  std::string Label;
  std::string SourceSnippet = {};
  std::string ExpressionSnippet = {};
};

struct AstNode {
  AstNodeKind Kind;
  AstNodeMetadata Metadata;
  AstNodeDisplay Display;
};

struct AstEdge {
  AstEdgeRole Role;
  std::size_t Ordinal;
};

using AstGraph = graph::DirectedGraph<AstNode, AstEdge>;
using AstNodeId = AstGraph::NodeId;
using AstEdgeId = AstGraph::EdgeId;

class FunctionAstGraph {
public:
  // Throws std::invalid_argument unless Graph is a rooted AST tree whose root
  // is a function declaration and whose child ordinals are contiguous.
  FunctionAstGraph(source::FunctionInfo Function, AstGraph Graph);

  [[nodiscard]] const source::FunctionInfo &function() const noexcept;
  [[nodiscard]] const AstGraph &graph() const noexcept;

private:
  source::FunctionInfo Function;
  AstGraph Graph;
};

using FunctionAstGraphs = std::vector<FunctionAstGraph>;

} // namespace mycpptools::ast
