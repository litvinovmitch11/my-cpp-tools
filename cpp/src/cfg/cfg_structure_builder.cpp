#include "cfg_structure_builder.hpp"

#include <utility>

namespace mycpptools::cfg {

CfgStructureBuilder::Scope::Scope(std::optional<CfgBranchId> &Current,
                                  std::optional<CfgBranchId> Owner) noexcept
    : Current(Current), Previous(std::exchange(Current, Owner)) {}

CfgStructureBuilder::Scope::~Scope() { Current = Previous; }

CfgStructureBuilder::Scope
CfgStructureBuilder::enter(std::optional<CfgBranchId> Owner) noexcept {
  return Scope(Current, Owner);
}

std::optional<CfgBranchId> CfgStructureBuilder::owner() const noexcept {
  return Current;
}

void CfgStructureBuilder::recordNode() { Control.Owners.push_back(Current); }

CfgBranchId CfgStructureBuilder::addBranch(CfgNodeId Decision,
                                           CfgEdgeKind Outcome,
                                           std::optional<std::string> Label) {
  const CfgBranchId Id{Branches.size()};
  Branches.push_back(
      {CfgControlBranch{Decision, Outcome, std::move(Label)}, {}});
  return Id;
}

void CfgStructureBuilder::recordEdge(CfgBranchId Branch,
                                     const CfgGraph::Edge &Edge) {
  auto &Owner = Branches[Branch.Index].Branch.value();
  if (Edge.Source == Owner.Decision) {
    Owner.Outcome = Edge.Payload.Kind;
    Owner.ExecutionEdge = Edge.Id;
  }
}

CfgBranchId CfgStructureBuilder::addHandlerBranch() {
  const CfgBranchId Id{Branches.size()};
  Branches.push_back({{}, Current});
  return Id;
}

void CfgStructureBuilder::bindHandlerBranch(CfgBranchId Branch,
                                            const CfgGraph::Edge &Edge) {
  Branches[Branch.Index].Branch = CfgControlBranch{
      Edge.Source, Edge.Payload.Kind, Edge.Payload.Label, Edge.Id};
}

void CfgStructureBuilder::resolveBranches() {
  std::vector<std::optional<CfgBranchId>> BranchIds;
  BranchIds.reserve(Branches.size());
  Control.Branches.reserve(Branches.size());
  for (auto &Draft : Branches) {
    if (Draft.Branch) {
      BranchIds.push_back(CfgBranchId{Control.Branches.size()});
      Control.Branches.push_back(std::move(*Draft.Branch));
    } else {
      // The enclosing scope already has a resolved ID.
      BranchIds.push_back(Draft.Fallback ? BranchIds[Draft.Fallback->Index]
                                         : std::nullopt);
    }
  }
  for (auto &Owner : Control.Owners)
    if (Owner)
      Owner = BranchIds[Owner->Index];
}

void CfgStructureBuilder::recordLoop(CfgNodeId Decision, CfgNodeId TestEntry,
                                     CfgNodeId BodyEntry, std::size_t BodyBegin,
                                     std::size_t BodyEnd) {
  Loops.push_back({Decision, TestEntry, BodyEntry, BodyBegin, BodyEnd});
}

CfgControlStructure CfgStructureBuilder::finish(const CfgGraph &Draft) && {
  resolveBranches();
  std::vector<std::size_t> Visited(Draft.nodeCount(), 0);
  std::vector<CfgNodeId> Pending;
  for (std::size_t Index = 0; Index < Loops.size(); ++Index) {
    const auto &Region = Loops[Index];
    const auto Visit = Index + 1;
    Pending.assign(1, Region.BodyEntry);
    while (!Pending.empty()) {
      const auto Node = Pending.back();
      Pending.pop_back();
      if (Node == Region.TestEntry) {
        Control.RepeatedConditions.push_back(Region.Decision);
        break;
      }
      const auto Id = Node.value();
      if (Id < Region.BodyBegin || Id >= Region.BodyEnd || Visited[Id] == Visit)
        continue;
      Visited[Id] = Visit;
      for (const auto Edge : Draft.outgoingEdges(Node))
        Pending.push_back(Draft.edge(Edge).Target);
    }
  }
  return std::move(Control);
}

} // namespace mycpptools::cfg
