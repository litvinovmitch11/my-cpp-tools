#include "mycpptools/cdg/cdg_graph.hpp"

#include "support/cfg_test_graph.hpp"
#include "support/test_support.hpp"

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace cdg = mycpptools::cdg;
namespace cfg = mycpptools::cfg;
namespace test = mycpptools::test;

static cdg::CdgNode makeNode(cdg::CdgNodeKind Kind, cfg::CfgNodeId Origin,
                             std::string Label) {
  return cdg::CdgNode{Kind, cdg::CdgNodeMetadata{Origin, std::nullopt, true},
                      cdg::CdgNodeDisplay{std::move(Label)}};
}

static cdg::FunctionCdgGraph makeValidGraph() {
  test::CfgTestGraph CfgBuilder;
  (void)CfgBuilder.connect(CfgBuilder.Entry, CfgBuilder.Exit,
                           cfg::CfgEdgeKind::Flow);
  const cfg::FunctionCfgGraph Cfg = CfgBuilder.finish();
  cdg::CdgGraph Graph;
  const cdg::CdgNodeId Entry = Graph.addNode(
      makeNode(cdg::CdgNodeKind::Entry, cfg::CfgNodeId(0), "Entry"));
  const cdg::CdgNodeId Exit = Graph.addNode(
      makeNode(cdg::CdgNodeKind::Exit, cfg::CfgNodeId(1), "Exit"));
  Graph.setRoot(Entry);
  return cdg::FunctionCdgGraph(Cfg, std::move(Graph), {Entry, Exit});
}

static void exposesMappingAndKinds() {
  const cdg::FunctionCdgGraph FunctionGraph = makeValidGraph();

  MYCPPTOOLS_EXPECT_EQ(FunctionGraph.entry(), cdg::CdgNodeId(0));
  MYCPPTOOLS_EXPECT_EQ(FunctionGraph.nodeForCfg(cfg::CfgNodeId(1)),
                       cdg::CdgNodeId(1));
  MYCPPTOOLS_EXPECT_EQ(cdg::toString(cdg::CdgNodeKind::Predicate), "predicate");
  MYCPPTOOLS_EXPECT_EQ(cdg::toString(cdg::CdgEdgeKind::LoopRepetition),
                       "loop-repetition");
  MYCPPTOOLS_EXPECT_EQ(cdg::toCdgNodeKind(cfg::CfgNodeKind::Condition),
                       cdg::CdgNodeKind::Predicate);
  MYCPPTOOLS_EXPECT_THROWS(FunctionGraph.nodeForCfg(cfg::CfgNodeId(2)),
                           std::out_of_range);
}

static void rejectsMissingAndDuplicateOrigins() {
  test::CfgTestGraph CfgBuilder;
  (void)CfgBuilder.connect(CfgBuilder.Entry, CfgBuilder.Exit,
                           cfg::CfgEdgeKind::Flow);
  const cfg::FunctionCfgGraph Cfg = CfgBuilder.finish();
  {
    cdg::CdgGraph Graph;
    MYCPPTOOLS_EXPECT_THROWS(cdg::FunctionCdgGraph(Cfg, std::move(Graph), {}),
                             std::invalid_argument);
  }
  {
    cdg::CdgGraph Graph;
    const cdg::CdgNodeId Entry = Graph.addNode(
        makeNode(cdg::CdgNodeKind::Entry, cfg::CfgNodeId(0), "Entry"));
    const cdg::CdgNodeId Exit = Graph.addNode(
        makeNode(cdg::CdgNodeKind::Exit, cfg::CfgNodeId(0), "Exit"));
    Graph.setRoot(Entry);
    MYCPPTOOLS_EXPECT_THROWS(
        cdg::FunctionCdgGraph(Cfg, std::move(Graph), {Entry, Exit}),
        std::invalid_argument);
  }
}

static void rejectsInconsistentMapping() {
  test::CfgTestGraph CfgBuilder;
  (void)CfgBuilder.connect(CfgBuilder.Entry, CfgBuilder.Exit,
                           cfg::CfgEdgeKind::Flow);
  const cfg::FunctionCfgGraph Cfg = CfgBuilder.finish();
  cdg::CdgGraph Graph;
  const cdg::CdgNodeId Entry = Graph.addNode(
      makeNode(cdg::CdgNodeKind::Entry, cfg::CfgNodeId(0), "Entry"));
  const cdg::CdgNodeId Exit = Graph.addNode(
      makeNode(cdg::CdgNodeKind::Exit, cfg::CfgNodeId(1), "Exit"));
  Graph.setRoot(Entry);

  MYCPPTOOLS_EXPECT_THROWS(
      cdg::FunctionCdgGraph(Cfg, std::move(Graph), {Exit, Entry}),
      std::invalid_argument);
}

static void rejectsInvalidStructuralParentsAndRepetition() {
  test::CfgTestGraph CfgBuilder;
  const auto Work = CfgBuilder.addNode(cfg::CfgNodeKind::Operation, "work");
  (void)CfgBuilder.connect(CfgBuilder.Entry, Work, cfg::CfgEdgeKind::Flow);
  (void)CfgBuilder.connect(Work, CfgBuilder.Exit, cfg::CfgEdgeKind::Flow);
  const auto Cfg = CfgBuilder.finish();
  cdg::CdgGraph Graph;
  const auto Entry =
      Graph.addNode(makeNode(cdg::CdgNodeKind::Entry, Cfg.entry(), "Entry"));
  const auto Exit =
      Graph.addNode(makeNode(cdg::CdgNodeKind::Exit, Cfg.exit(), "Exit"));
  const auto Child =
      Graph.addNode(makeNode(cdg::CdgNodeKind::Operation, Work, "work"));
  Graph.setRoot(Entry);

  const std::vector Nodes{Entry, Exit, Child};
  MYCPPTOOLS_EXPECT_THROWS(cdg::FunctionCdgGraph(Cfg, Graph, Nodes),
                           std::invalid_argument);
  (void)Graph.addEdge(Entry, Child, {cdg::CdgEdgeKind::Structural});
  const auto Valid = Graph;
  (void)Graph.addEdge(Entry, Child, {cdg::CdgEdgeKind::Structural});
  MYCPPTOOLS_EXPECT_THROWS(cdg::FunctionCdgGraph(Cfg, Graph, Nodes),
                           std::invalid_argument);
  Graph = Valid;
  (void)Graph.addEdge(Child, Child, {cdg::CdgEdgeKind::LoopRepetition});
  MYCPPTOOLS_EXPECT_THROWS(cdg::FunctionCdgGraph(Cfg, Graph, Nodes),
                           std::invalid_argument);
}

int main() {
  return mycpptools::test::runTests({
      {"exposes mapping and kinds", exposesMappingAndKinds},
      {"rejects missing and duplicate origins",
       rejectsMissingAndDuplicateOrigins},
      {"rejects inconsistent mapping", rejectsInconsistentMapping},
      {"rejects invalid structural parents and repetition",
       rejectsInvalidStructuralParentsAndRepetition},
  });
}
