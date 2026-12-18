#include "mycpptools/cdg/cdg_builder.hpp"

#include "support/cfg_test_graph.hpp"
#include "support/test_support.hpp"

#include <optional>

namespace cdg = mycpptools::cdg;
namespace cfg = mycpptools::cfg;
namespace test = mycpptools::test;

static const cdg::CdgGraph::Edge &parentEdge(const cdg::FunctionCdgGraph &Cdg,
                                             cfg::CfgNodeId Child) {
  const auto &Graph = Cdg.graph();
  const cdg::CdgGraph::Edge *Parent = nullptr;
  for (const auto Id : Graph.incomingEdges(Cdg.nodeForCfg(Child))) {
    const auto &Edge = Graph.edge(Id);
    if (Edge.Payload.Kind == cdg::CdgEdgeKind::Structural) {
      MYCPPTOOLS_EXPECT_TRUE(!Parent);
      Parent = &Edge;
    }
  }
  MYCPPTOOLS_EXPECT_TRUE(Parent);
  return *Parent;
}

static void followsExplicitOwnershipEvenWithEqualExecutionPaths() {
  for (const bool HasElse : {false, true}) {
    test::CfgTestGraph Builder;
    const auto Decision = Builder.addNode(cfg::CfgNodeKind::Condition, "p");
    const auto Then = Builder.addNode(cfg::CfgNodeKind::Transfer, "return 1",
                                      cfg::CfgTransferKind::Return);
    const auto After = Builder.addNode(cfg::CfgNodeKind::Transfer, "return 0",
                                       cfg::CfgTransferKind::Return);
    (void)Builder.connect(Builder.Entry, Decision, cfg::CfgEdgeKind::Flow);
    const auto Yes =
        Builder.connect(Decision, Then, cfg::CfgEdgeKind::TrueBranch);
    const auto No =
        Builder.connect(Decision, After, cfg::CfgEdgeKind::FalseBranch);
    (void)Builder.connect(Then, Builder.Exit, cfg::CfgEdgeKind::Flow);
    (void)Builder.connect(After, Builder.Exit, cfg::CfgEdgeKind::Flow);
    Builder.own(Then, {Decision, cfg::CfgEdgeKind::TrueBranch, {}, Yes});
    if (HasElse)
      Builder.own(After, {Decision, cfg::CfgEdgeKind::FalseBranch, {}, No});

    const auto Cfg = Builder.finish();
    const auto Cdg = cdg::buildFunctionCdgGraph(Cfg);
    const auto &ThenEdge = parentEdge(Cdg, Then);
    MYCPPTOOLS_EXPECT_EQ(ThenEdge.Source, Cdg.nodeForCfg(Decision));
    MYCPPTOOLS_EXPECT_EQ(ThenEdge.Payload.CfgOrigin, std::optional{Yes});
    const auto &AfterEdge = parentEdge(Cdg, After);
    MYCPPTOOLS_EXPECT_EQ(AfterEdge.Source,
                         HasElse ? Cdg.nodeForCfg(Decision) : Cdg.entry());
    MYCPPTOOLS_EXPECT_EQ(AfterEdge.Payload.CfgOrigin,
                         HasElse ? std::optional{No} : std::nullopt);
    MYCPPTOOLS_EXPECT_EQ(Cdg.graph().edgeCount(), 3U);
  }
}

static void representsRepetitionSeparatelyFromParent() {
  test::CfgTestGraph Builder;
  const auto Outer = Builder.addNode(cfg::CfgNodeKind::Condition, "outer");
  const auto Check = Builder.addNode(cfg::CfgNodeKind::Condition, "loop");
  const auto Body = Builder.addNode(cfg::CfgNodeKind::Operation, "step");
  (void)Builder.connect(Builder.Entry, Outer, cfg::CfgEdgeKind::Flow);
  const auto Enter =
      Builder.connect(Outer, Check, cfg::CfgEdgeKind::TrueBranch);
  (void)Builder.connect(Outer, Builder.Exit, cfg::CfgEdgeKind::FalseBranch);
  const auto Repeat =
      Builder.connect(Check, Body, cfg::CfgEdgeKind::TrueBranch);
  (void)Builder.connect(Check, Builder.Exit, cfg::CfgEdgeKind::FalseBranch);
  (void)Builder.connect(Body, Check, cfg::CfgEdgeKind::Flow);
  Builder.own(Check, {Outer, cfg::CfgEdgeKind::TrueBranch, {}, Enter});
  Builder.own(Body, {Check, cfg::CfgEdgeKind::TrueBranch, {}, Repeat});
  Builder.Control.RepeatedConditions.push_back(Check);

  const auto Cdg = cdg::buildFunctionCdgGraph(Builder.finish());
  const auto CheckNode = Cdg.nodeForCfg(Check);
  MYCPPTOOLS_EXPECT_EQ(parentEdge(Cdg, Check).Source, Cdg.nodeForCfg(Outer));
  MYCPPTOOLS_EXPECT_EQ(parentEdge(Cdg, Body).Source, CheckNode);
  const auto &Loop = Cdg.graph().edges().back();
  MYCPPTOOLS_EXPECT_EQ(Loop.Source, CheckNode);
  MYCPPTOOLS_EXPECT_EQ(Loop.Target, CheckNode);
  MYCPPTOOLS_EXPECT_EQ(Loop.Payload.Kind, cdg::CdgEdgeKind::LoopRepetition);
  MYCPPTOOLS_EXPECT_TRUE(!Loop.Payload.CfgOrigin);
  MYCPPTOOLS_EXPECT_TRUE(!Loop.Payload.Outcome);
}

static void retainsUnreachableNodesAndUsesRootWhenOwnershipIsAbsent() {
  test::CfgTestGraph Builder;
  const auto Live = Builder.addNode(cfg::CfgNodeKind::Operation, "live");
  const auto Dead = Builder.addNode(cfg::CfgNodeKind::Operation, "dead");
  (void)Builder.connect(Builder.Entry, Live, cfg::CfgEdgeKind::Flow);
  (void)Builder.connect(Live, Builder.Exit, cfg::CfgEdgeKind::Flow);
  (void)Builder.connect(Dead, Builder.Exit, cfg::CfgEdgeKind::Flow);
  const auto Cfg = Builder.finish();
  const auto Cdg = cdg::buildFunctionCdgGraph(Cfg);

  MYCPPTOOLS_EXPECT_EQ(Cdg.graph().nodeCount(), Cfg.graph().nodeCount());
  MYCPPTOOLS_EXPECT_EQ(parentEdge(Cdg, Live).Source, Cdg.entry());
  MYCPPTOOLS_EXPECT_EQ(parentEdge(Cdg, Dead).Source, Cdg.entry());
  MYCPPTOOLS_EXPECT_TRUE(!Cdg.graph()
                              .node(Cdg.nodeForCfg(Dead))
                              .Payload.Metadata.ReachableFromEntry);
  MYCPPTOOLS_EXPECT_TRUE(
      Cdg.graph().incomingEdges(Cdg.nodeForCfg(Cfg.exit())).empty());
}

int main() {
  return test::runTests({
      {"follows explicit ownership even with equal execution paths",
       followsExplicitOwnershipEvenWithEqualExecutionPaths},
      {"represents repetition separately from parent",
       representsRepetitionSeparatelyFromParent},
      {"retains unreachable nodes and uses root when ownership is absent",
       retainsUnreachableNodesAndUsesRootWhenOwnershipIsAbsent},
  });
}
