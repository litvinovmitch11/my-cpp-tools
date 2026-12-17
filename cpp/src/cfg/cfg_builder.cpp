#include "mycpptools/cfg/cfg_builder.hpp"

#include "cfg_expression.hpp"
#include "cfg_structure_builder.hpp"
#include "compact_cfg.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace mycpptools::cfg {

[[nodiscard]] static bool isConditionalExpression(ast::AstNodeKind Kind) {
  return Kind == ast::AstNodeKind::ConditionalExpression ||
         Kind == ast::AstNodeKind::CompileTimeConditionalExpression;
}

namespace {

struct BuildFailure {
  CfgBuildError Error;
};

struct FragmentExit {
  FragmentExit(CfgNodeId Source) : Source(Source) {}

  FragmentExit(CfgNodeId Source, CfgEdgeKind Kind,
               std::optional<ast::AstNodeId> AstOrigin)
      : Source(Source), Kind(Kind), AstOrigin(AstOrigin) {}

  CfgNodeId Source;
  CfgEdgeKind Kind = CfgEdgeKind::Flow;
  std::optional<ast::AstNodeId> AstOrigin;
  std::vector<CfgValueWrite> Writes;
};

struct FlowFragment {
  CfgNodeId Entry;
  std::vector<FragmentExit> Exits;
  std::optional<CfgValueId> Value = {};
};

struct ConditionFragment {
  CfgNodeId Entry;
  std::vector<FragmentExit> TrueExits;
  std::vector<FragmentExit> FalseExits;
  std::optional<CfgNodeId> Decision = {};
  bool CanBeTrue = false;
  bool CanBeFalse = false;

  [[nodiscard]] bool hasChoice() const noexcept {
    return Decision && CanBeTrue && CanBeFalse;
  }

  void enterThrough(const FlowFragment &Prefix) {
    Entry = Prefix.Entry;
    CanBeTrue = CanBeTrue && !Prefix.Exits.empty();
    CanBeFalse = CanBeFalse && !Prefix.Exits.empty();
  }
};

struct ConditionalOperands {
  ast::AstNodeId Selector;
  ast::AstNodeId Then;
  ast::AstNodeId Else;
};

struct SwitchTarget {
  CfgNodeId Node;
  CfgEdgeKind Kind;
  ast::AstNodeId Origin;
  std::string Label;
  std::optional<CfgBranchId> Branch;
};

struct SwitchScope {
  CfgNodeId Decision;
  bool HasCases;
  std::vector<SwitchTarget> Targets = {};
};

struct PendingLabelBranch {
  CfgNodeId Node;
  ast::AstNodeId Origin;
  std::string Label;
  CfgEdgeKind Kind;
};

struct ExceptionHandler {
  CfgNodeId Entry;
  ast::AstNodeId Origin;
  CfgBranchId Branch;
};

struct ExceptionScope {
  ast::AstNodeId Origin;
  std::optional<CfgBranchId> Owner;
  std::vector<ExceptionHandler> Handlers = {};
  std::optional<CfgNodeId> Dispatch = {};
  bool HasCatchAll = false;
};

class FunctionCfgBuilder {
public:
  explicit FunctionCfgBuilder(const ast::FunctionAstGraph &FunctionGraph)
      : FunctionGraph(FunctionGraph), Ast(FunctionGraph.graph()),
        Values(Ast.nodeCount()) {
    Entry = addSyntheticNode(CfgNodeKind::Entry, "Entry");
    Exit = addSyntheticNode(CfgNodeKind::Exit, "Exit");
    Graph.setRoot(Entry);

    collectFunctionLabels(*Ast.root());
  }

  FunctionCfgGraph build() {
    const ast::AstNodeId AstRoot = *Ast.root();
    const std::vector<ast::AstNodeId> Initializers =
        children(AstRoot, ast::AstEdgeRole::Initializer);
    const std::optional<ast::AstNodeId> Body =
        child(AstRoot, ast::AstEdgeRole::Body);

    if (!Body) {
      if (Initializers.empty()) {
        addEdge(Entry, Exit, CfgEdgeKind::Flow);
      } else {
        FlowFragment InitializerFlow = buildSequence(Initializers);
        addEdge(Entry, InitializerFlow.Entry, CfgEdgeKind::Flow);
        connect(InitializerFlow.Exits, Exit);
      }
    } else {
      const bool IsFunctionTryBlock =
          Ast.node(*Body).Payload.Kind == ast::AstNodeKind::TryStatement;
      const ast::FunctionKind FunctionKind =
          Ast.node(AstRoot).Payload.Metadata.FunctionCategory;
      const bool HandlerCompletionRethrows =
          FunctionKind == ast::FunctionKind::Constructor ||
          FunctionKind == ast::FunctionKind::Destructor;
      FlowFragment BodyFlow =
          IsFunctionTryBlock
              ? buildTry(*Body, Initializers, HandlerCompletionRethrows)
              : buildNode(*Body);
      if (!Initializers.empty() && !IsFunctionTryBlock) {
        FlowFragment InitializerFlow = buildSequence(Initializers);
        addEdge(Entry, InitializerFlow.Entry, CfgEdgeKind::Flow);
        connect(InitializerFlow.Exits, BodyFlow.Entry);
      } else {
        addEdge(Entry, BodyFlow.Entry, CfgEdgeKind::Flow);
      }
      connect(BodyFlow.Exits, Exit);
    }

    resolveLabelBranches();
    std::vector<CfgExpression> Parameters;
    for (const auto Parameter : children(AstRoot, ast::AstEdgeRole::Parameter))
      Parameters.push_back(
          symbolReference(Ast.node(Parameter).Payload.Metadata));
    Transparent.resize(Graph.nodeCount());
    std::vector<std::vector<std::string>> Names(Graph.nodeCount());
    for (const auto &Name : AllLabels) {
      const auto Target = Labels.find(Name);
      if (Target != Labels.end())
        Names[Target->second.value()].push_back(Name);
    }
    return compactCfg(FunctionGraph.function(), Graph, Exit, Transparent, Names,
                      std::move(Parameters),
                      std::move(Structure).finish(Graph));
  }

private:
  void collectFunctionLabels(ast::AstNodeId Node) {
    const ast::AstNode &Payload = Ast.node(Node).Payload;
    if (Payload.Kind == ast::AstNodeKind::LabelStatement &&
        Payload.Metadata.Name)
      addUniqueLabel(AllLabels, *Payload.Metadata.Name);
    if (Payload.Kind == ast::AstNodeKind::AddressOfLabelExpression &&
        Payload.Metadata.TargetLabel)
      addUniqueLabel(AddressTakenLabels, *Payload.Metadata.TargetLabel);

    for (const ast::AstEdgeId EdgeId : Ast.outgoingEdges(Node)) {
      const ast::AstGraph::Edge &Edge = Ast.edge(EdgeId);
      if (Payload.Kind == ast::AstNodeKind::LambdaExpression &&
          Edge.Payload.Role == ast::AstEdgeRole::LambdaBody)
        continue;
      collectFunctionLabels(Edge.Target);
    }
  }

  static void addUniqueLabel(std::vector<std::string> &Labels,
                             const std::string &Label) {
    for (const std::string &Existing : Labels) {
      if (Existing == Label)
        return;
    }
    Labels.push_back(Label);
  }

  [[noreturn]] void fail(CfgBuildErrorCode Code, ast::AstNodeId Node,
                         std::string Message) const {
    throw BuildFailure{CfgBuildError{Code, FunctionGraph.function().Id, Node,
                                     std::move(Message)}};
  }

  [[nodiscard]] CfgNodeId addNode(CfgNode Payload) {
    Structure.recordNode();
    return Graph.addNode(std::move(Payload));
  }

  [[nodiscard]] CfgNodeId addSyntheticNode(CfgNodeKind Kind,
                                           std::string Label) {
    return addNode(CfgNode{Kind, {}, CfgNodeDisplay{std::move(Label)}});
  }

  [[nodiscard]] CfgNodeId
  addAstNode(CfgNodeKind Kind, ast::AstNodeId Origin, std::string Label,
             std::optional<CfgTransferKind> Transfer = std::nullopt,
             bool ModelExceptionalFlow = true,
             std::optional<CfgAction> Action = {}) {
    return addAstNode(Kind, Origin, CfgNodeDisplay{std::move(Label)}, Transfer,
                      ModelExceptionalFlow, std::move(Action));
  }

  [[nodiscard]] CfgNodeId addAstNode(CfgNodeKind Kind, ast::AstNodeId Origin,
                                     CfgNodeDisplay Display,
                                     std::optional<CfgTransferKind> Transfer,
                                     bool ModelExceptionalFlow,
                                     std::optional<CfgAction> Action = {}) {
    const ast::AstNode &AstNode = Ast.node(Origin).Payload;
    CfgNodeMetadata Metadata;
    Metadata.AstOrigin = Origin;
    Metadata.Transfer = Transfer;
    Metadata.Source = AstNode.Metadata.Source;
    const CfgNodeId Result = addNode(CfgNode{
        Kind, std::move(Metadata), std::move(Display), std::move(Action)});
    if (ModelExceptionalFlow && AstNode.Metadata.MayThrow &&
        (Kind == CfgNodeKind::Operation || Kind == CfgNodeKind::Condition))
      addEdge(Result, exceptionTarget(), CfgEdgeKind::ExceptionBranch, Origin,
              "throws");
    return Result;
  }

  [[nodiscard]] CfgNodeId
  addExpressionCondition(ast::AstNodeId Node, std::string Prefix = {},
                         bool ModelExceptionalFlow = true) {
    const auto &Display = Ast.node(Node).Payload.Display;
    CfgNodeDisplay Condition{Prefix + Display.Label};
    auto Predicate = expression(Node);
    if (usesValueReference(Predicate))
      Condition = {Prefix + displayExpression(Predicate),
                   Display.ExpressionSnippet};
    else if (!Display.ExpressionSnippet.empty())
      Condition = {Prefix + Display.ExpressionSnippet, Display.Label};
    else if (const auto Text = displayExpression(Predicate); !Text.empty())
      Condition = {Prefix + Text};
    return addAstNode(CfgNodeKind::Condition, Node, std::move(Condition),
                      std::nullopt, ModelExceptionalFlow,
                      CfgAction{CfgActionKind::Test, std::move(Predicate)});
  }

  [[nodiscard]] CfgNodeId
  addSemanticNode(CfgNodeKind Kind, ast::AstNodeId Origin, std::string Label,
                  bool MayThrow, std::optional<CfgAction> Action = {}) {
    const CfgNodeId Result = addAstNode(Kind, Origin, std::move(Label),
                                        std::nullopt, false, std::move(Action));
    if (MayThrow)
      addEdge(Result, exceptionTarget(), CfgEdgeKind::ExceptionBranch, Origin,
              "throws");
    return Result;
  }

  CfgEdgeId addEdge(CfgNodeId Source, CfgNodeId Target, CfgEdgeKind Kind,
                    std::optional<ast::AstNodeId> Origin = std::nullopt,
                    std::optional<std::string> Label = std::nullopt,
                    std::vector<CfgJump> Jumps = {}) {
    return Graph.addEdge(
        Source, Target,
        CfgEdge{Kind, Origin, std::move(Label), std::move(Jumps)});
  }

  void connect(const std::vector<FragmentExit> &Exits, CfgNodeId Target,
               std::optional<CfgBranchId> Branch = {}) {
    for (const FragmentExit &Edge : Exits) {
      const auto Id = Graph.addEdge(
          Edge.Source, Target,
          CfgEdge{Edge.Kind, Edge.AstOrigin, {}, {}, Edge.Writes});
      if (Branch && Exits.size() == 1)
        Structure.recordEdge(*Branch, Graph.edge(Id));
    }
  }

  template <typename Build>
  auto inBranch(std::optional<CfgBranchId> Branch, Build Lower) {
    const auto Context = Structure.enter(Branch ? Branch : Structure.owner());
    return Lower();
  }

  [[nodiscard]] std::optional<CfgBranchId>
  branch(const ConditionFragment &Condition, CfgEdgeKind Outcome) {
    if (!Condition.hasChoice())
      return {};
    return Structure.addBranch(*Condition.Decision, Outcome);
  }

  [[nodiscard]] FlowFragment buildBody(std::optional<ast::AstNodeId> Body,
                                       std::optional<CfgBranchId> Branch = {}) {
    return inBranch(
        Branch, [&] { return Body ? buildNode(*Body) : makeEmptyAnchor(); });
  }

  void recordLoop(const ConditionFragment &Condition, CfgNodeId BodyEntry,
                  std::size_t BodyBegin) {
    if (Condition.Decision && Condition.CanBeTrue)
      Structure.recordLoop(*Condition.Decision, Condition.Entry, BodyEntry,
                           BodyBegin, Graph.nodeCount());
  }

  [[nodiscard]] CfgExpression expression(ast::AstNodeId Node) const {
    return describeExpression(Ast, Node, Values);
  }

  [[nodiscard]] CfgValueId newValue() { return CfgValueId{ValueCount++}; }

  [[nodiscard]] static ConditionFragment test(CfgNodeId Node,
                                              std::optional<bool> KnownValue) {
    ConditionFragment Result{Node,
                             {},
                             {},
                             Node,
                             KnownValue.value_or(true),
                             !KnownValue.value_or(false)};
    if (Result.CanBeTrue)
      Result.TrueExits.emplace_back(Node, CfgEdgeKind::TrueBranch,
                                    std::nullopt);
    if (Result.CanBeFalse)
      Result.FalseExits.emplace_back(Node, CfgEdgeKind::FalseBranch,
                                     std::nullopt);
    return Result;
  }

  [[nodiscard]] std::vector<ast::AstNodeId>
  children(ast::AstNodeId Parent) const {
    std::vector<ast::AstNodeId> Result;
    for (const ast::AstEdgeId EdgeId : Ast.outgoingEdges(Parent))
      Result.push_back(Ast.edge(EdgeId).Target);
    return Result;
  }

  [[nodiscard]] std::vector<ast::AstNodeId>
  children(ast::AstNodeId Parent, ast::AstEdgeRole Role) const {
    std::vector<ast::AstNodeId> Result;
    for (const ast::AstEdgeId EdgeId : Ast.outgoingEdges(Parent)) {
      const ast::AstGraph::Edge &Edge = Ast.edge(EdgeId);
      if (Edge.Payload.Role == Role)
        Result.push_back(Edge.Target);
    }
    return Result;
  }

  [[nodiscard]] std::optional<ast::AstNodeId>
  child(ast::AstNodeId Parent, ast::AstEdgeRole Role) const {
    std::optional<ast::AstNodeId> Result;
    for (const ast::AstEdgeId EdgeId : Ast.outgoingEdges(Parent)) {
      const ast::AstGraph::Edge &Edge = Ast.edge(EdgeId);
      if (Edge.Payload.Role != Role)
        continue;
      if (Result)
        fail(CfgBuildErrorCode::InvalidAst, Parent,
             "multiple AST children have the singular role " +
                 std::string(ast::toString(Role)));
      Result = Edge.Target;
    }
    return Result;
  }

  [[nodiscard]] FlowFragment makeOperation(ast::AstNodeId Node) {
    const ast::AstNode &Payload = Ast.node(Node).Payload;
    const auto &Display = Payload.Display;
    CfgNodeDisplay OperationDisplay{
        Display.SourceSnippet.empty() ? Display.Label : Display.SourceSnippet};
    CfgAction Action{CfgActionKind::Evaluate, expression(Node)};
    if (usesValueReference(*Action.Expression))
      OperationDisplay = {displayExpression(*Action.Expression),
                          Display.ExpressionSnippet};
    else if (!Display.ExpressionSnippet.empty())
      OperationDisplay = {Display.ExpressionSnippet, Display.Label};
    else if (const auto Text = displayExpression(*Action.Expression);
             !Text.empty())
      OperationDisplay = {Text};
    if (isExpression(Payload.Kind))
      Action.Result = newValue();
    const auto Value = Action.Result;
    const CfgNodeId Operation =
        addAstNode(CfgNodeKind::Operation, Node, std::move(OperationDisplay),
                   std::nullopt, true, std::move(Action));
    Values[Node.value()] = Value;
    if (Payload.Metadata.DoesNotReturn) {
      if (Payload.Metadata.MayThrow) {
        const CfgNodeId Terminal =
            addSyntheticNode(CfgNodeKind::NoReturn, "No return");
        addEdge(Operation, Terminal, CfgEdgeKind::NoReturn, Node);
      }
      return FlowFragment{Operation, {}};
    }
    return FlowFragment{Operation, {{Operation}}, Value};
  }

  [[nodiscard]] CfgNodeId markTransparent(CfgNodeId Node) {
    if (Transparent.size() <= Node.value())
      Transparent.resize(Node.value() + 1);
    Transparent[Node.value()] = true;
    return Node;
  }

  [[nodiscard]] CfgNodeId continuation() {
    return markTransparent(addSyntheticNode(CfgNodeKind::Anchor, ""));
  }

  [[nodiscard]] FlowFragment makeEmptyAnchor() {
    const auto Anchor = continuation();
    return {Anchor, {{Anchor}}};
  }

  [[nodiscard]] CfgJump jump(ast::AstNodeId Origin, CfgTransferKind Kind,
                             std::string TargetLabel = {}) const {
    return {Kind, Ast.node(Origin).Payload.Metadata.Source,
            std::move(TargetLabel)};
  }

  [[nodiscard]] FlowFragment buildLambda(ast::AstNodeId Node) {
    std::vector<ast::AstNodeId> CaptureInitializers;
    for (const ast::AstEdgeId EdgeId : Ast.outgoingEdges(Node)) {
      const ast::AstGraph::Edge &Edge = Ast.edge(EdgeId);
      if (Edge.Payload.Role != ast::AstEdgeRole::LambdaBody &&
          containsControlExpression(Edge.Target))
        CaptureInitializers.push_back(Edge.Target);
    }

    if (CaptureInitializers.empty())
      return makeOperation(Node);
    FlowFragment Captures = buildSequence(CaptureInitializers);
    FlowFragment Lambda = makeOperation(Node);
    connect(Captures.Exits, Lambda.Entry);
    Lambda.Entry = Captures.Entry;
    return Lambda;
  }

  template <typename Build>
  [[nodiscard]] FlowFragment
  buildSequence(const std::vector<ast::AstNodeId> &Nodes, Build Lower) {
    if (Nodes.empty())
      return makeEmptyAnchor();

    FlowFragment Result = Lower(Nodes.front());
    for (std::size_t Index = 1; Index < Nodes.size(); ++Index) {
      FlowFragment Next = Lower(Nodes[Index]);
      connect(Result.Exits, Next.Entry);
      Result.Exits = std::move(Next.Exits);
      Result.Value = Next.Value;
    }
    return Result;
  }

  [[nodiscard]] FlowFragment
  buildSequence(const std::vector<ast::AstNodeId> &Nodes) {
    return buildSequence(
        Nodes, [this](ast::AstNodeId Node) { return buildNode(Node); });
  }

  [[nodiscard]] FlowFragment buildNode(ast::AstNodeId Node) {
    const ast::AstNode &Payload = Ast.node(Node).Payload;
    if (Payload.Metadata.IsEmptyStatement)
      return makeEmptyAnchor();

    switch (Payload.Kind) {
    case ast::AstNodeKind::CompoundStatement:
      return buildSequence(children(Node));
    case ast::AstNodeKind::DeclarationStatement:
      return buildSequence(children(Node, ast::AstEdgeRole::Declaration));
    case ast::AstNodeKind::VariableDeclaration:
      return buildVariable(Node);
    case ast::AstNodeKind::IfStatement:
    case ast::AstNodeKind::ConstexprIfStatement:
      return buildIf(Node);
    case ast::AstNodeKind::SwitchStatement:
      return buildSwitch(Node);
    case ast::AstNodeKind::CaseStatement:
      return buildCase(Node, false);
    case ast::AstNodeKind::DefaultStatement:
      return buildCase(Node, true);
    case ast::AstNodeKind::ForStatement:
      return buildFor(Node);
    case ast::AstNodeKind::RangeForStatement:
      return buildRangeFor(Node);
    case ast::AstNodeKind::WhileStatement:
      return buildWhile(Node);
    case ast::AstNodeKind::DoStatement:
      return buildDo(Node);
    case ast::AstNodeKind::ReturnStatement:
      return buildReturn(Node);
    case ast::AstNodeKind::BreakStatement:
      return buildLoopJump(Node, CfgTransferKind::Break, BreakTargets);
    case ast::AstNodeKind::ContinueStatement:
      return buildLoopJump(Node, CfgTransferKind::Continue, ContinueTargets);
    case ast::AstNodeKind::GotoStatement:
      return buildGoto(Node);
    case ast::AstNodeKind::IndirectGotoStatement:
      return buildIndirectGoto(Node);
    case ast::AstNodeKind::LabelStatement:
      return buildLabel(Node);
    case ast::AstNodeKind::TryStatement:
      return buildTry(Node);
    case ast::AstNodeKind::CatchStatement:
      return buildCatch(Node);
    case ast::AstNodeKind::ThrowExpression:
      return buildThrow(Node);
    case ast::AstNodeKind::CoroutineBodyStatement:
      return buildCoroutineBody(Node);
    case ast::AstNodeKind::CoReturnStatement:
      return buildCoReturn(Node);
    case ast::AstNodeKind::CoAwaitExpression:
    case ast::AstNodeKind::CoYieldExpression:
      return buildExpression(Node);
    case ast::AstNodeKind::AsmStatement:
      return buildAsm(Node);
    case ast::AstNodeKind::LambdaExpression:
      return buildExpression(Node);
    case ast::AstNodeKind::OtherStatement:
      return buildOtherStatement(Node);
    default:
      break;
    }

    if (isExpression(Payload.Kind))
      return buildExpression(Node);
    return makeOperation(Node);
  }

  [[nodiscard]] static bool isExpression(ast::AstNodeKind Kind) {
    switch (Kind) {
    case ast::AstNodeKind::LambdaExpression:
    case ast::AstNodeKind::ThrowExpression:
    case ast::AstNodeKind::CoAwaitExpression:
    case ast::AstNodeKind::CoYieldExpression:
    case ast::AstNodeKind::CallExpression:
    case ast::AstNodeKind::BinaryExpression:
    case ast::AstNodeKind::UnaryExpression:
    case ast::AstNodeKind::ConditionalExpression:
    case ast::AstNodeKind::CompileTimeConditionalExpression:
    case ast::AstNodeKind::DeclarationReferenceExpression:
    case ast::AstNodeKind::AddressOfLabelExpression:
    case ast::AstNodeKind::MemberExpression:
    case ast::AstNodeKind::CastExpression:
    case ast::AstNodeKind::LiteralExpression:
    case ast::AstNodeKind::OtherExpression:
      return true;
    default:
      return false;
    }
  }

  [[nodiscard]] ast::AstNodeId
  transparentExpressionChild(ast::AstNodeId Node) const {
    const std::vector<ast::AstNodeId> Contents = children(Node);
    if (Contents.size() != 1)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "transparent expression must have exactly one child");
    if (!isExpression(Ast.node(Contents.front()).Payload.Kind))
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "transparent expression child is not an expression");
    return Contents.front();
  }

  [[nodiscard]] CfgNodeId declare(ast::AstNodeId Node,
                                  std::optional<CfgExpression> Initializer,
                                  bool MayThrow = false) {
    const auto &Metadata = Ast.node(Node).Payload.Metadata;
    auto Binding = symbolReference(Metadata);
    std::string Declarator = Metadata.Declarator;
    if (Declarator.empty())
      Declarator = Ast.node(Node).Payload.Display.Label;
    std::string Label = Declarator;
    std::vector<CfgExpression> Bindings;
    Bindings.reserve(Metadata.Bindings.size());
    for (const auto &Component : Metadata.Bindings)
      Bindings.push_back({CfgExpressionKind::Symbol,
                          Component.Type,
                          Component.Name,
                          {},
                          {},
                          Component.Symbol});
    if (Initializer) {
      const std::string Value = displayExpression(*Initializer);
      if (Initializer->Kind == CfgExpressionKind::CaughtException &&
          !Metadata.Name)
        Label = "copy exception object to unnamed " + Declarator;
      else if (Metadata.Initialization == ast::InitializationKind::List &&
               Initializer->Kind == CfgExpressionKind::InitializerList)
        Label += Value;
      else
        Label += " = " + Value;
    }
    return addSemanticNode(CfgNodeKind::Operation, Node, std::move(Label),
                           MayThrow || Metadata.BindingsMayThrow,
                           CfgAction{CfgActionKind::Declare,
                                     std::move(Initializer),
                                     std::move(Binding),
                                     {},
                                     Metadata.Initialization,
                                     std::move(Declarator),
                                     std::move(Bindings)});
  }

  [[nodiscard]] std::optional<FlowFragment>
  evaluateControlValue(std::optional<ast::AstNodeId> Value) {
    if (Value && containsControlExpression(*Value))
      return buildExpression(*Value);
    return std::nullopt;
  }

  [[nodiscard]] std::optional<CfgExpression>
  optionalExpression(std::optional<ast::AstNodeId> Node) const {
    if (Node)
      return expression(*Node);
    return std::nullopt;
  }

  [[nodiscard]] std::optional<FlowFragment>
  evaluateListElements(ast::AstNodeId List) {
    std::optional<FlowFragment> Result;
    for (const auto Element : children(List)) {
      const auto &Metadata = Ast.node(Element).Payload.Metadata;
      auto Next = Metadata.Form == ast::ExpressionForm::InitializerList &&
                          !Metadata.MayThrow
                      ? evaluateListElements(Element)
                      : std::optional<FlowFragment>(buildExpression(Element));
      if (!Next)
        continue;
      if (Result) {
        connect(Result->Exits, Next->Entry);
        Result->Exits = std::move(Next->Exits);
      } else {
        Result = std::move(Next);
      }
    }
    return Result;
  }

  [[nodiscard]] std::optional<FlowFragment>
  evaluateInitializer(std::optional<ast::AstNodeId> Node) {
    if (!Node || !containsControlExpression(*Node))
      return std::nullopt;
    const auto &Metadata = Ast.node(*Node).Payload.Metadata;
    if (Metadata.IsTransparent)
      return evaluateInitializer(transparentExpressionChild(*Node));
    if (const auto Operand = implicitConversionOperand(*Node))
      return evaluateInitializer(Operand);
    if (Metadata.Form == ast::ExpressionForm::InitializerList &&
        !Metadata.MayThrow)
      return evaluateListElements(*Node);
    return buildExpression(*Node);
  }

  [[nodiscard]] bool canInlineThrowingInitializer(ast::AstNodeId Node) const {
    const auto &Payload = Ast.node(Node).Payload;
    if (Payload.Metadata.DoesNotReturn)
      return false;
    if (Payload.Metadata.IsTransparent)
      return canInlineThrowingInitializer(transparentExpressionChild(Node));
    if (Payload.Metadata.MayThrow)
      return !containsControlExpressionBelow(Node);
    if (Payload.Kind == ast::AstNodeKind::CastExpression) {
      const auto Operands = children(Node);
      if (Operands.size() == 1)
        return canInlineThrowingInitializer(Operands.front());
    }
    return false;
  }

  [[nodiscard]] FlowFragment buildVariable(ast::AstNodeId Node) {
    const auto Initializer = child(Node, ast::AstEdgeRole::Initializer);
    const bool MayThrow =
        Initializer && canInlineThrowingInitializer(*Initializer);
    const auto Flow =
        MayThrow ? std::nullopt : evaluateInitializer(Initializer);
    const CfgNodeId Declaration =
        declare(Node, optionalExpression(Initializer), MayThrow);
    if (Flow)
      connect(Flow->Exits, Declaration);
    return {Flow ? Flow->Entry : Declaration, {{Declaration}}};
  }

  [[nodiscard]] FlowFragment buildReturn(ast::AstNodeId Node) {
    if (const auto Operand = child(Node, ast::AstEdgeRole::ReturnValue)) {
      std::vector<ast::AstNodeId> Conversions;
      const auto Inner = unwrapReturnOperand(*Operand, Conversions);
      if (isConditionalExpression(Ast.node(Inner).Payload.Kind))
        return {buildConditionalReturn(Node, Inner, std::move(Conversions)),
                {}};
    }
    return buildValueTransfer(Node, ast::AstEdgeRole::ReturnValue,
                              CfgTransferKind::Return, "return", Exit,
                              CfgEdgeKind::Flow);
  }

  [[nodiscard]] ast::AstNodeId
  unwrapReturnOperand(ast::AstNodeId Operand,
                      std::vector<ast::AstNodeId> &Conversions) const {
    while (true) {
      const auto &Metadata = Ast.node(Operand).Payload.Metadata;
      if (Metadata.IsTransparent) {
        Operand = transparentExpressionChild(Operand);
        continue;
      }
      if (const auto Inner = implicitConversionOperand(Operand);
          Inner && !Metadata.HasVoidType) {
        Conversions.push_back(Operand);
        Operand = *Inner;
        continue;
      }
      return Operand;
    }
  }

  [[nodiscard]] CfgNodeId
  buildReturnedExpression(ast::AstNodeId Return, ast::AstNodeId Operand,
                          std::vector<ast::AstNodeId> Conversions) {
    Operand = unwrapReturnOperand(Operand, Conversions);
    const auto &Payload = Ast.node(Operand).Payload;
    if (isConditionalExpression(Payload.Kind))
      return buildConditionalReturn(Return, Operand, std::move(Conversions));
    if (Payload.Kind == ast::AstNodeKind::ThrowExpression)
      return buildThrow(Operand).Entry;

    const bool HasVoidOperand = Payload.Metadata.HasVoidType;
    const auto Evaluation = HasVoidOperand
                                ? std::optional{buildExpression(Operand)}
                                : evaluateInitializer(Operand);
    std::optional<CfgExpression> Value;
    if (!HasVoidOperand) {
      auto Expression = expression(Operand);
      for (auto It = Conversions.rbegin(); It != Conversions.rend(); ++It) {
        auto Conversion = conversionExpression(Ast.node(*It).Payload.Metadata);
        Conversion.Operands.push_back(std::move(Expression));
        Expression = std::move(Conversion);
      }
      Value = std::move(Expression);
    }
    const auto Transfer = addTransferAction(Return, CfgTransferKind::Return,
                                            "return", std::move(Value));
    addEdge(Transfer, Exit, CfgEdgeKind::Flow);
    if (Evaluation)
      connect(Evaluation->Exits, Transfer);
    return Evaluation ? Evaluation->Entry : Transfer;
  }

  [[nodiscard]] CfgNodeId
  buildConditionalReturn(ast::AstNodeId Return, ast::AstNodeId Conditional,
                         std::vector<ast::AstNodeId> Conversions) {
    const auto Operands = conditionalOperands(Conditional);
    if (const auto Selected = selectedCompileTimeArm(Conditional, Operands))
      return buildReturnedExpression(Return, *Selected, std::move(Conversions));

    const auto Prefix = buildConditionalPrefix(Conditional);
    const auto Selector = buildCondition(Operands.Selector);
    const auto TrueBranch = branch(Selector, CfgEdgeKind::TrueBranch);
    const auto FalseBranch = branch(Selector, CfgEdgeKind::FalseBranch);
    const auto Then = inBranch(TrueBranch, [&] {
      return buildReturnedExpression(Return, Operands.Then, Conversions);
    });
    const auto Else = inBranch(FalseBranch, [&] {
      return buildReturnedExpression(Return, Operands.Else,
                                     std::move(Conversions));
    });
    connect(Selector.TrueExits, Then, TrueBranch);
    connect(Selector.FalseExits, Else, FalseBranch);
    if (Prefix)
      connect(Prefix->Exits, Selector.Entry);
    return Prefix ? Prefix->Entry : Selector.Entry;
  }

  [[nodiscard]] CfgNodeId
  addTransferAction(ast::AstNodeId Node, CfgTransferKind Kind,
                    std::string Label, std::optional<CfgExpression> Value) {
    if (Value)
      Label += " " + displayExpression(*Value);
    return addAstNode(CfgNodeKind::Transfer, Node, std::move(Label), Kind,
                      false,
                      CfgAction{CfgActionKind::Transfer, std::move(Value)});
  }

  [[nodiscard]] FlowFragment
  buildValueTransfer(ast::AstNodeId Node, ast::AstEdgeRole Role,
                     CfgTransferKind Kind, std::string Label, CfgNodeId Target,
                     CfgEdgeKind EdgeKind,
                     std::optional<ast::AstNodeId> Handler = {}) {
    const auto Operand = child(Node, Role);
    const bool HasVoidOperand =
        Operand && Ast.node(*Operand).Payload.Metadata.HasVoidType;
    const auto Flow = HasVoidOperand ? std::optional{buildExpression(*Operand)}
                                     : evaluateInitializer(Operand);
    auto Value = HasVoidOperand ? std::nullopt : optionalExpression(Operand);
    const auto Transfer =
        addTransferAction(Node, Kind, std::move(Label), std::move(Value));
    addEdge(Transfer, Target, EdgeKind, Handler,
            Handler ? std::optional<std::string>(catchLabel(*Handler))
                    : std::nullopt);
    if (Flow)
      connect(Flow->Exits, Transfer);
    return {Flow ? Flow->Entry : Transfer, {}};
  }

  [[nodiscard]] FlowFragment
  buildLoopJump(ast::AstNodeId Node, CfgTransferKind Kind,
                const std::vector<CfgNodeId> &Targets) {
    if (Targets.empty())
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "loop jump has no enclosing target");
    const auto Transfer = continuation();
    addEdge(Transfer, Targets.back(), CfgEdgeKind::Flow, Node, {},
            {jump(Node, Kind)});
    return {Transfer, {}};
  }

  [[nodiscard]] FlowFragment buildGoto(ast::AstNodeId Node) {
    const auto &Target = Ast.node(Node).Payload.Metadata.TargetLabel;
    if (!Target)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "goto statement has no target label metadata");
    const auto Transfer = continuation();
    PendingLabelBranches.push_back(
        {Transfer, Node, *Target, CfgEdgeKind::Flow});
    return {Transfer, {}};
  }

  [[nodiscard]] FlowFragment buildIndirectGoto(ast::AstNodeId Node) {
    const CfgNodeId Transfer =
        addAstNode(CfgNodeKind::Transfer, Node, "indirect goto",
                   CfgTransferKind::IndirectGoto);

    const std::vector<std::string> &Targets =
        AddressTakenLabels.empty() ? AllLabels : AddressTakenLabels;
    if (Targets.empty()) {
      addEdge(Transfer, Exit, CfgEdgeKind::IndirectBranch, Node, "unknown");
    } else {
      for (const std::string &Target : Targets) {
        const auto Known = Labels.find(Target);
        if (Known != Labels.end()) {
          addEdge(Transfer, Known->second, CfgEdgeKind::IndirectBranch, Node,
                  Target);
        } else {
          PendingLabelBranches.push_back(PendingLabelBranch{
              Transfer, Node, Target, CfgEdgeKind::IndirectBranch});
        }
      }
    }

    const auto Operand = child(Node, ast::AstEdgeRole::Operand);
    if (!Operand)
      return FlowFragment{Transfer, {}};
    FlowFragment Target = buildExpression(*Operand);
    connect(Target.Exits, Transfer);
    return FlowFragment{Target.Entry, {}};
  }

  [[nodiscard]] FlowFragment
  buildLabel(ast::AstNodeId Node,
             std::optional<CfgBranchId> *Active = nullptr) {
    const std::optional<std::string> &Name =
        Ast.node(Node).Payload.Metadata.Name;
    if (!Name)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "label statement has no name metadata");

    const CfgNodeId Anchor = continuation();
    if (!Labels.emplace(*Name, Anchor).second)
      fail(CfgBuildErrorCode::InvalidAst, Node, "duplicate label " + *Name);

    const std::optional<ast::AstNodeId> Body =
        child(Node, ast::AstEdgeRole::LabelBody);
    if (!Body)
      return FlowFragment{Anchor, {{Anchor}}};
    FlowFragment BodyFlow =
        Active ? buildSwitchItem(*Body, *Active) : buildNode(*Body);
    addEdge(Anchor, BodyFlow.Entry, CfgEdgeKind::Flow);
    return FlowFragment{Anchor, std::move(BodyFlow.Exits)};
  }

  [[nodiscard]] CfgNodeId terminationTarget() {
    if (!Terminate) {
      const auto Context = Structure.enter({});
      Terminate = addSyntheticNode(CfgNodeKind::NoReturn, "std::terminate");
    }
    return *Terminate;
  }

  [[nodiscard]] CfgNodeId escapingExceptionTarget() {
    if (Ast.node(*Ast.root()).Payload.Metadata.IsNonThrowingFunction)
      return terminationTarget();
    return Exit;
  }

  [[nodiscard]] std::string catchLabel(ast::AstNodeId Handler) const {
    return "catch " +
           Ast.node(Handler).Payload.Metadata.ExceptionType.value_or("?");
  }

  [[nodiscard]] CfgNodeId exceptionTarget(std::size_t Depth) {
    if (Depth == 0)
      return escapingExceptionTarget();
    auto &Scope = ExceptionScopes[Depth - 1];
    if (Scope.Dispatch)
      return *Scope.Dispatch;
    const auto Context = Structure.enter(Scope.Owner);
    const auto Dispatch = addAstNode(CfgNodeKind::Condition, Scope.Origin,
                                     "exception dispatch", std::nullopt, false);
    Scope.Dispatch = Dispatch;
    for (const auto &Handler : Scope.Handlers) {
      const auto Edge =
          addEdge(Dispatch, Handler.Entry, CfgEdgeKind::ExceptionBranch,
                  Handler.Origin, catchLabel(Handler.Origin));
      Structure.bindHandlerBranch(Handler.Branch, Graph.edge(Edge));
    }
    if (!Scope.HasCatchAll)
      addEdge(Dispatch, exceptionTarget(Depth - 1),
              CfgEdgeKind::ExceptionBranch, Scope.Origin, "uncaught");
    return Dispatch;
  }

  [[nodiscard]] CfgNodeId exceptionTarget() {
    return exceptionTarget(ExceptionScopes.size());
  }

  [[nodiscard]] FlowFragment buildThrow(ast::AstNodeId Node) {
    const auto Build = [&](CfgNodeId Target,
                           std::optional<ast::AstNodeId> Handler = {}) {
      return buildValueTransfer(Node, ast::AstEdgeRole::ThrownValue,
                                CfgTransferKind::Throw, "throw", Target,
                                CfgEdgeKind::ExceptionBranch, Handler);
    };

    const auto &Thrown = Ast.node(Node).Payload.Metadata.ExceptionMatch;
    if (!Thrown || !Thrown->ArithmeticKey)
      return Build(exceptionTarget());

    for (std::size_t Depth = ExceptionScopes.size(); Depth > 0; --Depth) {
      for (const auto &Handler : ExceptionScopes[Depth - 1].Handlers) {
        const auto &Metadata = Ast.node(Handler.Origin).Payload.Metadata;
        if (Metadata.IsCatchAll)
          return Build(Handler.Entry, Handler.Origin);
        if (!Metadata.ExceptionMatch)
          return Build(exceptionTarget(Depth));
        if (Metadata.ExceptionMatch->ArithmeticKey == Thrown->ArithmeticKey)
          return Build(Handler.Entry, Handler.Origin);
      }
    }
    return Build(escapingExceptionTarget());
  }

  [[nodiscard]] FlowFragment buildCatch(ast::AstNodeId Node) {
    const auto Body = child(Node, ast::AstEdgeRole::CatchBody);
    FlowFragment Content = Body ? buildNode(*Body) : makeEmptyAnchor();
    const auto Declaration =
        child(Node, ast::AstEdgeRole::ExceptionDeclaration);
    if (!Declaration)
      return Content;

    const auto &Handler = Ast.node(Node).Payload.Metadata;
    const auto &Binding = Ast.node(*Declaration).Payload.Metadata;
    if (!Binding.Name && !Handler.CatchCopiesObject)
      return Content;

    CfgExpression Exception{CfgExpressionKind::CaughtException,
                            Handler.ExceptionType.value_or("")};
    Exception.Category = ast::ValueCategory::LValue;
    const auto Initialize = declare(*Declaration, std::move(Exception));
    if (Handler.CatchCopyMayThrow)
      addEdge(Initialize, terminationTarget(), CfgEdgeKind::ExceptionBranch,
              *Declaration, "throws");
    addEdge(Initialize, Content.Entry, CfgEdgeKind::Flow);
    Content.Entry = Initialize;
    return Content;
  }

  [[nodiscard]] FlowFragment
  buildTry(ast::AstNodeId Node,
           const std::vector<ast::AstNodeId> &ProtectedPrefix = {},
           bool HandlerCompletionRethrows = false) {
    const auto BodyNode = child(Node, ast::AstEdgeRole::TryBody);
    const std::vector<ast::AstNodeId> Handlers =
        children(Node, ast::AstEdgeRole::Handler);
    if (!BodyNode || Handlers.empty())
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "try statement is missing its body or handlers");

    ExceptionScope Scope{Node, Structure.owner()};
    Scope.Handlers.reserve(Handlers.size());
    std::vector<FlowFragment> HandlerFlows;
    HandlerFlows.reserve(Handlers.size());
    for (const ast::AstNodeId Handler : Handlers) {
      const auto Branch = Structure.addHandlerBranch();
      const auto Context = Structure.enter(Branch);
      HandlerFlows.push_back(buildCatch(Handler));
      const ast::AstNodeMetadata &Metadata = Ast.node(Handler).Payload.Metadata;
      if (HandlerCompletionRethrows && !HandlerFlows.back().Exits.empty()) {
        const CfgNodeId Rethrow =
            addAstNode(CfgNodeKind::Transfer, Handler, "implicit rethrow",
                       CfgTransferKind::Throw);
        connect(HandlerFlows.back().Exits, Rethrow);
        addEdge(Rethrow, exceptionTarget(), CfgEdgeKind::ExceptionBranch,
                Handler, "rethrow");
        HandlerFlows.back().Exits.clear();
      }
      Scope.HasCatchAll = Scope.HasCatchAll || Metadata.IsCatchAll;
      Scope.Handlers.push_back({HandlerFlows.back().Entry, Handler, Branch});
    }

    ExceptionScopes.push_back(std::move(Scope));
    std::optional<FlowFragment> Prefix;
    if (!ProtectedPrefix.empty())
      Prefix = buildSequence(ProtectedPrefix);
    FlowFragment Body = buildNode(*BodyNode);
    ExceptionScopes.pop_back();
    if (Prefix) {
      connect(Prefix->Exits, Body.Entry);
      Body.Entry = Prefix->Entry;
    }
    for (FlowFragment &Handler : HandlerFlows) {
      Body.Exits.insert(Body.Exits.end(), Handler.Exits.begin(),
                        Handler.Exits.end());
    }
    return Body;
  }

  [[nodiscard]] FlowFragment buildCoroutineBody(ast::AstNodeId Node) {
    const auto Body = child(Node, ast::AstEdgeRole::Body);
    if (!Body)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "coroutine body is missing its user-written body");
    return buildNode(*Body);
  }

  [[nodiscard]] FlowFragment buildCoReturn(ast::AstNodeId Node) {
    return buildValueTransfer(Node, ast::AstEdgeRole::ReturnValue,
                              CfgTransferKind::CoReturn, "co_return", Exit,
                              CfgEdgeKind::Flow);
  }

  [[nodiscard]] FlowFragment buildCoroutineSuspend(ast::AstNodeId Node,
                                                   std::string Label) {
    const auto Operand = child(Node, ast::AstEdgeRole::Operand);
    std::optional<FlowFragment> OperandFlow;
    if (Operand)
      OperandFlow = buildExpression(*Operand);
    const auto Decision = addAstNode(
        CfgNodeKind::Condition, Node, std::move(Label), std::nullopt, false,
        CfgAction{CfgActionKind::Test, optionalExpression(Operand)});
    const auto Suspended = addSyntheticNode(CfgNodeKind::Anchor, "suspended");
    const auto After = continuation();
    addEdge(Decision, After, CfgEdgeKind::TrueBranch, Node, "ready");
    addEdge(Decision, Suspended, CfgEdgeKind::Suspend, Node);
    addEdge(Suspended, After, CfgEdgeKind::Resume, Node);
    if (OperandFlow)
      connect(OperandFlow->Exits, Decision);

    FlowFragment Result{OperandFlow ? OperandFlow->Entry : Decision, {{After}}};
    const auto &Type = Ast.node(Node).Payload.Metadata.TypeName;
    if (Type && *Type != "void") {
      Result.Value = newValue();
      Result.Exits.front().Writes.push_back(
          {*Result.Value, {CfgExpressionKind::Opaque, *Type, "resume result"}});
    }
    return Result;
  }

  [[nodiscard]] FlowFragment buildAsm(ast::AstNodeId Node) {
    const ast::AstNodeMetadata &Metadata = Ast.node(Node).Payload.Metadata;
    std::vector<ast::AstNodeId> ControlChildren;
    for (const ast::AstNodeId Child : children(Node)) {
      if (containsControlExpression(Child))
        ControlChildren.push_back(Child);
    }

    std::optional<FlowFragment> Prefix;
    if (!ControlChildren.empty())
      Prefix = buildSequence(ControlChildren);

    if (!Metadata.IsAsmGoto) {
      FlowFragment Operation = makeOperation(Node);
      if (Prefix) {
        connect(Prefix->Exits, Operation.Entry);
        Operation.Entry = Prefix->Entry;
      }
      return Operation;
    }
    if (Metadata.TargetLabels.empty())
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "asm goto statement has no target labels");

    const CfgNodeId Branch =
        addAstNode(CfgNodeKind::Condition, Node, "asm goto");
    for (const std::string &Target : Metadata.TargetLabels) {
      const auto Known = Labels.find(Target);
      if (Known != Labels.end()) {
        addEdge(Branch, Known->second, CfgEdgeKind::AsmBranch, Node, Target);
      } else {
        PendingLabelBranches.push_back(
            PendingLabelBranch{Branch, Node, Target, CfgEdgeKind::AsmBranch});
      }
    }

    FlowFragment Result{Branch,
                        {FragmentExit{Branch, CfgEdgeKind::Fallthrough, Node}}};
    if (Prefix) {
      connect(Prefix->Exits, Branch);
      Result.Entry = Prefix->Entry;
    }
    return Result;
  }

  [[nodiscard]] FlowFragment buildOtherStatement(ast::AstNodeId Node) {
    const std::vector<ast::AstNodeId> Contents = children(Node);
    if (Contents.empty())
      return makeOperation(Node);
    return buildSequence(Contents);
  }

  [[nodiscard]] FlowFragment buildIf(ast::AstNodeId Node) {
    const ast::AstNode &Payload = Ast.node(Node).Payload;
    const std::vector<ast::AstNodeId> Initializers =
        children(Node, ast::AstEdgeRole::Initializer);
    std::optional<FlowFragment> Initializer;
    if (!Initializers.empty())
      Initializer = buildSequence(Initializers);

    const std::optional<ast::AstNodeId> Then =
        child(Node, ast::AstEdgeRole::ThenBranch);
    const std::optional<ast::AstNodeId> Else =
        child(Node, ast::AstEdgeRole::ElseBranch);

    if (Payload.Kind == ast::AstNodeKind::ConstexprIfStatement &&
        Payload.Metadata.ConstexprSelection &&
        *Payload.Metadata.ConstexprSelection !=
            ast::ConstexprBranchSelection::Dependent) {
      const CfgNodeId Marker = continuation();
      FlowFragment Result{Marker, {{Marker}}};
      const std::optional<ast::AstNodeId> Selected =
          *Payload.Metadata.ConstexprSelection ==
                  ast::ConstexprBranchSelection::Then
              ? Then
              : Else;
      if (Selected) {
        FlowFragment Branch = buildNode(*Selected);
        connect(Result.Exits, Branch.Entry);
        Result.Exits = std::move(Branch.Exits);
      }
      if (Initializer) {
        connect(Initializer->Exits, Result.Entry);
        Result.Entry = Initializer->Entry;
      }
      return Result;
    }

    ConditionFragment Condition = buildParentCondition(Node);
    const auto TrueBranch = branch(Condition, CfgEdgeKind::TrueBranch);
    FlowFragment ThenFlow = buildBody(Then, TrueBranch);
    connect(Condition.TrueExits, ThenFlow.Entry, TrueBranch);

    std::vector<FragmentExit> Exits = std::move(ThenFlow.Exits);
    if (Else) {
      const auto FalseBranch = branch(Condition, CfgEdgeKind::FalseBranch);
      FlowFragment ElseFlow = buildBody(Else, FalseBranch);
      connect(Condition.FalseExits, ElseFlow.Entry, FalseBranch);
      Exits.insert(Exits.end(), ElseFlow.Exits.begin(), ElseFlow.Exits.end());
    } else {
      Exits.insert(Exits.end(), Condition.FalseExits.begin(),
                   Condition.FalseExits.end());
    }

    FlowFragment Result{Condition.Entry, std::move(Exits)};
    if (Initializer) {
      connect(Initializer->Exits, Result.Entry);
      Result.Entry = Initializer->Entry;
    }
    return Result;
  }

  [[nodiscard]] ConditionFragment buildParentCondition(ast::AstNodeId Parent) {
    const std::vector<ast::AstNodeId> Conditions =
        children(Parent, ast::AstEdgeRole::Condition);
    if (Conditions.empty())
      fail(CfgBuildErrorCode::InvalidAst, Parent,
           "control statement has no condition");

    ConditionFragment Result = buildCondition(Conditions.back());
    if (Conditions.size() == 1)
      return Result;

    std::vector<ast::AstNodeId> Prefix(Conditions.begin(),
                                       Conditions.end() - 1);
    FlowFragment PrefixFlow = buildSequence(Prefix);
    connect(PrefixFlow.Exits, Result.Entry);
    Result.enterThrough(PrefixFlow);
    return Result;
  }

  [[nodiscard]] ConditionFragment
  buildAtomicCondition(ast::AstNodeId Node,
                       const std::vector<ast::AstNodeId> &ControlChildren) {
    const ast::AstNode &Payload = Ast.node(Node).Payload;
    std::optional<FlowFragment> Prefix;
    if (!ControlChildren.empty())
      Prefix = buildSequence(ControlChildren);
    const bool DoesNotReturn = Payload.Metadata.DoesNotReturn;
    const CfgNodeId Condition = DoesNotReturn ? makeOperation(Node).Entry
                                              : addExpressionCondition(Node);
    if (Prefix)
      connect(Prefix->Exits, Condition);
    auto Result = DoesNotReturn
                      ? ConditionFragment{Condition, {}, {}}
                      : test(Condition, Payload.Metadata.KnownBooleanValue);
    if (Prefix)
      Result.enterThrough(*Prefix);
    return Result;
  }

  [[nodiscard]] std::vector<ast::AstNodeId>
  assignmentControlOperands(ast::AstNodeId Node) {
    const auto Left = child(Node, ast::AstEdgeRole::LeftOperand);
    const auto Right = child(Node, ast::AstEdgeRole::RightOperand);
    if (!Left || !Right)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "assignment expression is missing an operand");

    if (containsControlExpression(*Right) || containsControlExpression(*Left))
      return {*Right, *Left};
    return {};
  }

  [[nodiscard]] bool isFunctionDesignator(ast::AstNodeId Node) const {
    const auto &Payload = Ast.node(Node).Payload;
    if (Payload.Metadata.IsFunctionDesignator)
      return true;
    if (Payload.Metadata.IsTransparent ||
        Payload.Kind == ast::AstNodeKind::CastExpression) {
      const auto Children = children(Node);
      return Children.size() == 1 && isFunctionDesignator(Children.front());
    }
    return false;
  }

  [[nodiscard]] std::vector<ast::AstNodeId>
  controlOperands(ast::AstNodeId Node) {
    const auto &Payload = Ast.node(Node).Payload;
    const auto Order = Payload.Metadata.EvaluationOrder;
    if (Order == ast::OperandOrder::Unspecified) {
      std::vector<ast::AstNodeId> Result;
      for (const auto Child : children(Node)) {
        if (containsControlExpression(Child))
          Result.push_back(Child);
      }
      return Result;
    }

    auto Operands = Payload.Kind == ast::AstNodeKind::CallExpression
                        ? children(Node, ast::AstEdgeRole::Argument)
                        : children(Node);
    if (Order == ast::OperandOrder::CalleeFirst) {
      const auto Callee = child(Node, ast::AstEdgeRole::Callee);
      if (Callee && !isFunctionDesignator(*Callee))
        Operands.insert(Operands.begin(), *Callee);
    }
    if (Order == ast::OperandOrder::RightToLeft)
      std::reverse(Operands.begin(), Operands.end());

    // Keep the sequenced prefix before the final extracted control operation.
    while (!Operands.empty() && !containsControlExpression(Operands.back()))
      Operands.pop_back();
    return Operands;
  }

  void bindOpaqueValues(ast::AstNodeId Parent, std::size_t Identity,
                        CfgValueId Value) {
    for (const auto Node : children(Parent)) {
      const auto &Metadata = Ast.node(Node).Payload.Metadata;
      if (Metadata.Form == ast::ExpressionForm::OpaqueValue &&
          Metadata.OpaqueIdentity == Identity)
        Values[Node.value()] = Value;
      else
        bindOpaqueValues(Node, Identity, Value);
    }
  }

  [[nodiscard]] std::optional<FlowFragment>
  buildConditionalPrefix(ast::AstNodeId Node) {
    const auto Initializers = children(Node, ast::AstEdgeRole::Initializer);
    if (Initializers.empty())
      return std::nullopt;
    auto Prefix = buildSequence(Initializers);
    const auto Identity = Ast.node(Node).Payload.Metadata.OpaqueIdentity;
    if (Identity && Prefix.Value)
      bindOpaqueValues(Node, *Identity, *Prefix.Value);
    return Prefix;
  }

  [[nodiscard]] ConditionalOperands conditionalOperands(ast::AstNodeId Node) {
    const auto Selector = child(Node, ast::AstEdgeRole::Condition);
    const auto Then = child(Node, ast::AstEdgeRole::ThenBranch);
    const auto Else = child(Node, ast::AstEdgeRole::ElseBranch);
    if (!Selector || !Then || !Else)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "conditional expression is incomplete");
    return {*Selector, *Then, *Else};
  }

  [[nodiscard]] std::optional<ast::AstNodeId>
  selectedCompileTimeArm(ast::AstNodeId Node,
                         const ConditionalOperands &Operands) const {
    const auto &Payload = Ast.node(Node).Payload;
    if (Payload.Kind != ast::AstNodeKind::CompileTimeConditionalExpression)
      return std::nullopt;
    const auto Selection = Payload.Metadata.ConstexprSelection;
    if (Selection == ast::ConstexprBranchSelection::Then)
      return Operands.Then;
    if (Selection == ast::ConstexprBranchSelection::Else)
      return Operands.Else;
    return std::nullopt;
  }

  [[nodiscard]] ConditionFragment buildShortCircuit(ast::AstNodeId Node,
                                                    bool IsAnd) {
    const auto Left = child(Node, ast::AstEdgeRole::LeftOperand);
    const auto Right = child(Node, ast::AstEdgeRole::RightOperand);
    if (!Left || !Right)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "short-circuit expression is missing an operand");

    auto LeftFlow = buildCondition(*Left);
    const auto Outcome =
        IsAnd ? CfgEdgeKind::TrueBranch : CfgEdgeKind::FalseBranch;
    const auto Branch = branch(LeftFlow, Outcome);
    auto RightFlow = inBranch(Branch, [&] { return buildCondition(*Right); });
    auto &ContinueExits = IsAnd ? LeftFlow.TrueExits : LeftFlow.FalseExits;
    auto &SkipExits = IsAnd ? LeftFlow.FalseExits : LeftFlow.TrueExits;
    auto &CanContinue = IsAnd ? LeftFlow.CanBeTrue : LeftFlow.CanBeFalse;
    auto &CanSkip = IsAnd ? LeftFlow.CanBeFalse : LeftFlow.CanBeTrue;
    const auto &RightSkip = IsAnd ? RightFlow.FalseExits : RightFlow.TrueExits;
    connect(ContinueExits, RightFlow.Entry, Branch);
    ContinueExits = IsAnd ? std::move(RightFlow.TrueExits)
                          : std::move(RightFlow.FalseExits);
    SkipExits.insert(SkipExits.end(), RightSkip.begin(), RightSkip.end());
    if (CanContinue && !CanSkip)
      LeftFlow.Decision = RightFlow.Decision;
    CanSkip = CanSkip || (CanContinue &&
                          (IsAnd ? RightFlow.CanBeFalse : RightFlow.CanBeTrue));
    CanContinue =
        CanContinue && (IsAnd ? RightFlow.CanBeTrue : RightFlow.CanBeFalse);
    return LeftFlow;
  }

  [[nodiscard]] ConditionFragment buildConditionalTest(ast::AstNodeId Node) {
    const auto Operands = conditionalOperands(Node);
    if (const auto Selected = selectedCompileTimeArm(Node, Operands))
      return buildCondition(*Selected);

    const auto Prefix = buildConditionalPrefix(Node);
    const auto Selector = buildCondition(Operands.Selector);
    const auto TrueBranch = branch(Selector, CfgEdgeKind::TrueBranch);
    const auto FalseBranch = branch(Selector, CfgEdgeKind::FalseBranch);
    auto Then =
        inBranch(TrueBranch, [&] { return buildCondition(Operands.Then); });
    const auto Else =
        inBranch(FalseBranch, [&] { return buildCondition(Operands.Else); });
    connect(Selector.TrueExits, Then.Entry, TrueBranch);
    connect(Selector.FalseExits, Else.Entry, FalseBranch);
    Then.TrueExits.insert(Then.TrueExits.end(), Else.TrueExits.begin(),
                          Else.TrueExits.end());
    Then.FalseExits.insert(Then.FalseExits.end(), Else.FalseExits.begin(),
                           Else.FalseExits.end());
    Then.Entry = Selector.Entry;
    if (Selector.hasChoice())
      Then.Decision = Selector.Decision;
    else if (Selector.CanBeFalse)
      Then.Decision = Else.Decision;
    Then.CanBeTrue = (Selector.CanBeTrue && Then.CanBeTrue) ||
                     (Selector.CanBeFalse && Else.CanBeTrue);
    Then.CanBeFalse = (Selector.CanBeTrue && Then.CanBeFalse) ||
                      (Selector.CanBeFalse && Else.CanBeFalse);
    if (Prefix) {
      connect(Prefix->Exits, Then.Entry);
      Then.enterThrough(*Prefix);
    }
    return Then;
  }

  [[nodiscard]] ConditionFragment buildCondition(ast::AstNodeId Node) {
    const ast::AstNode &Payload = Ast.node(Node).Payload;

    if (Payload.Kind == ast::AstNodeKind::ThrowExpression)
      return {buildThrow(Node).Entry, {}, {}};

    if (Payload.Kind == ast::AstNodeKind::LambdaExpression ||
        Payload.Kind == ast::AstNodeKind::CoAwaitExpression ||
        Payload.Kind == ast::AstNodeKind::CoYieldExpression) {
      const auto Value = buildExpression(Node);
      const auto Condition = addExpressionCondition(Node);
      connect(Value.Exits, Condition);
      auto Result = test(Condition, Payload.Metadata.KnownBooleanValue);
      Result.enterThrough(Value);
      return Result;
    }
    if (Payload.Metadata.ChildrenAreUnevaluated) {
      const CfgNodeId Condition = addExpressionCondition(Node);
      return test(Condition, Payload.Metadata.KnownBooleanValue);
    }
    if (Payload.Metadata.IsTransparent)
      return buildCondition(transparentExpressionChild(Node));

    if (Payload.Kind == ast::AstNodeKind::BinaryExpression &&
        Payload.Metadata.Operator) {
      const std::string &Operator = *Payload.Metadata.Operator;
      if (Operator == "&&" || Operator == "||")
        return buildShortCircuit(Node, Operator == "&&");
      if (isAssignmentOperator(Operator))
        return buildAtomicCondition(Node, assignmentControlOperands(Node));
      if (Operator == ",") {
        const auto Left = child(Node, ast::AstEdgeRole::LeftOperand);
        const auto Right = child(Node, ast::AstEdgeRole::RightOperand);
        if (!Left || !Right)
          fail(CfgBuildErrorCode::InvalidAst, Node,
               "comma expression is missing an operand");
        const auto Prefix = buildExpression(*Left);
        auto Result = buildCondition(*Right);
        connect(Prefix.Exits, Result.Entry);
        Result.enterThrough(Prefix);
        return Result;
      }
    }

    if (Payload.Kind == ast::AstNodeKind::UnaryExpression &&
        Payload.Metadata.Operator && *Payload.Metadata.Operator == "!") {
      const std::optional<ast::AstNodeId> Operand =
          child(Node, ast::AstEdgeRole::Operand);
      if (!Operand)
        fail(CfgBuildErrorCode::InvalidAst, Node,
             "logical negation is missing its operand");
      ConditionFragment Result = buildCondition(*Operand);
      std::swap(Result.TrueExits, Result.FalseExits);
      std::swap(Result.CanBeTrue, Result.CanBeFalse);
      return Result;
    }

    if (isConditionalExpression(Payload.Kind))
      return buildConditionalTest(Node);

    return buildAtomicCondition(Node, controlOperands(Node));
  }

  [[nodiscard]] FlowFragment
  buildLoopBody(ast::AstNodeId Node, CfgNodeId After, CfgNodeId ContinueTarget,
                std::optional<CfgBranchId> Branch = {}) {
    BreakTargets.push_back(After);
    ContinueTargets.push_back(ContinueTarget);
    auto Body = buildBody(child(Node, ast::AstEdgeRole::Body), Branch);
    ContinueTargets.pop_back();
    BreakTargets.pop_back();
    return Body;
  }

  [[nodiscard]] FlowFragment buildWhile(ast::AstNodeId Node) {
    const auto Condition = buildParentCondition(Node);
    const auto After = continuation();
    const auto TrueBranch = branch(Condition, CfgEdgeKind::TrueBranch);
    const auto BodyBegin = Graph.nodeCount();
    const auto Body = buildLoopBody(Node, After, Condition.Entry, TrueBranch);

    connect(Condition.TrueExits, Body.Entry, TrueBranch);
    connect(Condition.FalseExits, After);
    connect(Body.Exits, Condition.Entry);
    recordLoop(Condition, Body.Entry, BodyBegin);
    return {Condition.Entry, {{After}}};
  }

  [[nodiscard]] FlowFragment buildDo(ast::AstNodeId Node) {
    const auto Condition = buildParentCondition(Node);
    const auto After = continuation();
    const auto BodyBegin = Graph.nodeCount();
    const auto Body = buildLoopBody(Node, After, Condition.Entry);

    connect(Body.Exits, Condition.Entry);
    connect(Condition.TrueExits, Body.Entry);
    connect(Condition.FalseExits, After);
    recordLoop(Condition, Body.Entry, BodyBegin);
    return {Body.Entry, {{After}}};
  }

  [[nodiscard]] FlowFragment buildFor(ast::AstNodeId Node) {
    std::optional<FlowFragment> Initializer;
    const auto Initializers = children(Node, ast::AstEdgeRole::Initializer);
    if (!Initializers.empty())
      Initializer = buildSequence(Initializers);

    const auto Condition = children(Node, ast::AstEdgeRole::Condition).empty()
                               ? unconditionalLoop()
                               : buildParentCondition(Node);
    const auto After = continuation();
    const auto TrueBranch = branch(Condition, CfgEdgeKind::TrueBranch);
    const auto BodyBegin = Graph.nodeCount();
    std::optional<FlowFragment> Increment;
    if (const auto IncrementNode = child(Node, ast::AstEdgeRole::Increment)) {
      Increment =
          inBranch(TrueBranch, [&] { return buildExpression(*IncrementNode); });
    }
    const auto ContinueTarget = Increment ? Increment->Entry : Condition.Entry;
    const auto Body = buildLoopBody(Node, After, ContinueTarget, TrueBranch);

    connect(Condition.TrueExits, Body.Entry, TrueBranch);
    connect(Condition.FalseExits, After);
    connect(Body.Exits, ContinueTarget);
    if (Increment)
      connect(Increment->Exits, Condition.Entry);
    if (Initializer)
      connect(Initializer->Exits, Condition.Entry);
    recordLoop(Condition, Body.Entry, BodyBegin);
    return {Initializer ? Initializer->Entry : Condition.Entry, {{After}}};
  }

  [[nodiscard]] ConditionFragment unconditionalLoop() {
    const auto Always = continuation();
    return {Always, {{Always}}, {}};
  }

  [[nodiscard]] CfgExpression rangeTemporary(std::string Name,
                                             std::string Type) {
    auto Reference = valueReference(newValue(), std::move(Type));
    Reference.Text = "%" + Name + std::to_string(Reference.Value->Index);
    return Reference;
  }

  [[nodiscard]] CfgNodeId rangeDeclaration(ast::AstNodeId Origin,
                                           const CfgExpression &Binding,
                                           CfgExpression Initializer,
                                           bool MayThrow = false) {
    const auto Label = Binding.Type + " " + Binding.Text + " = " +
                       displayExpression(Initializer);
    return addSemanticNode(
        CfgNodeKind::Operation, Origin, Label, MayThrow,
        CfgAction{CfgActionKind::Declare, std::move(Initializer), Binding,
                  Binding.Value, ast::InitializationKind::Copy});
  }

  [[nodiscard]] static CfgExpression
  rangeEndpoint(const ast::RangeForSemantics &Semantics,
                const CfgExpression &Range, const CfgExpression &Endpoint,
                bool IsEnd) {
    const std::string Name = IsEnd ? "end" : "begin";
    if (Semantics.Lookup == ast::RangeLookup::Array) {
      if (!IsEnd)
        return {CfgExpressionKind::Conversion,
                Endpoint.Type,
                "array-to-pointer",
                {Range}};
      return {CfgExpressionKind::Binary,
              Endpoint.Type,
              "+",
              {Range,
               {Semantics.HasDependentArrayBound ? CfgExpressionKind::Opaque
                                                 : CfgExpressionKind::Literal,
                "size_t", Semantics.ArrayBound}}};
    }
    if (Semantics.Lookup == ast::RangeLookup::Member)
      return {CfgExpressionKind::Call,
              Endpoint.Type,
              "",
              {{CfgExpressionKind::Member, "", "." + Name, {Range}}}};
    if (Semantics.Lookup == ast::RangeLookup::Adl)
      return {CfgExpressionKind::Call,
              Endpoint.Type,
              "",
              {{CfgExpressionKind::Symbol, "", Name}, Range}};
    return {CfgExpressionKind::DependentRangeEndpoint,
            Endpoint.Type,
            Name,
            {Range}};
  }

  [[nodiscard]] CfgNodeId buildRangeElement(ast::AstNodeId Declaration,
                                            const CfgExpression &Iterator,
                                            bool MayThrow) {
    const auto Declarations =
        children(Declaration, ast::AstEdgeRole::Declaration);
    const auto Candidate =
        Declarations.size() == 1 ? Declarations.front() : Declaration;
    return declare(Candidate,
                   CfgExpression{CfgExpressionKind::Unary, "", "*", {Iterator}},
                   MayThrow);
  }

  [[nodiscard]] FlowFragment buildRangeFor(ast::AstNodeId Node) {
    const auto Semantics = Ast.node(Node).Payload.Metadata.RangeFor.value_or(
        ast::RangeForSemantics{});
    const auto Initializers = children(Node, ast::AstEdgeRole::Initializer);
    std::optional<FlowFragment> Initializer;
    if (!Initializers.empty())
      Initializer = buildSequence(Initializers);

    const auto RangeNode = child(Node, ast::AstEdgeRole::Range);
    const auto LoopVariable = child(Node, ast::AstEdgeRole::LoopVariable);
    const auto BodyNode = child(Node, ast::AstEdgeRole::Body);
    if (!RangeNode || !LoopVariable || !BodyNode)
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "range-for statement is missing a required component");

    const auto RangeFlow = evaluateControlValue(RangeNode);
    const auto Range = rangeTemporary(
        "range", Semantics.RangeType.empty() ? "auto &&" : Semantics.RangeType);
    const auto Begin = rangeTemporary(
        "begin", Semantics.BeginType.empty() ? "auto" : Semantics.BeginType);
    const auto End = rangeTemporary(
        "end", Semantics.EndType.empty() ? "auto" : Semantics.EndType);
    const auto BindRange =
        rangeDeclaration(*RangeNode, Range, expression(*RangeNode));
    const auto BindBegin = rangeDeclaration(
        Node, Begin, rangeEndpoint(Semantics, Range, Begin, false),
        Semantics.BeginMayThrow);
    const auto BindEnd =
        rangeDeclaration(Node, End, rangeEndpoint(Semantics, Range, End, true),
                         Semantics.EndMayThrow);
    const auto RangeEntry = RangeFlow ? RangeFlow->Entry : BindRange;
    if (RangeFlow)
      connect(RangeFlow->Exits, BindRange);
    if (Initializer)
      connect(Initializer->Exits, RangeEntry);
    addEdge(BindRange, BindBegin, CfgEdgeKind::Flow);
    addEdge(BindBegin, BindEnd, CfgEdgeKind::Flow);

    const CfgExpression Comparison{
        CfgExpressionKind::Binary, "bool", "!=", {Begin, End}};
    const CfgExpression Advance{
        CfgExpressionKind::Unary, Begin.Type, "++", {Begin}};
    const auto Condition = addSemanticNode(
        CfgNodeKind::Condition, Node, displayExpression(Comparison),
        Semantics.ConditionMayThrow,
        CfgAction{CfgActionKind::Test, Comparison});
    const auto After = continuation();
    const auto TrueBranch =
        Structure.addBranch(Condition, CfgEdgeKind::TrueBranch);
    const auto BodyBegin = Graph.nodeCount();
    const auto Increment = inBranch(TrueBranch, [&] {
      return addSemanticNode(CfgNodeKind::Operation, Node,
                             displayExpression(Advance),
                             Semantics.IncrementMayThrow,
                             CfgAction{CfgActionKind::Evaluate, Advance});
    });
    const auto Element = inBranch(TrueBranch, [&] {
      return buildRangeElement(*LoopVariable, Begin, Semantics.ElementMayThrow);
    });
    const auto Body = buildLoopBody(Node, After, Increment, TrueBranch);

    addEdge(BindEnd, Condition, CfgEdgeKind::Flow, Node);
    const auto Taken =
        addEdge(Condition, Element, CfgEdgeKind::TrueBranch, Node);
    Structure.recordEdge(TrueBranch, Graph.edge(Taken));
    addEdge(Condition, After, CfgEdgeKind::FalseBranch, Node);
    addEdge(Element, Body.Entry, CfgEdgeKind::Flow, Node);
    connect(Body.Exits, Increment);
    addEdge(Increment, Condition, CfgEdgeKind::Flow, Node);
    Structure.recordLoop(Condition, Condition, Element, BodyBegin,
                         Graph.nodeCount());
    return {Initializer ? Initializer->Entry : RangeEntry, {{After}}};
  }

  [[nodiscard]] FlowFragment buildSwitch(ast::AstNodeId Node) {
    const std::vector<ast::AstNodeId> Initializers =
        children(Node, ast::AstEdgeRole::Initializer);
    std::optional<FlowFragment> Prefix;
    if (!Initializers.empty())
      Prefix = buildSequence(Initializers);

    const std::vector<ast::AstNodeId> Conditions =
        children(Node, ast::AstEdgeRole::Condition);
    if (Conditions.empty())
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "switch statement has no condition");
    const ast::AstNodeId ConditionOrigin = Conditions.back();
    const auto ConditionValue = evaluateControlValue(ConditionOrigin);
    const auto Condition =
        addExpressionCondition(ConditionOrigin, "switch ", false);
    if (ConditionValue)
      connect(ConditionValue->Exits, Condition);
    if (Conditions.size() > 1) {
      std::vector<ast::AstNodeId> ConditionPrefixNodes(Conditions.begin(),
                                                       Conditions.end() - 1);
      FlowFragment ConditionPrefix = buildSequence(ConditionPrefixNodes);
      if (Prefix) {
        connect(Prefix->Exits, ConditionPrefix.Entry);
        Prefix->Exits = std::move(ConditionPrefix.Exits);
      } else {
        Prefix = std::move(ConditionPrefix);
      }
    }

    const CfgNodeId After = continuation();
    const auto BodyNode = child(Node, ast::AstEdgeRole::Body);
    SwitchScope Scope{Condition, BodyNode && hasCase(*BodyNode)};
    SwitchScopes.push_back(&Scope);
    BreakTargets.push_back(After);
    std::optional<CfgBranchId> Active;
    const auto Body =
        BodyNode ? buildSwitchItem(*BodyNode, Active) : makeEmptyAnchor();
    BreakTargets.pop_back();
    SwitchScopes.pop_back();
    connect(Body.Exits, After);

    bool HasDefault = false;
    for (const SwitchTarget &Target : Scope.Targets) {
      const auto Edge = addEdge(Condition, Target.Node, Target.Kind,
                                Target.Origin, Target.Label);
      if (Target.Branch)
        Structure.recordEdge(*Target.Branch, Graph.edge(Edge));
      HasDefault = HasDefault || Target.Kind == CfgEdgeKind::DefaultBranch;
    }
    if (!HasDefault)
      addEdge(Condition, After, CfgEdgeKind::DefaultBranch, Node);
    const CfgNodeId ConditionEntry =
        ConditionValue ? ConditionValue->Entry : Condition;
    if (Prefix)
      connect(Prefix->Exits, ConditionEntry);
    return FlowFragment{Prefix ? Prefix->Entry : ConditionEntry, {{After}}};
  }

  [[nodiscard]] bool hasCase(ast::AstNodeId Node) const {
    const auto Kind = Ast.node(Node).Payload.Kind;
    if (Kind == ast::AstNodeKind::CaseStatement)
      return true;
    if (Kind == ast::AstNodeKind::SwitchStatement ||
        Kind == ast::AstNodeKind::LambdaExpression)
      return false;
    for (const auto Edge : Ast.outgoingEdges(Node)) {
      if (hasCase(Ast.edge(Edge).Target))
        return true;
    }
    return false;
  }

  [[nodiscard]] FlowFragment
  buildSwitchItem(ast::AstNodeId Node, std::optional<CfgBranchId> &Active) {
    const auto Kind = Ast.node(Node).Payload.Kind;
    if (Kind == ast::AstNodeKind::CaseStatement ||
        Kind == ast::AstNodeKind::DefaultStatement)
      return buildCase(Node, Kind == ast::AstNodeKind::DefaultStatement,
                       &Active);
    if (Kind == ast::AstNodeKind::CompoundStatement ||
        Kind == ast::AstNodeKind::OtherStatement) {
      const auto Contents = children(Node);
      if (!Contents.empty())
        return buildSequence(Contents, [&](ast::AstNodeId Child) {
          return buildSwitchItem(Child, Active);
        });
    }
    if (Kind == ast::AstNodeKind::LabelStatement)
      return inBranch(Active, [&] { return buildLabel(Node, &Active); });
    return buildBody(Node, Active);
  }

  [[nodiscard]] FlowFragment
  buildCase(ast::AstNodeId Node, bool IsDefault,
            std::optional<CfgBranchId> *Active = nullptr) {
    if (SwitchScopes.empty())
      fail(CfgBuildErrorCode::InvalidAst, Node,
           "case label has no enclosing switch");

    std::string Label = "default";
    if (!IsDefault) {
      const auto &CaseLabel = Ast.node(Node).Payload.Metadata.CaseLabel;
      Label = "case " + CaseLabel.value_or("?");
    }
    auto &Scope = *SwitchScopes.back();
    const auto Outcome =
        IsDefault ? CfgEdgeKind::DefaultBranch : CfgEdgeKind::CaseBranch;
    std::optional<CfgBranchId> Branch;
    if (Scope.HasCases)
      Branch = Structure.addBranch(Scope.Decision, Outcome, Label);
    const auto Anchor = continuation();
    Scope.Targets.push_back({Anchor, Outcome, Node, std::move(Label), Branch});

    auto Local = Branch;
    auto &Following = Active ? *Active : Local;
    Following = Branch;
    const auto BodyRole =
        IsDefault ? ast::AstEdgeRole::DefaultBody : ast::AstEdgeRole::CaseBody;
    const auto BodyNode = child(Node, BodyRole);
    if (!BodyNode)
      return {Anchor, {{Anchor}}};
    auto Body = buildSwitchItem(*BodyNode, Following);
    addEdge(Anchor, Body.Entry, CfgEdgeKind::Flow);
    return {Anchor, std::move(Body.Exits)};
  }

  [[nodiscard]] FlowFragment buildExpression(ast::AstNodeId Node) {
    if (Ast.node(Node).Payload.Metadata.Form ==
            ast::ExpressionForm::OpaqueValue &&
        Values[Node.value()]) {
      auto Flow = makeEmptyAnchor();
      Flow.Value = Values[Node.value()];
      return Flow;
    }
    auto Flow = lowerExpression(Node);
    Values[Node.value()] = Flow.Value;
    return Flow;
  }

  [[nodiscard]] std::optional<ast::AstNodeId>
  implicitConversionOperand(ast::AstNodeId Node) const {
    const auto &Payload = Ast.node(Node).Payload;
    if (Payload.Kind != ast::AstNodeKind::CastExpression ||
        !Payload.Metadata.SemanticSpelling.empty() ||
        Payload.Metadata.MayThrow || Payload.Metadata.DoesNotReturn)
      return std::nullopt;
    const auto &Operands = Ast.outgoingEdges(Node);
    if (Operands.size() != 1)
      return std::nullopt;
    return Ast.edge(Operands.front()).Target;
  }

  [[nodiscard]] FlowFragment
  buildConditionalArm(ast::AstNodeId Node, std::optional<CfgValueId> Result) {
    if (!Result)
      return buildExpression(Node);
    const auto &Payload = Ast.node(Node).Payload;
    if (Payload.Metadata.IsTransparent)
      return buildConditionalArm(transparentExpressionChild(Node), Result);
    if (isConditionalExpression(Payload.Kind))
      return buildConditionalExpression(Node, Result);
    if (const auto Operand = implicitConversionOperand(Node)) {
      auto Flow = buildConditionalArm(*Operand, Result);
      for (auto &ExitEdge : Flow.Exits) {
        // Each normal exit ends with the write to the shared result.
        auto &Write = ExitEdge.Writes.back();
        auto Conversion = conversionExpression(Payload.Metadata);
        Conversion.Operands.push_back(std::move(Write.Expression));
        Write.Expression = std::move(Conversion);
      }
      return Flow;
    }
    const bool Inline =
        !Payload.Metadata.MayThrow && !Payload.Metadata.DoesNotReturn &&
        (Payload.Kind == ast::AstNodeKind::DeclarationReferenceExpression ||
         Payload.Kind == ast::AstNodeKind::LiteralExpression ||
         Values[Node.value()].has_value());
    auto Flow = Inline ? makeEmptyAnchor() : buildExpression(Node);
    for (auto &ExitEdge : Flow.Exits)
      ExitEdge.Writes.push_back({*Result, expression(Node)});
    return Flow;
  }

  [[nodiscard]] FlowFragment
  buildConditionalExpression(ast::AstNodeId Node,
                             std::optional<CfgValueId> Result = std::nullopt) {
    const auto Operands = conditionalOperands(Node);
    if (const auto Selected = selectedCompileTimeArm(Node, Operands))
      return buildConditionalArm(*Selected, Result);

    const auto Prefix = buildConditionalPrefix(Node);
    const auto Selector = buildCondition(Operands.Selector);
    if (!Result && !Ast.node(Node).Payload.Metadata.HasVoidType)
      Result = newValue();
    const auto TrueBranch = branch(Selector, CfgEdgeKind::TrueBranch);
    const auto FalseBranch = branch(Selector, CfgEdgeKind::FalseBranch);
    auto Then = inBranch(
        TrueBranch, [&] { return buildConditionalArm(Operands.Then, Result); });
    const auto Else = inBranch(FalseBranch, [&] {
      return buildConditionalArm(Operands.Else, Result);
    });
    connect(Selector.TrueExits, Then.Entry, TrueBranch);
    connect(Selector.FalseExits, Else.Entry, FalseBranch);
    Then.Exits.insert(Then.Exits.end(), Else.Exits.begin(), Else.Exits.end());
    Then.Entry = Selector.Entry;
    Then.Value = Then.Exits.empty() ? std::nullopt : Result;
    if (Prefix) {
      connect(Prefix->Exits, Then.Entry);
      Then.Entry = Prefix->Entry;
    }
    return Then;
  }

  [[nodiscard]] FlowFragment lowerExpression(ast::AstNodeId Node) {
    const ast::AstNode &Payload = Ast.node(Node).Payload;

    if (Payload.Kind == ast::AstNodeKind::LambdaExpression)
      return buildLambda(Node);
    if (Payload.Metadata.ChildrenAreUnevaluated)
      return makeOperation(Node);
    if (Payload.Metadata.IsTransparent)
      return buildExpression(transparentExpressionChild(Node));

    if (Payload.Kind == ast::AstNodeKind::ThrowExpression)
      return buildThrow(Node);
    if (Payload.Kind == ast::AstNodeKind::CoAwaitExpression)
      return buildCoroutineSuspend(Node, "co_await");
    if (Payload.Kind == ast::AstNodeKind::CoYieldExpression)
      return buildCoroutineSuspend(Node, "co_yield");

    if (Payload.Kind == ast::AstNodeKind::BinaryExpression &&
        Payload.Metadata.Operator) {
      const std::string &Operator = *Payload.Metadata.Operator;
      if (Operator == "&&" || Operator == "||")
        return conditionAsValue(buildCondition(Node), Node);
      if (Operator == ",") {
        const auto Left = child(Node, ast::AstEdgeRole::LeftOperand);
        const auto Right = child(Node, ast::AstEdgeRole::RightOperand);
        if (!Left || !Right)
          fail(CfgBuildErrorCode::InvalidAst, Node,
               "comma expression is missing an operand");
        FlowFragment LeftFlow = buildExpression(*Left);
        FlowFragment RightFlow = buildExpression(*Right);
        connect(LeftFlow.Exits, RightFlow.Entry);
        LeftFlow.Exits = std::move(RightFlow.Exits);
        LeftFlow.Value = RightFlow.Value;
        return LeftFlow;
      }
      if (isAssignmentOperator(Operator)) {
        const std::vector<ast::AstNodeId> EvaluatedOperands =
            assignmentControlOperands(Node);
        if (!EvaluatedOperands.empty()) {
          FlowFragment Operands = buildSequence(EvaluatedOperands);
          FlowFragment Assignment = makeOperation(Node);
          connect(Operands.Exits, Assignment.Entry);
          Assignment.Entry = Operands.Entry;
          return Assignment;
        }
      }
    }

    if (isConditionalExpression(Payload.Kind))
      return buildConditionalExpression(Node);

    if (Payload.Metadata.Form == ast::ExpressionForm::InitializerList) {
      const auto Prefix = containsControlExpressionBelow(Node)
                              ? evaluateListElements(Node)
                              : std::nullopt;
      auto Operation = makeOperation(Node);
      if (Prefix) {
        connect(Prefix->Exits, Operation.Entry);
        Operation.Entry = Prefix->Entry;
      }
      return Operation;
    }

    const auto ControlChildren = controlOperands(Node);
    if (!ControlChildren.empty()) {
      FlowFragment Prefix = buildSequence(ControlChildren);
      FlowFragment Operation = makeOperation(Node);
      connect(Prefix.Exits, Operation.Entry);
      Operation.Entry = Prefix.Entry;
      return Operation;
    }
    return makeOperation(Node);
  }

  [[nodiscard]] FlowFragment conditionAsValue(ConditionFragment Condition,
                                              ast::AstNodeId Origin) {
    const auto Value = newValue();
    auto WriteOutcome = [&](std::vector<FragmentExit> &Exits,
                            const char *Literal) {
      for (auto &Edge : Exits) {
        Edge.AstOrigin = Origin;
        Edge.Writes.push_back(
            {Value, {CfgExpressionKind::Literal, "bool", Literal}});
      }
    };
    WriteOutcome(Condition.TrueExits, "true");
    WriteOutcome(Condition.FalseExits, "false");
    auto Exits = std::move(Condition.TrueExits);
    Exits.insert(Exits.end(), Condition.FalseExits.begin(),
                 Condition.FalseExits.end());
    return {Condition.Entry, std::move(Exits), Value};
  }

  [[nodiscard]] bool containsControlExpression(ast::AstNodeId Node) const {
    const ast::AstNode &Payload = Ast.node(Node).Payload;
    if (Payload.Metadata.IsTransparent)
      return containsControlExpression(transparentExpressionChild(Node));
    if (Payload.Kind == ast::AstNodeKind::LambdaExpression) {
      for (const ast::AstEdgeId EdgeId : Ast.outgoingEdges(Node)) {
        const ast::AstGraph::Edge &Edge = Ast.edge(EdgeId);
        if (Edge.Payload.Role != ast::AstEdgeRole::LambdaBody &&
            containsControlExpression(Edge.Target))
          return true;
      }
      return false;
    }
    if (Payload.Metadata.MayThrow || Payload.Metadata.DoesNotReturn)
      return true;
    if (Payload.Metadata.ChildrenAreUnevaluated)
      return false;
    switch (Payload.Kind) {
    case ast::AstNodeKind::IfStatement:
    case ast::AstNodeKind::ConstexprIfStatement:
    case ast::AstNodeKind::SwitchStatement:
    case ast::AstNodeKind::ForStatement:
    case ast::AstNodeKind::RangeForStatement:
    case ast::AstNodeKind::WhileStatement:
    case ast::AstNodeKind::DoStatement:
    case ast::AstNodeKind::ReturnStatement:
    case ast::AstNodeKind::BreakStatement:
    case ast::AstNodeKind::ContinueStatement:
    case ast::AstNodeKind::GotoStatement:
    case ast::AstNodeKind::IndirectGotoStatement:
    case ast::AstNodeKind::LabelStatement:
    case ast::AstNodeKind::TryStatement:
    case ast::AstNodeKind::CoroutineBodyStatement:
    case ast::AstNodeKind::CoReturnStatement:
      return true;
    default:
      break;
    }
    if (Payload.Kind == ast::AstNodeKind::AsmStatement &&
        Payload.Metadata.IsAsmGoto)
      return true;
    if (isConditionalExpression(Payload.Kind) ||
        Payload.Kind == ast::AstNodeKind::ThrowExpression ||
        Payload.Kind == ast::AstNodeKind::CoAwaitExpression ||
        Payload.Kind == ast::AstNodeKind::CoYieldExpression)
      return true;
    if (Payload.Kind == ast::AstNodeKind::BinaryExpression &&
        Payload.Metadata.Operator) {
      const std::string &Operator = *Payload.Metadata.Operator;
      if (Operator == "&&" || Operator == "||" || Operator == ",")
        return true;
    }
    return containsControlExpressionBelow(Node);
  }

  [[nodiscard]] bool containsControlExpressionBelow(ast::AstNodeId Node) const {
    for (const ast::AstNodeId Child : children(Node)) {
      if (containsControlExpression(Child))
        return true;
    }
    return false;
  }

  void resolveLabelBranches() {
    for (const PendingLabelBranch &Branch : PendingLabelBranches) {
      const auto Target = Labels.find(Branch.Label);
      if (Target == Labels.end())
        fail(CfgBuildErrorCode::UnresolvedLabel, Branch.Origin,
             "unresolved label " + Branch.Label);
      if (Branch.Kind == CfgEdgeKind::Flow)
        addEdge(Branch.Node, Target->second, Branch.Kind, Branch.Origin, {},
                {jump(Branch.Origin, CfgTransferKind::Goto, Branch.Label)});
      else
        addEdge(Branch.Node, Target->second, Branch.Kind, Branch.Origin,
                Branch.Label);
    }
  }

  const ast::FunctionAstGraph &FunctionGraph;
  const ast::AstGraph &Ast;
  CfgGraph Graph;
  CfgStructureBuilder Structure;
  std::vector<std::optional<CfgValueId>> Values;
  std::size_t ValueCount = 0;
  std::vector<bool> Transparent;
  CfgNodeId Entry{0};
  CfgNodeId Exit{0};
  std::vector<CfgNodeId> BreakTargets;
  std::vector<CfgNodeId> ContinueTargets;
  std::optional<CfgNodeId> Terminate;
  std::vector<ExceptionScope> ExceptionScopes;
  std::vector<SwitchScope *> SwitchScopes;
  std::unordered_map<std::string, CfgNodeId> Labels;
  std::vector<PendingLabelBranch> PendingLabelBranches;
  std::vector<std::string> AllLabels;
  std::vector<std::string> AddressTakenLabels;
};

} // namespace

FunctionCfgBuildResult
buildFunctionCfgGraph(const ast::FunctionAstGraph &AstGraph) {
  try {
    return FunctionCfgBuilder(AstGraph).build();
  } catch (BuildFailure &Failure) {
    return std::move(Failure.Error);
  } catch (const std::invalid_argument &Error) {
    return CfgBuildError{CfgBuildErrorCode::InternalInvariant,
                         AstGraph.function().Id, std::nullopt,
                         std::string("constructed CFG is invalid: ") +
                             Error.what()};
  }
}

FunctionCfgGraphsBuildResult
buildFunctionCfgGraphs(const ast::FunctionAstGraphs &AstGraphs) {
  FunctionCfgGraphs Result;
  Result.reserve(AstGraphs.size());
  for (const ast::FunctionAstGraph &AstGraph : AstGraphs) {
    FunctionCfgBuildResult FunctionResult = buildFunctionCfgGraph(AstGraph);
    if (auto *Error = std::get_if<CfgBuildError>(&FunctionResult))
      return std::move(*Error);
    Result.push_back(std::move(std::get<FunctionCfgGraph>(FunctionResult)));
  }
  return Result;
}

} // namespace mycpptools::cfg
