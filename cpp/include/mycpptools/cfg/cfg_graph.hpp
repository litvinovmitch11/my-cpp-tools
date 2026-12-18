#pragma once

#include "mycpptools/ast/ast_graph.hpp"
#include "mycpptools/graph/directed_graph.hpp"
#include "mycpptools/source/function_info.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mycpptools::cfg {

enum class CfgNodeKind {
  Entry,
  Exit,
  Operation,
  Condition,
  Transfer,
  Anchor,
  NoReturn,
};

enum class CfgTransferKind {
  Return,
  Break,
  Continue,
  Goto,
  IndirectGoto,
  Throw,
  CoReturn,
};

enum class CfgEdgeKind {
  Flow,
  TrueBranch,
  FalseBranch,
  CaseBranch,
  DefaultBranch,
  ExceptionBranch,
  IndirectBranch,
  AsmBranch,
  Fallthrough,
  Suspend,
  Resume,
  NoReturn,
};

struct CfgValueId {
  std::size_t Index;
  friend bool operator==(CfgValueId Left, CfgValueId Right) noexcept {
    return Left.Index == Right.Index;
  }
};

enum class CfgExpressionKind {
  Literal,
  Symbol,
  Value,
  Unary,
  Binary,
  Assignment,
  Conversion,
  Call,
  Construct,
  Member,
  Subscript,
  InitializerList,
  ValueInitialize,
  LabelAddress,
  DependentRangeEndpoint,
  CaughtException,
  This,
  Opaque,
};

struct CfgExpression {
  CfgExpressionKind Kind;
  std::string Type = {};
  // Operator, literal, name, or spelling for an atomic expression.
  std::string Text = {};
  std::vector<CfgExpression> Operands = {};
  std::optional<CfgValueId> Value = {};
  std::optional<std::size_t> Symbol = {};
  bool Postfix = false;
  ast::ValueCategory Category = ast::ValueCategory::PrValue;
  std::string ArrayExtent = {};
  bool FillsRemainingElements = false;
  std::string CastSyntax = {};
  std::string CastTargetType = {};
};

[[nodiscard]] std::string displayExpression(const CfgExpression &Expression);

enum class CfgActionKind { Evaluate, Declare, Test, Transfer };

struct CfgAction {
  CfgActionKind Kind;
  std::optional<CfgExpression> Expression = {};
  std::optional<CfgExpression> Binding = {};
  std::optional<CfgValueId> Result = {};
  std::optional<ast::InitializationKind> Initialization = {};
  std::string Declarator = {};
  // The sub-bindings produced by a structured binding declaration, in order.
  std::vector<CfgExpression> Bindings = {};
};

struct CfgValueWrite {
  CfgValueId Destination;
  CfgExpression Expression;
};

struct CfgJump {
  CfgTransferKind Kind;
  std::optional<source::SourceRange> Source;
  std::string TargetLabel = {};
};

[[nodiscard]] std::string_view toString(CfgNodeKind Kind) noexcept;
[[nodiscard]] std::string_view toString(CfgTransferKind Kind) noexcept;
[[nodiscard]] std::string_view toString(CfgEdgeKind Kind) noexcept;

struct CfgNodeMetadata {
  std::optional<ast::AstNodeId> AstOrigin;
  std::optional<CfgTransferKind> Transfer;
  std::optional<source::SourceRange> Source;
};

struct CfgNodeDisplay {
  std::string Label;
  std::string Detail = {};
};

struct CfgNode {
  CfgNodeKind Kind;
  CfgNodeMetadata Metadata;
  CfgNodeDisplay Display;
  std::optional<CfgAction> Action = {};
  std::vector<std::string> Labels = {};
};

struct CfgEdge {
  CfgEdgeKind Kind;
  std::optional<ast::AstNodeId> AstOrigin;
  std::optional<std::string> Label;
  std::vector<CfgJump> Jumps = {};
  std::vector<CfgValueWrite> Writes = {};
};

using CfgGraph = graph::DirectedGraph<CfgNode, CfgEdge>;
using CfgNodeId = CfgGraph::NodeId;
using CfgEdgeId = CfgGraph::EdgeId;

struct CfgBranchId {
  std::size_t Index;
};

struct CfgControlBranch {
  CfgNodeId Decision;
  CfgEdgeKind Outcome;
  std::optional<std::string> Label = {};
  std::optional<CfgEdgeId> ExecutionEdge = {};
};

struct CfgControlStructure {
  std::vector<CfgControlBranch> Branches;
  // Empty when a CFG is supplied without source-level ownership metadata.
  std::vector<std::optional<CfgBranchId>> Owners;
  std::vector<CfgNodeId> RepeatedConditions;
};

class FunctionCfgGraph {
public:
  // Throws std::invalid_argument unless Graph satisfies the CFG invariants.
  FunctionCfgGraph(source::FunctionInfo Function, CfgGraph Graph,
                   CfgNodeId Exit, std::vector<CfgExpression> Parameters = {},
                   CfgControlStructure Control = {});

  [[nodiscard]] const source::FunctionInfo &function() const noexcept;
  [[nodiscard]] const CfgGraph &graph() const noexcept;
  [[nodiscard]] const CfgControlStructure &controlStructure() const noexcept;
  [[nodiscard]] const CfgControlBranch *controllingBranch(CfgNodeId Node) const;
  [[nodiscard]] CfgNodeId entry() const noexcept;
  [[nodiscard]] CfgNodeId exit() const noexcept;
  [[nodiscard]] const std::vector<CfgExpression> &parameters() const noexcept;

private:
  source::FunctionInfo Function;
  CfgGraph Graph;
  CfgNodeId Exit;
  std::vector<CfgExpression> Parameters;
  CfgControlStructure Control;
};

using FunctionCfgGraphs = std::vector<FunctionCfgGraph>;

[[nodiscard]] std::vector<bool>
computeReachableNodes(const FunctionCfgGraph &FunctionGraph);

} // namespace mycpptools::cfg
