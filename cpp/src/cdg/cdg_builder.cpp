#include "mycpptools/cdg/cdg_builder.hpp"

#include <utility>
#include <vector>

namespace mycpptools::cdg {

FunctionCdgGraph
buildFunctionCdgGraph(const cfg::FunctionCfgGraph &CfgFunction) {
  const cfg::CfgGraph &Cfg = CfgFunction.graph();
  const std::vector<bool> Reachable = cfg::computeReachableNodes(CfgFunction);
  CdgGraph Cdg;
  std::vector<CdgNodeId> NodesByCfg;
  NodesByCfg.reserve(Cfg.nodeCount());
  for (const cfg::CfgGraph::Node &Node : Cfg.nodes()) {
    NodesByCfg.push_back(Cdg.addNode(CdgNode{
        toCdgNodeKind(Node.Payload.Kind),
        CdgNodeMetadata{Node.Id, Node.Payload.Metadata.Source,
                        Reachable[Node.Id.value()]},
        CdgNodeDisplay{Node.Payload.Display.Label},
    }));
  }
  Cdg.setRoot(NodesByCfg[CfgFunction.entry().value()]);

  for (const auto &Node : Cfg.nodes()) {
    if (Node.Id == CfgFunction.entry() || Node.Id == CfgFunction.exit())
      continue;
    const auto *Branch = CfgFunction.controllingBranch(Node.Id);
    const auto Parent = Branch ? Branch->Decision : CfgFunction.entry();
    CdgEdge Edge = Branch
                       ? CdgEdge{CdgEdgeKind::Structural, Branch->ExecutionEdge,
                                 Branch->Outcome, Branch->Label}
                       : CdgEdge{CdgEdgeKind::Structural};
    (void)Cdg.addEdge(NodesByCfg[Parent.value()], NodesByCfg[Node.Id.value()],
                      std::move(Edge));
  }
  for (const auto Condition :
       CfgFunction.controlStructure().RepeatedConditions) {
    const auto Node = NodesByCfg[Condition.value()];
    (void)Cdg.addEdge(Node, Node, CdgEdge{CdgEdgeKind::LoopRepetition});
  }

  return FunctionCdgGraph(CfgFunction, std::move(Cdg), std::move(NodesByCfg));
}

FunctionCdgGraphs
buildFunctionCdgGraphs(const cfg::FunctionCfgGraphs &CfgGraphs) {
  FunctionCdgGraphs Result;
  Result.reserve(CfgGraphs.size());
  for (const cfg::FunctionCfgGraph &CfgGraph : CfgGraphs)
    Result.push_back(buildFunctionCdgGraph(CfgGraph));
  return Result;
}

} // namespace mycpptools::cdg
