#pragma once

#include "mycpptools/cfg/cfg_graph.hpp"
#include "mycpptools/graph/directed_graph.hpp"
#include "mycpptools/source/function_info.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mycpptools::cdg {

enum class CdgNodeKind {
  Entry,
  Exit,
  Operation,
  Predicate,
  Transfer,
  Anchor,
  NoReturn,
};

enum class CdgEdgeKind {
  Structural,
  LoopRepetition,
};

[[nodiscard]] std::string_view toString(CdgNodeKind Kind) noexcept;
[[nodiscard]] std::string_view toString(CdgEdgeKind Kind) noexcept;
[[nodiscard]] CdgNodeKind toCdgNodeKind(cfg::CfgNodeKind Kind) noexcept;

struct CdgNodeMetadata {
  cfg::CfgNodeId CfgOrigin;
  std::optional<source::SourceRange> Source;
  bool ReachableFromEntry = false;
};

struct CdgNodeDisplay {
  std::string Label;
};

struct CdgNode {
  CdgNodeKind Kind;
  CdgNodeMetadata Metadata;
  CdgNodeDisplay Display;
};

struct CdgEdge {
  CdgEdgeKind Kind;
  std::optional<cfg::CfgEdgeId> CfgOrigin = {};
  std::optional<cfg::CfgEdgeKind> Outcome = {};
  std::optional<std::string> Label = {};
};

using CdgGraph = graph::DirectedGraph<CdgNode, CdgEdge>;
using CdgNodeId = CdgGraph::NodeId;
using CdgEdgeId = CdgGraph::EdgeId;

class FunctionCdgGraph {
public:
  // Throws std::invalid_argument unless Graph contains exactly one node for
  // every CFG node, with structural parents and repetition matching the CFG
  // control structure. The exit is retained for node mapping.
  FunctionCdgGraph(const cfg::FunctionCfgGraph &CfgFunction, CdgGraph Graph,
                   std::vector<CdgNodeId> NodesByCfg);

  [[nodiscard]] const source::FunctionInfo &function() const noexcept;
  [[nodiscard]] const CdgGraph &graph() const noexcept;
  [[nodiscard]] CdgNodeId entry() const noexcept;
  [[nodiscard]] CdgNodeId nodeForCfg(cfg::CfgNodeId Node) const;

private:
  source::FunctionInfo Function;
  CdgGraph Graph;
  std::vector<CdgNodeId> NodesByCfg;
};

using FunctionCdgGraphs = std::vector<FunctionCdgGraph>;

} // namespace mycpptools::cdg
