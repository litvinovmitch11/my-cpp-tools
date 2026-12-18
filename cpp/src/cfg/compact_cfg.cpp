#include "compact_cfg.hpp"

#include <stdexcept>
#include <utility>

namespace mycpptools::cfg {

FunctionCfgGraph compactCfg(source::FunctionInfo Function,
                            const CfgGraph &Draft, CfgNodeId Exit,
                            const std::vector<bool> &Transparent,
                            const std::vector<std::vector<std::string>> &Labels,
                            std::vector<CfgExpression> Parameters,
                            CfgControlStructure Control) {
  const auto Count = Draft.nodeCount();
  std::vector<CfgNodeId> Representative(Count, CfgNodeId(0));
  enum class Visit { Unseen, Active, Done };
  std::vector<Visit> Visits(Count, Visit::Unseen);
  std::vector<CfgNodeId> NextAnnotation(Count, CfgNodeId(0));
  const auto Successor = [&](CfgNodeId Node) -> const CfgGraph::Edge & {
    const auto &Edges = Draft.outgoingEdges(Node);
    if (Edges.size() != 1)
      throw std::invalid_argument(
          "transparent CFG node must have one successor");
    return Draft.edge(Edges.front());
  };
  for (const auto &Node : Draft.nodes()) {
    auto Cursor = Node.Id;
    std::vector<CfgNodeId> Path;
    while (Transparent[Cursor.value()] &&
           Visits[Cursor.value()] == Visit::Unseen) {
      Visits[Cursor.value()] = Visit::Active;
      Path.push_back(Cursor);
      Cursor = Successor(Cursor).Target;
    }
    // Keep one program point per cycle consisting entirely of jumps.
    const bool WasResolved = Visits[Cursor.value()] == Visit::Done;
    const auto Target = WasResolved ? Representative[Cursor.value()] : Cursor;
    if (!WasResolved) {
      Representative[Cursor.value()] = Target;
      NextAnnotation[Cursor.value()] = Target;
      Visits[Cursor.value()] = Visit::Done;
    }
    for (auto Position = Path.rbegin(); Position != Path.rend(); ++Position) {
      const auto Member = *Position;
      if (Member == Target)
        continue;
      const auto &Continuation = Successor(Member);
      const auto &Payload = Continuation.Payload;
      NextAnnotation[Member.value()] =
          Payload.Jumps.empty() && Payload.Writes.empty()
              ? NextAnnotation[Continuation.Target.value()]
              : Member;
      Representative[Member.value()] = Target;
      Visits[Member.value()] = Visit::Done;
    }
  }

  std::vector<std::vector<std::string>> TargetLabels(Count);
  for (const auto &Node : Draft.nodes()) {
    auto &Names = TargetLabels[Representative[Node.Id.value()].value()];
    const auto &Aliases = Labels[Node.Id.value()];
    Names.insert(Names.end(), Aliases.begin(), Aliases.end());
  }

  CfgGraph Graph;
  std::vector<std::optional<CfgBranchId>> Owners;
  Owners.reserve(Count);
  std::vector<CfgNodeId> NewIds(Count, CfgNodeId(0));
  for (const auto &Node : Draft.nodes()) {
    const auto Index = Node.Id.value();
    if (Representative[Index] != Node.Id)
      continue;
    auto Payload = Transparent[Index]
                       ? CfgNode{CfgNodeKind::Anchor, {}, {"Jump cycle"}}
                       : Node.Payload;
    Payload.Labels = std::move(TargetLabels[Index]);
    NewIds[Index] = Graph.addNode(std::move(Payload));
    Owners.push_back(Control.Owners[Index]);
  }
  Graph.setRoot(NewIds[Draft.root()->value()]);
  std::vector<std::optional<CfgEdgeId>> NewEdges(Draft.edgeCount());
  for (const auto &Edge : Draft.edges()) {
    if (Representative[Edge.Source.value()] != Edge.Source)
      continue;
    auto Payload = Edge.Payload;
    auto Target = NextAnnotation[Edge.Target.value()];
    const auto FinalTarget = Representative[Edge.Target.value()];
    while (Target != FinalTarget) {
      const auto &Continuation = Successor(Target);
      Payload.Jumps.insert(Payload.Jumps.end(),
                           Continuation.Payload.Jumps.begin(),
                           Continuation.Payload.Jumps.end());
      Payload.Writes.insert(Payload.Writes.end(),
                            Continuation.Payload.Writes.begin(),
                            Continuation.Payload.Writes.end());
      Target = NextAnnotation[Continuation.Target.value()];
    }
    NewEdges[Edge.Id.value()] =
        Graph.addEdge(NewIds[Edge.Source.value()], NewIds[Target.value()],
                      std::move(Payload));
  }
  Control.Owners = std::move(Owners);
  for (auto &Branch : Control.Branches) {
    Branch.Decision = NewIds[Branch.Decision.value()];
    if (Branch.ExecutionEdge)
      Branch.ExecutionEdge = NewEdges[Branch.ExecutionEdge->value()];
  }
  for (auto &Condition : Control.RepeatedConditions)
    Condition = NewIds[Condition.value()];

  return FunctionCfgGraph(std::move(Function), std::move(Graph),
                          NewIds[Exit.value()], std::move(Parameters),
                          std::move(Control));
}

} // namespace mycpptools::cfg
