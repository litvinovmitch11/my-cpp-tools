#pragma once

#include "mycpptools/cfg/cfg_graph.hpp"

namespace mycpptools::cfg {

class CfgStructureBuilder {
public:
  class Scope {
  public:
    Scope(std::optional<CfgBranchId> &Current,
          std::optional<CfgBranchId> Owner) noexcept;
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
    ~Scope();

  private:
    std::optional<CfgBranchId> &Current;
    std::optional<CfgBranchId> Previous;
  };

  [[nodiscard]] Scope enter(std::optional<CfgBranchId> Owner) noexcept;
  [[nodiscard]] std::optional<CfgBranchId> owner() const noexcept;
  void recordNode();
  [[nodiscard]] CfgBranchId addBranch(CfgNodeId Decision, CfgEdgeKind Outcome,
                                      std::optional<std::string> Label = {});
  void recordEdge(CfgBranchId Branch, const CfgGraph::Edge &Edge);
  [[nodiscard]] CfgBranchId addHandlerBranch();
  void bindHandlerBranch(CfgBranchId Branch, const CfgGraph::Edge &Edge);

  void recordLoop(CfgNodeId Decision, CfgNodeId TestEntry, CfgNodeId BodyEntry,
                  std::size_t BodyBegin, std::size_t BodyEnd);
  [[nodiscard]] CfgControlStructure finish(const CfgGraph &Draft) &&;

private:
  struct DraftBranch {
    // A catch body can be lowered before its dispatch edge exists.
    std::optional<CfgControlBranch> Branch;
    std::optional<CfgBranchId> Fallback;
  };

  void resolveBranches();

  struct Loop {
    CfgNodeId Decision;
    CfgNodeId TestEntry;
    CfgNodeId BodyEntry;
    // Iteration nodes are emitted as one interval in the draft, including
    // nested statements and the increment. Exiting this interval ends it.
    std::size_t BodyBegin;
    std::size_t BodyEnd;
  };

  std::optional<CfgBranchId> Current;
  CfgControlStructure Control;
  std::vector<DraftBranch> Branches;
  std::vector<Loop> Loops;
};

} // namespace mycpptools::cfg
