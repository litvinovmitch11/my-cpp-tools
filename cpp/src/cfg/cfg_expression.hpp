#pragma once

#include "mycpptools/cfg/cfg_graph.hpp"

namespace mycpptools::cfg {

[[nodiscard]] bool isAssignmentOperator(std::string_view Operator);
[[nodiscard]] CfgExpression valueReference(CfgValueId Id, std::string Type);
[[nodiscard]] CfgExpression
symbolReference(const ast::AstNodeMetadata &Metadata);
[[nodiscard]] CfgExpression
conversionExpression(const ast::AstNodeMetadata &Metadata);
[[nodiscard]] CfgExpression
describeExpression(const ast::AstGraph &Ast, ast::AstNodeId Node,
                   const std::vector<std::optional<CfgValueId>> &Values);
[[nodiscard]] bool usesValueReference(const CfgExpression &Expression);

} // namespace mycpptools::cfg
