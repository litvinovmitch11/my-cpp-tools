#include "mycpptools/cdg/cdg_builder.hpp"
#include "mycpptools/cfg/cfg_builder.hpp"
#include "mycpptools/clang/ast_graph_builder.hpp"

#include "support/test_support.hpp"
#include "clang/Tooling/CompilationDatabase.h"
#include "clang/Tooling/Tooling.h"

#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ast = mycpptools::ast;
namespace cdg = mycpptools::cdg;
namespace cfg = mycpptools::cfg;
namespace frontend = mycpptools::clang_frontend;

static std::string fixturePath(const std::string &Name) {
  return std::string(MYCPPTOOLS_AST_FIXTURE_DIR) + '/' + Name;
}

static std::string readFile(const std::string &Path) {
  std::ifstream Input(Path);
  return std::string(std::istreambuf_iterator<char>(Input),
                     std::istreambuf_iterator<char>());
}

static frontend::AstGraphBuildStatus
build(const std::vector<std::string> &Sources, ast::FunctionAstGraphs &Graphs) {
  clang::tooling::FixedCompilationDatabase Compilations(
      ".", {"-std=c++20", "-fsyntax-only"});
  clang::tooling::ClangTool Tool(Compilations, Sources);
  return frontend::buildFunctionAstGraphs(Tool, Graphs);
}

static void mapsMacroExpansionRangesToTheMainFile() {
  const std::string Path = fixturePath("macro_expansion.cpp");
  const std::string Source = readFile(Path);
  const std::size_t Invocation = Source.find("DEFINE_FUNCTION(expanded)");
  ast::FunctionAstGraphs Graphs;

  MYCPPTOOLS_EXPECT_EQ(build({Path}, Graphs),
                       frontend::AstGraphBuildStatus::Success);
  MYCPPTOOLS_EXPECT_EQ(Graphs.size(), 1U);
  MYCPPTOOLS_EXPECT_EQ(Graphs[0].function().Name, "expanded");
  MYCPPTOOLS_EXPECT_TRUE(Graphs[0].function().Definition.has_value());
  MYCPPTOOLS_EXPECT_EQ(Graphs[0].function().Definition->BeginOffset,
                       Invocation);
  MYCPPTOOLS_EXPECT_EQ(Graphs[0].function().Definition->EndOffset,
                       Invocation + std::string("DEFINE_FUNCTION").size());

  const ast::AstGraph &Graph = Graphs[0].graph();
  const ast::AstNode &Root = Graph.node(*Graph.root()).Payload;
  MYCPPTOOLS_EXPECT_TRUE(Root.Metadata.Source.has_value());
  MYCPPTOOLS_EXPECT_EQ(Root.Metadata.Source->BeginOffset, Invocation);
  MYCPPTOOLS_EXPECT_EQ(Root.Metadata.Source->EndOffset,
                       Graphs[0].function().Definition->EndOffset);
}

static void collectsEveryMainFileInOneToolRun() {
  const std::string FirstPath = fixturePath("multi_file_first.cpp");
  const std::string SecondPath = fixturePath("multi_file_second.cpp");
  ast::FunctionAstGraphs Graphs;

  MYCPPTOOLS_EXPECT_EQ(build({FirstPath, SecondPath}, Graphs),
                       frontend::AstGraphBuildStatus::Success);
  MYCPPTOOLS_EXPECT_EQ(Graphs.size(), 2U);
  MYCPPTOOLS_EXPECT_EQ(Graphs[0].function().Name, "first");
  MYCPPTOOLS_EXPECT_EQ(Graphs[1].function().Name, "second");
  MYCPPTOOLS_EXPECT_TRUE(Graphs[0].function().Id != Graphs[1].function().Id);
  MYCPPTOOLS_EXPECT_EQ(Graphs[0].function().Definition->BeginOffset, 0U);
  MYCPPTOOLS_EXPECT_EQ(Graphs[1].function().Definition->BeginOffset, 0U);
}

static void distinguishesNothrowRangeCallsFromTheirArguments() {
  ast::FunctionAstGraphs Graphs;
  MYCPPTOOLS_EXPECT_EQ(build({fixturePath("range_for_noexcept.cpp")}, Graphs),
                       frontend::AstGraphBuildStatus::Success);
  MYCPPTOOLS_EXPECT_EQ(Graphs.size(), 2U);

  for (const auto &Function : Graphs) {
    const bool HasThrowingArgument =
        Function.function().Name == "sumRangeWithDefault";
    bool FoundRange = false;
    for (const auto &Node : Function.graph().nodes()) {
      const auto &Semantics = Node.Payload.Metadata.RangeFor;
      if (!Semantics)
        continue;
      FoundRange = true;
      MYCPPTOOLS_EXPECT_EQ(Semantics->BeginMayThrow, HasThrowingArgument);
      MYCPPTOOLS_EXPECT_TRUE(!Semantics->EndMayThrow);
      MYCPPTOOLS_EXPECT_EQ(Semantics->Lookup, ast::RangeLookup::Member);
      MYCPPTOOLS_EXPECT_TRUE(Semantics->ConditionMayThrow);
      MYCPPTOOLS_EXPECT_TRUE(!Semantics->ElementMayThrow);
      MYCPPTOOLS_EXPECT_TRUE(!Semantics->IncrementMayThrow);
    }
    MYCPPTOOLS_EXPECT_TRUE(FoundRange);
  }
}

static const cfg::FunctionCfgGraph &controlGraph(std::string_view Name) {
  static const auto Graphs = [] {
    ast::FunctionAstGraphs AstGraphs;
    const std::string Examples = MYCPPTOOLS_EXAMPLE_DIR;
    MYCPPTOOLS_EXPECT_EQ(build({Examples + "/cdg_hierarchy.cpp",
                                Examples + "/constant_conditions.cpp",
                                Examples + "/control_semantics.cpp",
                                Examples + "/coroutines.cpp",
                                Examples + "/exceptions_and_labels.cpp",
                                Examples + "/templates_and_methods.cpp"},
                               AstGraphs),
                         frontend::AstGraphBuildStatus::Success);
    auto Result = cfg::buildFunctionCfgGraphs(AstGraphs);
    if (const auto *Error = std::get_if<cfg::CfgBuildError>(&Result))
      throw mycpptools::test::Failure(Error->Message);
    return std::get<cfg::FunctionCfgGraphs>(std::move(Result));
  }();
  for (const auto &Graph : Graphs) {
    if (Graph.function().Name == Name)
      return Graph;
  }
  throw mycpptools::test::Failure("missing CFG for " + std::string(Name));
}

static const cfg::CfgGraph::Edge &
findEdge(const cfg::FunctionCfgGraph &Function, cfg::CfgEdgeKind Kind,
         std::string_view SourceLabel, std::string_view TargetLabel) {
  const auto &Graph = Function.graph();
  for (const auto &Edge : Graph.edges()) {
    if (Edge.Payload.Kind == Kind &&
        Graph.node(Edge.Source).Payload.Display.Label == SourceLabel &&
        Graph.node(Edge.Target).Payload.Display.Label == TargetLabel)
      return Edge;
  }
  throw mycpptools::test::Failure("missing edge from " +
                                  std::string(SourceLabel) + " to " +
                                  std::string(TargetLabel));
}

static void preservesThrowingArmsAndSequencedOperands() {
  const auto &Branch = controlGraph("throwingTestArm");
  const auto &Throw =
      findEdge(Branch, cfg::CfgEdgeKind::ExceptionBranch, "throw 1", "Exit");
  MYCPPTOOLS_EXPECT_EQ(Branch.graph().outgoingEdges(Throw.Source).size(), 1U);

  const auto &Shift = controlGraph("sequencedShift");
  (void)findEdge(Shift, cfg::CfgEdgeKind::Flow, "Value++", "nextValue()");
  const auto &Call = controlGraph("sequencedIndirectCall");
  (void)findEdge(Call, cfg::CfgEdgeKind::Flow, "CallbackSlot", "nextValue()");

  const auto &Cast = controlGraph("explicitConversion");
  (void)findEdge(Cast, cfg::CfgEdgeKind::Flow, "Entry",
                 "return static_cast<int>(Value)");
  (void)findEdge(controlGraph("explicitReferenceConversion"),
                 cfg::CfgEdgeKind::Flow, "Entry",
                 "return static_cast<int &>(Value)");
}

static const cfg::CfgExpression &
returnedExpression(const cfg::FunctionCfgGraph &Function,
                   const cfg::CfgGraph::Edge &Incoming) {
  const auto &Return = Function.graph().node(Incoming.Target).Payload;
  MYCPPTOOLS_EXPECT_EQ(Return.Metadata.Transfer, cfg::CfgTransferKind::Return);
  MYCPPTOOLS_EXPECT_TRUE(Return.Action && Return.Action->Expression);
  return *Return.Action->Expression;
}

static void returnsEachConditionalReferenceDirectly() {
  const auto &Function = controlGraph("conditionalReference");
  const auto &True =
      findEdge(Function, cfg::CfgEdgeKind::TrueBranch, "Flag", "return Left");
  const auto &False =
      findEdge(Function, cfg::CfgEdgeKind::FalseBranch, "Flag", "return Right");
  MYCPPTOOLS_EXPECT_TRUE(True.Payload.Writes.empty());
  MYCPPTOOLS_EXPECT_TRUE(False.Payload.Writes.empty());
  const auto &Left = returnedExpression(Function, True);
  const auto &Right = returnedExpression(Function, False);
  MYCPPTOOLS_EXPECT_EQ(Left.Symbol, Function.parameters()[1].Symbol);
  MYCPPTOOLS_EXPECT_EQ(Right.Symbol, Function.parameters()[2].Symbol);
  MYCPPTOOLS_EXPECT_EQ(Left.Category, ast::ValueCategory::LValue);
  MYCPPTOOLS_EXPECT_EQ(Right.Category, ast::ValueCategory::LValue);
}

static void retainsExceptionalArmsAndOmitsVoidResultWrites() {
  const auto &Throwing = controlGraph("throwingValueArm");
  (void)findEdge(Throwing, cfg::CfgEdgeKind::TrueBranch, "Flag", "nextValue()");
  (void)findEdge(Throwing, cfg::CfgEdgeKind::ExceptionBranch, "nextValue()",
                 "Exit");
  const auto &Fallback =
      findEdge(Throwing, cfg::CfgEdgeKind::FalseBranch, "Flag", "return Value");
  const auto &Conversion = returnedExpression(Throwing, Fallback);
  MYCPPTOOLS_EXPECT_EQ(Conversion.Kind, cfg::CfgExpressionKind::Conversion);
  MYCPPTOOLS_EXPECT_EQ(Conversion.Type, "double");

  const auto &ExplicitThrow = controlGraph("returnOrThrow");
  (void)findEdge(ExplicitThrow, cfg::CfgEdgeKind::FalseBranch, "Flag",
                 "throw 1");
  (void)findEdge(ExplicitThrow, cfg::CfgEdgeKind::ExceptionBranch, "throw 1",
                 "Exit");
  (void)findEdge(ExplicitThrow, cfg::CfgEdgeKind::TrueBranch, "Flag",
                 "return Value");

  const auto &Void = controlGraph("conditionalVoidReturn");
  (void)findEdge(Void, cfg::CfgEdgeKind::TrueBranch, "Flag", "consume(1)");
  (void)findEdge(Void, cfg::CfgEdgeKind::FalseBranch, "Flag", "consume(2)");
  (void)findEdge(Void, cfg::CfgEdgeKind::Flow, "consume(1)", "return");
  (void)findEdge(Void, cfg::CfgEdgeKind::Flow, "consume(2)", "return");
  for (const auto &Edge : Void.graph().edges())
    MYCPPTOOLS_EXPECT_TRUE(Edge.Payload.Writes.empty());
}

static void splitsNestedReturnsAndKeepsEachPredicateEvaluation() {
  const auto &Known = controlGraph("nestedKnownSelector");
  const auto &Selected =
      findEdge(Known, cfg::CfgEdgeKind::FalseBranch, "1 < 0", "return Left");
  MYCPPTOOLS_EXPECT_EQ(Known.graph().outgoingEdges(Selected.Source).size(), 1U);
  const auto Reachable = cfg::computeReachableNodes(Known);
  for (const auto &Node : Known.graph().nodes()) {
    if (Node.Payload.Display.Label == "return Right + 1")
      MYCPPTOOLS_EXPECT_TRUE(!Reachable[Node.Id.value()]);
  }

  const auto &Repeated = controlGraph("nestedRepeatedSelector");
  const auto &First = findEdge(Repeated, cfg::CfgEdgeKind::TrueBranch,
                               "Left < Right", "return Right");
  const auto &Second = findEdge(Repeated, cfg::CfgEdgeKind::TrueBranch,
                                "Left < Right", "return 1");
  const auto &Reevaluate = findEdge(Repeated, cfg::CfgEdgeKind::FalseBranch,
                                    "Left < Right", "Left < Right");
  (void)findEdge(Repeated, cfg::CfgEdgeKind::FalseBranch, "Left < Right",
                 "return Right + 1");
  MYCPPTOOLS_EXPECT_EQ(Reevaluate.Source, First.Source);
  MYCPPTOOLS_EXPECT_EQ(Reevaluate.Target, Second.Source);
  for (const auto &Edge : Repeated.graph().edges())
    MYCPPTOOLS_EXPECT_TRUE(Edge.Payload.Writes.empty());

  const auto &Converted = controlGraph("nestedConvertedValue");
  const auto &ConvertedArm =
      findEdge(Converted, cfg::CfgEdgeKind::TrueBranch, "Inner", "return A");
  const auto &Result = returnedExpression(Converted, ConvertedArm);
  MYCPPTOOLS_EXPECT_EQ(Result.Kind, cfg::CfgExpressionKind::Conversion);
  MYCPPTOOLS_EXPECT_EQ(Result.Type, "double");

  (void)findEdge(controlGraph("selectorWithSideEffect"), cfg::CfgEdgeKind::Flow,
                 "Flag = false", "1 < 0");
}

static void nestedConditionalInitializersShareOneResult() {
  const auto &Converted = controlGraph("nestedConvertedInitializer");
  const auto &Inner = findEdge(Converted, cfg::CfgEdgeKind::TrueBranch, "Inner",
                               "const double Result = %0");
  const auto &Outer = findEdge(Converted, cfg::CfgEdgeKind::FalseBranch,
                               "Outer", "const double Result = %0");
  MYCPPTOOLS_EXPECT_EQ(Inner.Payload.Writes.size(), 1U);
  MYCPPTOOLS_EXPECT_EQ(Outer.Payload.Writes.size(), 1U);
  MYCPPTOOLS_EXPECT_EQ(Inner.Payload.Writes.front().Destination,
                       Outer.Payload.Writes.front().Destination);
  const auto &Conversion = Inner.Payload.Writes.front().Expression;
  MYCPPTOOLS_EXPECT_EQ(Conversion.Kind, cfg::CfgExpressionKind::Conversion);
  MYCPPTOOLS_EXPECT_EQ(Conversion.Type, "double");
  MYCPPTOOLS_EXPECT_EQ(cfg::displayExpression(Conversion), "A");
}

static void modelsTheImplicitReceiverInMemberAccess() {
  const auto &Method = controlGraph("increment");
  const auto &Return = findEdge(Method, cfg::CfgEdgeKind::Flow,
                                "Value += Amount", "return this->Value");
  const auto &Action = Method.graph().node(Return.Target).Payload.Action;
  MYCPPTOOLS_EXPECT_TRUE(Action && Action->Expression);
  const auto &Conversion = *Action->Expression;
  MYCPPTOOLS_EXPECT_EQ(Conversion.Operands.size(), 1U);
  const auto &Member = Conversion.Operands.front();
  MYCPPTOOLS_EXPECT_EQ(Member.Kind, cfg::CfgExpressionKind::Member);
  MYCPPTOOLS_EXPECT_EQ(Member.Operands.size(), 1U);
  MYCPPTOOLS_EXPECT_EQ(Member.Operands.front().Kind,
                       cfg::CfgExpressionKind::This);
}

static void routesExceptionsFromDefaultArguments() {
  const auto &Uncaught = controlGraph("defaultArgumentTermination");
  const auto &Stop = findEdge(Uncaught, cfg::CfgEdgeKind::ExceptionBranch,
                              "default argument", "std::terminate");
  MYCPPTOOLS_EXPECT_EQ(Uncaught.graph().node(Stop.Target).Payload.Kind,
                       cfg::CfgNodeKind::NoReturn);

  const auto &Caught = controlGraph("defaultArgumentCaught");
  (void)findEdge(Caught, cfg::CfgEdgeKind::ExceptionBranch, "default argument",
                 "exception dispatch");
  for (const auto &Node : Caught.graph().nodes())
    MYCPPTOOLS_EXPECT_TRUE(Node.Payload.Kind != cfg::CfgNodeKind::NoReturn);
}

static void preservesRangeTypesAndBindingIdentities() {
  const auto &Structured = controlGraph("structuredRange");
  for (const auto &Node : Structured.graph().nodes()) {
    if (!Node.Payload.Action || Node.Payload.Action->Bindings.empty())
      continue;
    const auto &Bindings = Node.Payload.Action->Bindings;
    MYCPPTOOLS_EXPECT_EQ(Bindings.size(), 2U);
    MYCPPTOOLS_EXPECT_EQ(Bindings[0].Text, "Left");
    MYCPPTOOLS_EXPECT_EQ(Bindings[1].Text, "Right");
    MYCPPTOOLS_EXPECT_TRUE(Bindings[0].Symbol && Bindings[1].Symbol);
    MYCPPTOOLS_EXPECT_TRUE(Bindings[0].Symbol != Bindings[1].Symbol);

    const auto Next = Structured.graph().outgoingEdges(Node.Id).front();
    const auto &Body =
        Structured.graph().node(Structured.graph().edge(Next).Target);
    MYCPPTOOLS_EXPECT_TRUE(Body.Payload.Action &&
                           Body.Payload.Action->Expression);
    MYCPPTOOLS_EXPECT_EQ(Body.Payload.Action->Expression->Operands.size(), 2U);
    MYCPPTOOLS_EXPECT_EQ(Body.Payload.Action->Expression->Operands[0].Symbol,
                         Bindings[0].Symbol);
    const auto &Right = Body.Payload.Action->Expression->Operands[1];
    MYCPPTOOLS_EXPECT_EQ(Right.Operands.size(), 1U);
    MYCPPTOOLS_EXPECT_EQ(Right.Operands[0].Symbol, Bindings[1].Symbol);
    const auto &Matrix = controlGraph("matrixRange");
    (void)findEdge(Matrix, cfg::CfgEdgeKind::Flow, "int (&Row)[3] = *%begin1",
                   "++Row[0]");
    return;
  }
  throw mycpptools::test::Failure("missing structured binding action");
}

static void modelsDependentRangeOutcomes() {
  const auto &Array = controlGraph("dependentArrayRange");
  (void)findEdge(Array, cfg::CfgEdgeKind::Flow, "int * %end2 = %range0 + N",
                 "%begin1 != %end2");
  for (const auto &Edge : Array.graph().edges())
    MYCPPTOOLS_EXPECT_TRUE(Edge.Payload.Kind !=
                           cfg::CfgEdgeKind::ExceptionBranch);
  const auto &Unknown = controlGraph("dependentProtocol");
  (void)findEdge(Unknown, cfg::CfgEdgeKind::ExceptionBranch, "%begin1 != %end2",
                 "Exit");
}

static void usesTheResumedCoroutineValueAsTheCondition() {
  const auto &Await = controlGraph("awaitInCondition");
  const auto &Graph = Await.graph();
  for (const auto &Edge : Graph.edges()) {
    if (Edge.Payload.Writes.empty())
      continue;
    const auto &Write = Edge.Payload.Writes.front();
    if (Write.Expression.Text != "resume result")
      continue;
    const auto &Action = Graph.node(Edge.Target).Payload.Action;
    MYCPPTOOLS_EXPECT_TRUE(Action && Action->Expression &&
                           Action->Expression->Value);
    MYCPPTOOLS_EXPECT_EQ(*Action->Expression->Value, Write.Destination);
    MYCPPTOOLS_EXPECT_EQ(Action->Kind, cfg::CfgActionKind::Test);
    return;
  }
  throw mycpptools::test::Failure("missing coroutine result");
}

static void omitsFilePathsFromAnonymousTypeSpellings() {
  const std::string Path = std::string(MYCPPTOOLS_EXAMPLE_DIR) + "/lambdas.cpp";
  ast::FunctionAstGraphs AstGraphs;
  MYCPPTOOLS_EXPECT_EQ(build({Path}, AstGraphs),
                       frontend::AstGraphBuildStatus::Success);
  bool SawLambdaType = false;
  for (const auto &Function : AstGraphs) {
    for (const auto &Node : Function.graph().nodes()) {
      const auto &Metadata = Node.Payload.Metadata;
      if (Metadata.TypeName) {
        SawLambdaType |=
            Metadata.TypeName->find("(lambda)") != std::string::npos;
        MYCPPTOOLS_EXPECT_TRUE(Metadata.TypeName->find(Path) ==
                               std::string::npos);
      }
      MYCPPTOOLS_EXPECT_TRUE(Metadata.Declarator.find(Path) ==
                             std::string::npos);
    }
  }
  MYCPPTOOLS_EXPECT_TRUE(SawLambdaType);

  const auto &Contextual = controlGraph("contextualSourceName");
  const std::string Example =
      std::string(MYCPPTOOLS_EXAMPLE_DIR) + "/control_semantics.cpp";
  const auto &Direct = controlGraph("directSourceName");
  (void)findEdge(Direct, cfg::CfgEdgeKind::Flow, "Entry", "return SOURCE_NAME");
  bool SawMacro = false;
  for (const auto &Node : Contextual.graph().nodes()) {
    const auto &Label = Node.Payload.Display.Label;
    SawMacro |= Label.find("SOURCE_NAME") != std::string::npos;
    MYCPPTOOLS_EXPECT_TRUE(Label.find(Example) == std::string::npos);
  }
  MYCPPTOOLS_EXPECT_TRUE(SawMacro);
}

static void separatesKnownThrowsFromUnknownCallExceptions() {
  const auto &Function = controlGraph("parseOrDefault");
  const auto &Graph = Function.graph();
  const auto &Caught = findEdge(Function, cfg::CfgEdgeKind::ExceptionBranch,
                                "throw Value", "return 0");
  MYCPPTOOLS_EXPECT_EQ(Caught.Payload.Label,
                       std::optional<std::string>("catch int"));
  MYCPPTOOLS_EXPECT_EQ(Graph.outgoingEdges(Caught.Source).size(), 1U);
  const auto &Unknown = findEdge(Function, cfg::CfgEdgeKind::ExceptionBranch,
                                 "parse(Value)", "exception dispatch");
  MYCPPTOOLS_EXPECT_EQ(Graph.outgoingEdges(Unknown.Target).size(), 2U);
  (void)findEdge(Function, cfg::CfgEdgeKind::ExceptionBranch,
                 "exception dispatch", "Exit");
  for (const auto &Node : Graph.nodes()) {
    MYCPPTOOLS_EXPECT_TRUE(Node.Payload.Display.Label != "catch int");
    MYCPPTOOLS_EXPECT_TRUE(Node.Payload.Display.Label != "int");
  }
}

static void resolvesOrderedHandlersAndPreservesRealCatchInitialization() {
  const auto &Known = controlGraph("firstMatchingHandler");
  const auto &Caught =
      findEdge(Known, cfg::CfgEdgeKind::ExceptionBranch, "throw 7",
               "const int &Error = exception object");
  const auto &Action = Known.graph().node(Caught.Target).Payload.Action;
  MYCPPTOOLS_EXPECT_TRUE(Action && Action->Expression && Action->Binding);
  MYCPPTOOLS_EXPECT_EQ(Action->Kind, cfg::CfgActionKind::Declare);
  MYCPPTOOLS_EXPECT_EQ(Action->Expression->Kind,
                       cfg::CfgExpressionKind::CaughtException);
  MYCPPTOOLS_EXPECT_EQ(Action->Binding->Text, "Error");
  const auto Reachable = cfg::computeReachableNodes(Known);
  for (const auto &Node : Known.graph().nodes()) {
    MYCPPTOOLS_EXPECT_TRUE(Node.Payload.Display.Label != "exception dispatch");
    if (Node.Payload.Display.Label == "return -1" ||
        Node.Payload.Display.Label == "return -2")
      MYCPPTOOLS_EXPECT_TRUE(!Reachable[Node.Id.value()]);
  }

  const auto &Empty = controlGraph("emptyHandler");
  const auto &Direct =
      findEdge(Empty, cfg::CfgEdgeKind::ExceptionBranch, "throw 7", "return 0");
  MYCPPTOOLS_EXPECT_EQ(Direct.Payload.Label,
                       std::optional<std::string>("catch int"));

  const auto &Copy = controlGraph("catchByValueWithoutName");
  const auto &Terminated = findEdge(
      Copy, cfg::CfgEdgeKind::ExceptionBranch,
      "copy exception object to unnamed ErrorObject", "std::terminate");
  const auto &Declaration = Copy.graph().node(Terminated.Source).Payload.Action;
  MYCPPTOOLS_EXPECT_TRUE(Declaration && Declaration->Expression);
  MYCPPTOOLS_EXPECT_EQ(Declaration->Expression->Kind,
                       cfg::CfgExpressionKind::CaughtException);
}

static void omitsImpossibleBranchesOfKnownConditions() {
  const auto &And = controlGraph("shortCircuitAnd");
  const auto &Or = controlGraph("shortCircuitOr");
  for (const auto *Function : {&And, &Or}) {
    const auto &Graph = Function->graph();
    const auto Reachable = cfg::computeReachableNodes(*Function);
    const auto Predicate =
        Graph.edge(Graph.outgoingEdges(Function->entry()).front()).Target;
    const auto &Branches = Graph.outgoingEdges(Predicate);
    MYCPPTOOLS_EXPECT_EQ(Branches.size(), 1U);
    const auto &Branch = Graph.edge(Branches.front());
    const bool IsOr = Function == &Or;
    MYCPPTOOLS_EXPECT_EQ(Branch.Payload.Kind,
                         IsOr ? cfg::CfgEdgeKind::TrueBranch
                              : cfg::CfgEdgeKind::FalseBranch);
    MYCPPTOOLS_EXPECT_EQ(Branch.Payload.Writes.size(), 1U);
    MYCPPTOOLS_EXPECT_EQ(Branch.Payload.Writes.front().Expression.Text,
                         IsOr ? "true" : "false");
    bool FoundSkippedCall = false;
    for (const auto &Node : Graph.nodes()) {
      if (Node.Payload.Display.Label == "check()") {
        FoundSkippedCall = true;
        MYCPPTOOLS_EXPECT_TRUE(!Reachable[Node.Id.value()]);
      }
    }
    MYCPPTOOLS_EXPECT_TRUE(FoundSkippedCall);
  }

  const auto &Loop = controlGraph("repeatForever");
  const auto &Body =
      findEdge(Loop, cfg::CfgEdgeKind::TrueBranch, "1 < 2", "tick()");
  MYCPPTOOLS_EXPECT_EQ(Loop.graph().outgoingEdges(Body.Source).size(), 1U);
  MYCPPTOOLS_EXPECT_TRUE(
      !cfg::computeReachableNodes(Loop)[Loop.exit().value()]);

  const auto &WithBreak = controlGraph("repeatUntilBreak");
  const auto &Break =
      findEdge(WithBreak, cfg::CfgEdgeKind::TrueBranch, "Stop", "Exit");
  MYCPPTOOLS_EXPECT_EQ(Break.Payload.Jumps.size(), 1U);
  MYCPPTOOLS_EXPECT_EQ(Break.Payload.Jumps.front().Kind,
                       cfg::CfgTransferKind::Break);
  MYCPPTOOLS_EXPECT_TRUE(
      cfg::computeReachableNodes(WithBreak)[WithBreak.exit().value()]);

  const auto &SideEffect = controlGraph("evaluateBeforeBranching");
  (void)findEdge(SideEffect, cfg::CfgEdgeKind::Flow, "Entry", "Flag = false");
  (void)findEdge(SideEffect, cfg::CfgEdgeKind::Flow, "Flag = false", "true");
  const auto &Taken =
      findEdge(SideEffect, cfg::CfgEdgeKind::TrueBranch, "true", "tick()");
  MYCPPTOOLS_EXPECT_EQ(SideEffect.graph().outgoingEdges(Taken.Source).size(),
                       1U);
}

static void expectStructuralParent(const cdg::FunctionCdgGraph &Function,
                                   std::string_view Child,
                                   std::string_view Parent,
                                   std::optional<cfg::CfgEdgeKind> Outcome = {},
                                   std::optional<std::string_view> Label = {}) {
  const auto &Graph = Function.graph();
  for (const auto &Edge : Graph.edges()) {
    if (Edge.Payload.Kind != cdg::CdgEdgeKind::Structural ||
        Graph.node(Edge.Target).Payload.Display.Label != Child)
      continue;
    MYCPPTOOLS_EXPECT_EQ(Graph.node(Edge.Source).Payload.Display.Label, Parent);
    MYCPPTOOLS_EXPECT_EQ(Edge.Payload.Outcome, Outcome);
    MYCPPTOOLS_EXPECT_EQ(Edge.Payload.Label, Label);
    return;
  }
  throw mycpptools::test::Failure("missing CDG parent of " +
                                  std::string(Child));
}

static void expectRepeatedConditions(const cdg::FunctionCdgGraph &Function,
                                     const std::vector<std::string> &Expected) {
  const auto &Graph = Function.graph();
  std::vector<std::string> Actual;
  for (const auto &Edge : Graph.edges()) {
    if (Edge.Payload.Kind == cdg::CdgEdgeKind::LoopRepetition) {
      MYCPPTOOLS_EXPECT_EQ(Edge.Source, Edge.Target);
      Actual.push_back(Graph.node(Edge.Source).Payload.Display.Label);
    }
  }
  MYCPPTOOLS_EXPECT_EQ(Actual, Expected);
}

static void buildsTheLectureHierarchy() {
  const auto Fib = cdg::buildFunctionCdgGraph(controlGraph("fib"));
  const auto True = cfg::CfgEdgeKind::TrueBranch;
  for (const auto *Node :
       {"int a = 0", "int b = 1", "n < 2", "i = 1", "i < n", "return c"})
    expectStructuralParent(Fib, Node, "Entry");
  expectStructuralParent(Fib, "return n", "n < 2", True);
  for (const auto *Node : {"c = a + b", "a = b", "b = c", "i++"})
    expectStructuralParent(Fib, Node, "i < n", True);
  expectRepeatedConditions(Fib, {"i < n"});

  const auto Early = cdg::buildFunctionCdgGraph(controlGraph("earlyReturn"));
  const auto Else = cdg::buildFunctionCdgGraph(controlGraph("explicitElse"));
  expectStructuralParent(Early, "return 1", "p", True);
  expectStructuralParent(Else, "return 1", "p", True);
  expectStructuralParent(Early, "return 0", "Entry");
  expectStructuralParent(Else, "return 0", "p", cfg::CfgEdgeKind::FalseBranch);

  const auto Nested = cdg::buildFunctionCdgGraph(controlGraph("nestedLoop"));
  expectStructuralParent(Nested, "--n", "n > 0", True);
  expectStructuralParent(Nested, "stop", "n > 0", True);
  expectStructuralParent(Nested, "return 1", "stop", True);
  expectStructuralParent(Nested, "return 0", "Entry");
  expectRepeatedConditions(Nested, {"n > 0"});
}

static void distinguishesRepeatingLoopsFromBreakAndFirstIteration() {
  const auto InnerBreak =
      cdg::buildFunctionCdgGraph(controlGraph("breakInnerLoop"));
  expectStructuralParent(InnerBreak, "stop", "n > 0",
                         cfg::CfgEdgeKind::TrueBranch);
  expectRepeatedConditions(InnerBreak, {"n > 0"});

  const auto PostTest =
      cdg::buildFunctionCdgGraph(controlGraph("postTestLoop"));
  expectStructuralParent(PostTest, "--n", "Entry");
  expectStructuralParent(PostTest, "n == 0", "Entry");
  expectStructuralParent(PostTest, "again", "Entry");
  expectRepeatedConditions(PostTest, {"again"});
}

static void preservesExpressionChoicesAndFlattensResolvedTests() {
  const auto Compound =
      cdg::buildFunctionCdgGraph(controlGraph("compoundCondition"));
  expectStructuralParent(Compound, "left", "Entry");
  expectStructuralParent(Compound, "right", "left",
                         cfg::CfgEdgeKind::TrueBranch);
  expectStructuralParent(Compound, "return 1", "left",
                         cfg::CfgEdgeKind::TrueBranch);
  expectStructuralParent(Compound, "return 0", "Entry");
  const auto Resolved =
      cdg::buildFunctionCdgGraph(controlGraph("resolvedCondition"));
  expectStructuralParent(Resolved, "return 1", "Entry");
  const auto Negated =
      cdg::buildFunctionCdgGraph(controlGraph("negatedChoice"));
  expectStructuralParent(Negated, "return 1", "p",
                         cfg::CfgEdgeKind::FalseBranch);
  expectStructuralParent(Negated, "return 0", "p",
                         cfg::CfgEdgeKind::TrueBranch);
}

static void assignsCaseGroupsIndependentlyOfFallthroughAndJumps() {
  const auto Switch =
      cdg::buildFunctionCdgGraph(controlGraph("switchFallthrough"));
  const auto Case = cfg::CfgEdgeKind::CaseBranch;
  expectStructuralParent(Switch, "value += 2", "switch value", Case, "case 1");
  expectStructuralParent(Switch, "++value", "switch value", Case, "case 2");
  expectStructuralParent(Switch, "value *= 2", "switch value", Case, "case 2");
  expectStructuralParent(Switch, "--value", "switch value",
                         cfg::CfgEdgeKind::DefaultBranch, "default");
  expectStructuralParent(Switch, "return value", "Entry");

  const auto Nested =
      cdg::buildFunctionCdgGraph(controlGraph("nestedCaseLabels"));
  expectStructuralParent(Nested, "value++", "switch value",
                         cfg::CfgEdgeKind::CaseBranch, "case 1");
  expectStructuralParent(Nested, "value *= 2", "switch value",
                         cfg::CfgEdgeKind::CaseBranch, "case 1");
  expectStructuralParent(Nested, "value -= 3", "switch value",
                         cfg::CfgEdgeKind::CaseBranch, "case 1");
  expectStructuralParent(Nested, "return value", "Entry");

  const auto Default = cdg::buildFunctionCdgGraph(controlGraph("defaultOnly"));
  expectStructuralParent(Default, "return 1", "Entry");

  const auto Jump = cdg::buildFunctionCdgGraph(controlGraph("jumpToBranch"));
  expectStructuralParent(Jump, "return 1", "p", cfg::CfgEdgeKind::FalseBranch);
}

static void assignsCatchBodiesToTheirDispatchBranches() {
  const auto Exception = cfg::CfgEdgeKind::ExceptionBranch;
  const auto &Cfg = controlGraph("handlerScope");
  (void)findEdge(Cfg, Exception, "unknown()", "exception dispatch");
  (void)findEdge(Cfg, Exception, "exception dispatch", "return 1");
  const auto Handler = cdg::buildFunctionCdgGraph(Cfg);
  expectStructuralParent(Handler, "p", "Entry");
  expectStructuralParent(Handler, "unknown()", "p",
                         cfg::CfgEdgeKind::TrueBranch);
  expectStructuralParent(Handler, "exception dispatch", "Entry");
  expectStructuralParent(Handler, "return 1", "exception dispatch", Exception,
                         "catch ...");
  expectStructuralParent(Handler, "return 0", "Entry");

  const auto Mixed = cdg::buildFunctionCdgGraph(controlGraph("parseOrDefault"));
  expectStructuralParent(Mixed, "return 0", "exception dispatch", Exception,
                         "catch int");

  const auto Direct =
      cdg::buildFunctionCdgGraph(controlGraph("firstMatchingHandler"));
  expectStructuralParent(Direct, "return Error", "Entry");
}

int main() {
  return mycpptools::test::runTests({
      {"maps macro expansion ranges to the main file",
       mapsMacroExpansionRangesToTheMainFile},
      {"collects every main file in one tool run",
       collectsEveryMainFileInOneToolRun},
      {"distinguishes nothrow range calls from their arguments",
       distinguishesNothrowRangeCallsFromTheirArguments},
      {"preserves throwing arms and sequenced operands",
       preservesThrowingArmsAndSequencedOperands},
      {"returns each conditional reference directly",
       returnsEachConditionalReferenceDirectly},
      {"retains exceptional arms and omits void result writes",
       retainsExceptionalArmsAndOmitsVoidResultWrites},
      {"splits nested returns and keeps each predicate evaluation",
       splitsNestedReturnsAndKeepsEachPredicateEvaluation},
      {"nested conditional initializers share one result",
       nestedConditionalInitializersShareOneResult},
      {"models the implicit receiver in member access",
       modelsTheImplicitReceiverInMemberAccess},
      {"routes exceptions from default arguments",
       routesExceptionsFromDefaultArguments},
      {"preserves range types and binding identities",
       preservesRangeTypesAndBindingIdentities},
      {"models dependent range outcomes", modelsDependentRangeOutcomes},
      {"uses the resumed coroutine value as the condition",
       usesTheResumedCoroutineValueAsTheCondition},
      {"omits file paths from anonymous type spellings",
       omitsFilePathsFromAnonymousTypeSpellings},
      {"separates known throws from unknown call exceptions",
       separatesKnownThrowsFromUnknownCallExceptions},
      {"resolves ordered handlers and preserves real catch initialization",
       resolvesOrderedHandlersAndPreservesRealCatchInitialization},
      {"builds the lecture hierarchy", buildsTheLectureHierarchy},
      {"distinguishes repeating loops from break and first iteration",
       distinguishesRepeatingLoopsFromBreakAndFirstIteration},
      {"preserves expression choices and flattens resolved tests",
       preservesExpressionChoicesAndFlattensResolvedTests},
      {"assigns case groups independently of fallthrough and jumps",
       assignsCaseGroupsIndependentlyOfFallthroughAndJumps},
      {"assigns catch bodies to their dispatch branches",
       assignsCatchBodiesToTheirDispatchBranches},
      {"omits impossible branches of known conditions",
       omitsImpossibleBranchesOfKnownConditions},
  });
}
