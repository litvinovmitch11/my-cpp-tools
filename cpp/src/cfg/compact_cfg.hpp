#pragma once

#include "mycpptools/cfg/cfg_graph.hpp"

namespace mycpptools::cfg {

[[nodiscard]] FunctionCfgGraph
compactCfg(source::FunctionInfo Function, const CfgGraph &Draft, CfgNodeId Exit,
           const std::vector<bool> &Transparent,
           const std::vector<std::vector<std::string>> &Labels,
           std::vector<CfgExpression> Parameters, CfgControlStructure Control);

} // namespace mycpptools::cfg
