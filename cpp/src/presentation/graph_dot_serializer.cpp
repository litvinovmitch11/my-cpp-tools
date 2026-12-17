#include "mycpptools/presentation/graph_dot_serializer.hpp"

#include "mycpptools/dot/dot_writer.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace mycpptools::presentation {

namespace {

enum class AstNodeCategory {
  Declaration,
  Statement,
  Expression,
};

} // namespace

[[nodiscard]] static AstNodeCategory astNodeCategory(ast::AstNodeKind Kind) {
  switch (Kind) {
  case ast::AstNodeKind::FunctionDeclaration:
  case ast::AstNodeKind::ParameterDeclaration:
  case ast::AstNodeKind::VariableDeclaration:
  case ast::AstNodeKind::FieldDeclaration:
  case ast::AstNodeKind::RecordDeclaration:
  case ast::AstNodeKind::OtherDeclaration:
    return AstNodeCategory::Declaration;

  case ast::AstNodeKind::CompoundStatement:
  case ast::AstNodeKind::DeclarationStatement:
  case ast::AstNodeKind::IfStatement:
  case ast::AstNodeKind::ConstexprIfStatement:
  case ast::AstNodeKind::SwitchStatement:
  case ast::AstNodeKind::CaseStatement:
  case ast::AstNodeKind::DefaultStatement:
  case ast::AstNodeKind::ForStatement:
  case ast::AstNodeKind::RangeForStatement:
  case ast::AstNodeKind::WhileStatement:
  case ast::AstNodeKind::DoStatement:
  case ast::AstNodeKind::ReturnStatement:
  case ast::AstNodeKind::BreakStatement:
  case ast::AstNodeKind::ContinueStatement:
  case ast::AstNodeKind::GotoStatement:
  case ast::AstNodeKind::IndirectGotoStatement:
  case ast::AstNodeKind::LabelStatement:
  case ast::AstNodeKind::TryStatement:
  case ast::AstNodeKind::CatchStatement:
  case ast::AstNodeKind::AsmStatement:
  case ast::AstNodeKind::CoroutineBodyStatement:
  case ast::AstNodeKind::CoReturnStatement:
  case ast::AstNodeKind::OtherStatement:
    return AstNodeCategory::Statement;

  case ast::AstNodeKind::LambdaExpression:
  case ast::AstNodeKind::ThrowExpression:
  case ast::AstNodeKind::CoAwaitExpression:
  case ast::AstNodeKind::CoYieldExpression:
  case ast::AstNodeKind::CallExpression:
  case ast::AstNodeKind::BinaryExpression:
  case ast::AstNodeKind::UnaryExpression:
  case ast::AstNodeKind::ConditionalExpression:
  case ast::AstNodeKind::CompileTimeConditionalExpression:
  case ast::AstNodeKind::DeclarationReferenceExpression:
  case ast::AstNodeKind::AddressOfLabelExpression:
  case ast::AstNodeKind::MemberExpression:
  case ast::AstNodeKind::CastExpression:
  case ast::AstNodeKind::LiteralExpression:
  case ast::AstNodeKind::OtherExpression:
    return AstNodeCategory::Expression;
  }

  throw std::invalid_argument("unknown AST node kind");
}

[[nodiscard]] static const std::string &nodeColor(const DotPalette &Palette,
                                                  ast::AstNodeKind Kind) {
  switch (astNodeCategory(Kind)) {
  case AstNodeCategory::Declaration:
    return Palette.PrimaryNodeColor;
  case AstNodeCategory::Statement:
    return Palette.SecondaryNodeColor;
  case AstNodeCategory::Expression:
    return Palette.AccentNodeColor;
  }

  throw std::invalid_argument("unknown AST node category");
}

[[nodiscard]] static std::string clusterId(std::size_t FunctionIndex) {
  return "cluster_" + std::to_string(FunctionIndex);
}

[[nodiscard]] static std::string nodeId(std::size_t FunctionIndex,
                                        ast::AstNodeId Node) {
  return "f" + std::to_string(FunctionIndex) + "_n" +
         std::to_string(Node.value());
}

[[nodiscard]] static std::string nodeId(std::size_t FunctionIndex,
                                        cfg::CfgNodeId Node) {
  return "f" + std::to_string(FunctionIndex) + "_n" +
         std::to_string(Node.value());
}

[[nodiscard]] static std::string edgeId(std::string_view Layer,
                                        std::size_t FunctionIndex,
                                        std::size_t EdgeIndex) {
  return std::string(Layer) + "_f" + std::to_string(FunctionIndex) + "_e" +
         std::to_string(EdgeIndex);
}

static void
addNodeSourceAttributes(dot::DotAttributes &Attributes, const std::string &Id,
                        const std::optional<source::SourceRange> &Range) {
  Attributes.push_back({"id", Id});
  if (Range && Range->BeginOffset < Range->EndOffset)
    Attributes.push_back(
        {"source_range", std::to_string(Range->BeginOffset) + ":" +
                             std::to_string(Range->EndOffset)});
}

static void collectValueUses(const cfg::CfgExpression &Expression,
                             std::unordered_set<std::size_t> &Used) {
  if (Expression.Value)
    Used.insert(Expression.Value->Index);
  for (const auto &Operand : Expression.Operands)
    collectValueUses(Operand, Used);
}

[[nodiscard]] static std::unordered_set<std::size_t>
usedValues(const cfg::CfgGraph &Graph) {
  std::unordered_set<std::size_t> Used;
  for (const auto &Node : Graph.nodes()) {
    if (Node.Payload.Action && Node.Payload.Action->Expression)
      collectValueUses(*Node.Payload.Action->Expression, Used);
  }
  for (const auto &Edge : Graph.edges()) {
    for (const auto &Write : Edge.Payload.Writes)
      collectValueUses(Write.Expression, Used);
  }
  return Used;
}

static std::string valueName(cfg::CfgValueId Id) {
  return "%" + std::to_string(Id.Index);
}

[[nodiscard]] static dot::DotAttributes
cfgNodeAttributes(const DotPalette &Palette, const cfg::CfgNode &Node,
                  bool Reachable, const std::unordered_set<std::size_t> &Used,
                  std::optional<std::string_view> RootLabel = {}) {
  std::string Label;
  for (const auto &Name : Node.Labels)
    Label += Name + ":\n";
  if (Node.Action && Node.Action->Kind == cfg::CfgActionKind::Evaluate &&
      Node.Action->Result && Used.count(Node.Action->Result->Index) != 0) {
    if (Node.Action->Expression &&
        Node.Action->Expression->Category != ast::ValueCategory::PrValue)
      Label += "ref ";
    Label += valueName(*Node.Action->Result) + " = ";
  }
  Label += RootLabel.value_or(Node.Display.Label);
  dot::DotAttributes Attributes{{"label", std::move(Label)}};
  if (!Node.Display.Detail.empty())
    Attributes.push_back({"node_detail", Node.Display.Detail});
  switch (Node.Kind) {
  case cfg::CfgNodeKind::Entry:
  case cfg::CfgNodeKind::Exit:
    Attributes.push_back({"shape", "oval"});
    Attributes.push_back({"style", "filled"});
    Attributes.push_back({"fillcolor", Palette.PrimaryNodeColor});
    break;
  case cfg::CfgNodeKind::Operation:
    Attributes.push_back({"fillcolor", Palette.PrimaryNodeColor});
    break;
  case cfg::CfgNodeKind::Condition:
    Attributes.push_back({"shape", "diamond"});
    Attributes.push_back({"style", "filled"});
    Attributes.push_back({"fillcolor", Palette.SecondaryNodeColor});
    break;
  case cfg::CfgNodeKind::Transfer:
    Attributes.push_back({"fillcolor", Palette.AccentNodeColor});
    break;
  case cfg::CfgNodeKind::NoReturn:
    Attributes.push_back({"shape", "oval"});
    Attributes.push_back({"style", "filled"});
    Attributes.push_back({"fillcolor", Palette.AccentNodeColor});
    break;
  case cfg::CfgNodeKind::Anchor:
    Attributes.push_back({"shape", "ellipse"});
    Attributes.push_back({"style", "filled"});
    Attributes.push_back({"fillcolor", Palette.BackgroundColor});
    break;
  }

  if (!Reachable) {
    bool ReplacedStyle = false;
    for (dot::DotAttribute &Attribute : Attributes) {
      if (Attribute.Name == "style") {
        Attribute.Value = "dashed,filled";
        ReplacedStyle = true;
        break;
      }
    }
    if (!ReplacedStyle)
      Attributes.push_back({"style", "dashed,filled"});
    Attributes.push_back({"color", Palette.MutedTextColor});
    Attributes.push_back({"fontcolor", Palette.MutedTextColor});
  }
  return Attributes;
}

[[nodiscard]] static dot::DotAttributes
cfgEdgeAttributes(const cfg::CfgEdge &Edge, bool Reachable,
                  const DotPalette &Palette) {
  dot::DotAttributes Attributes;
  std::string Label =
      Edge.Label.value_or(Edge.Kind == cfg::CfgEdgeKind::Flow
                              ? ""
                              : std::string(cfg::toString(Edge.Kind)));
  for (const auto &Jump : Edge.Jumps) {
    if (!Label.empty())
      Label += " / ";
    Label += cfg::toString(Jump.Kind);
    if (!Jump.TargetLabel.empty())
      Label += " " + Jump.TargetLabel;
  }
  for (const auto &Write : Edge.Writes) {
    if (!Label.empty())
      Label += " / ";
    Label += valueName(Write.Destination) + " = " +
             cfg::displayExpression(Write.Expression);
  }
  if (!Label.empty())
    Attributes.push_back({"label", std::move(Label)});
  if (!Reachable) {
    Attributes.push_back({"style", "dashed"});
    Attributes.push_back({"color", Palette.MutedTextColor});
  } else if (Edge.Kind == cfg::CfgEdgeKind::ExceptionBranch) {
    Attributes.push_back({"style", "dashed"});
    Attributes.push_back({"color", Palette.ExceptionalFlowEdgeColor});
    Attributes.push_back({"fontcolor", Palette.ExceptionalFlowEdgeColor});
  }
  return Attributes;
}

[[nodiscard]] static dot::DotAttributes
cdgEdgeAttributes(const cdg::CdgGraph::Edge &Edge, const DotPalette &Palette,
                  std::size_t FunctionIndex) {
  const auto &Payload = Edge.Payload;
  const bool Repetition = Payload.Kind == cdg::CdgEdgeKind::LoopRepetition;
  const auto Id = edgeId("cdg", FunctionIndex, Edge.Id.value());
  dot::DotAttributes Attributes{
      {"class", "cdg-edge"},
      {"id", Id},
      {"cdgrole", std::string(cdg::toString(Payload.Kind))},
      {"color", Palette.DependenceEdgeColor},
      {"fontcolor", Palette.DependenceEdgeColor},
      {"penwidth", "1.5"},
  };
  if (Payload.Outcome && (Payload.Label || Payload.CfgOrigin))
    Attributes.push_back({"label", Payload.Label.value_or(std::string(
                                       cfg::toString(*Payload.Outcome)))});
  if (Payload.CfgOrigin)
    Attributes.push_back({"cfgbranch", edgeId("cfg", FunctionIndex,
                                              Payload.CfgOrigin->value())});
  if (Repetition) {
    Attributes.push_back({"constraint", "false"});
    Attributes.push_back({"label", "repeat"});
    Attributes.push_back({"style", "dashed"});
  }
  return Attributes;
}

static void writeDefaults(dot::DotWriter &Writer, const DotPalette &Palette) {
  Writer.writeAttribute("rankdir", "TB");
  Writer.writeAttribute("bgcolor", Palette.BackgroundColor);
  Writer.writeDefaultAttributes(dot::DotElement::Graph,
                                {{"fontname", "Arial"},
                                 {"fontcolor", Palette.MutedTextColor},
                                 {"pad", "0.2"},
                                 {"nodesep", "0.25"},
                                 {"ranksep", "0.45"}});
  Writer.writeDefaultAttributes(dot::DotElement::Node,
                                {{"shape", "box"},
                                 {"style", "rounded,filled"},
                                 {"fontname", "Arial"},
                                 {"fontsize", "10"},
                                 {"fontcolor", Palette.TextColor},
                                 {"color", Palette.BorderColor},
                                 {"margin", "0.12,0.08"}});
  Writer.writeDefaultAttributes(dot::DotElement::Edge,
                                {{"color", Palette.EdgeColor},
                                 {"penwidth", "1.0"},
                                 {"arrowsize", "0.65"},
                                 {"fontname", "Arial"},
                                 {"fontsize", "9"},
                                 {"fontcolor", Palette.MutedTextColor}});
}

static void beginFunctionCluster(dot::DotWriter &Writer,
                                 const DotPalette &Palette,
                                 const source::FunctionInfo &Function,
                                 std::size_t FunctionIndex) {
  Writer.beginSubgraph(clusterId(FunctionIndex));
  Writer.writeAttribute("id", clusterId(FunctionIndex));
  Writer.writeAttribute("label",
                        Function.QualifiedName + " : " + Function.Signature);
  Writer.writeAttribute("color", Palette.BorderColor);
  Writer.writeAttribute("fontcolor", Palette.MutedTextColor);
  Writer.writeAttribute("style", "rounded");
  Writer.writeAttribute("margin", "12");
}

static void writeFunctionGraph(dot::DotWriter &Writer,
                               const DotPalette &Palette,
                               const ast::FunctionAstGraph &FunctionGraph,
                               std::size_t FunctionIndex) {
  beginFunctionCluster(Writer, Palette, FunctionGraph.function(),
                       FunctionIndex);
  const ast::AstGraph &Graph = FunctionGraph.graph();
  for (const ast::AstGraph::Node &Node : Graph.nodes()) {
    const std::string Id = nodeId(FunctionIndex, Node.Id);
    dot::DotAttributes Attributes{
        {"label", Node.Payload.Display.Label},
        {"fillcolor", nodeColor(Palette, Node.Payload.Kind)}};
    addNodeSourceAttributes(Attributes, Id, Node.Payload.Metadata.Source);
    Writer.writeNode(Id, Attributes);
  }

  for (const ast::AstGraph::Edge &Edge : Graph.edges()) {
    dot::DotAttributes Attributes;
    if (Edge.Payload.Role != ast::AstEdgeRole::Child)
      Attributes.push_back(
          {"label", std::string(ast::toString(Edge.Payload.Role))});
    Attributes.push_back({"id", edgeId("ast", FunctionIndex, Edge.Id.value())});

    Writer.writeEdge(nodeId(FunctionIndex, Edge.Source),
                     nodeId(FunctionIndex, Edge.Target), Attributes);
  }

  Writer.endSubgraph();
}

static void writeFunctionGraph(dot::DotWriter &Writer,
                               const DotPalette &Palette,
                               const cfg::FunctionCfgGraph &FunctionGraph,
                               std::size_t FunctionIndex) {
  beginFunctionCluster(Writer, Palette, FunctionGraph.function(),
                       FunctionIndex);
  const cfg::CfgGraph &Graph = FunctionGraph.graph();
  const auto Used = usedValues(Graph);
  const std::vector<bool> Reachable = cfg::computeReachableNodes(FunctionGraph);
  for (const cfg::CfgGraph::Node &Node : Graph.nodes()) {
    const std::string Id = nodeId(FunctionIndex, Node.Id);
    dot::DotAttributes Attributes = cfgNodeAttributes(
        Palette, Node.Payload, Reachable[Node.Id.value()], Used);
    addNodeSourceAttributes(Attributes, Id, Node.Payload.Metadata.Source);
    Writer.writeNode(Id, Attributes);
  }
  for (const cfg::CfgGraph::Edge &Edge : Graph.edges()) {
    dot::DotAttributes Attributes = cfgEdgeAttributes(
        Edge.Payload, Reachable[Edge.Source.value()], Palette);
    Attributes.push_back({"id", edgeId("cfg", FunctionIndex, Edge.Id.value())});
    Writer.writeEdge(nodeId(FunctionIndex, Edge.Source),
                     nodeId(FunctionIndex, Edge.Target), Attributes);
  }
  Writer.endSubgraph();
}

static void writeFunctionCdg(dot::DotWriter &Writer, const DotPalette &Palette,
                             const cfg::FunctionCfgGraph &Cfg,
                             const cdg::FunctionCdgGraph &Cdg,
                             std::size_t FunctionIndex) {
  beginFunctionCluster(Writer, Palette, Cdg.function(), FunctionIndex);
  const auto &Graph = Cdg.graph();
  const auto Used = usedValues(Cfg.graph());
  for (const auto &Node : Graph.nodes()) {
    if (Node.Payload.Kind == cdg::CdgNodeKind::Exit)
      continue;
    const auto &Metadata = Node.Payload.Metadata;
    const auto Id = nodeId(FunctionIndex, Metadata.CfgOrigin);
    // The originating CFG supplies typed value labels and source annotations.
    const auto &Origin = Cfg.graph().node(Metadata.CfgOrigin).Payload;
    std::optional<std::string_view> RootLabel;
    if (Node.Id == Cdg.entry())
      RootLabel = Cdg.function().QualifiedName;
    auto Attributes = cfgNodeAttributes(
        Palette, Origin, Metadata.ReachableFromEntry, Used, RootLabel);
    addNodeSourceAttributes(Attributes, Id, Metadata.Source);
    Writer.writeNode(Id, Attributes);
  }
  for (const auto &Edge : Graph.edges()) {
    const auto Source = Graph.node(Edge.Source).Payload.Metadata.CfgOrigin;
    const auto Target = Graph.node(Edge.Target).Payload.Metadata.CfgOrigin;
    Writer.writeEdge(nodeId(FunctionIndex, Source),
                     nodeId(FunctionIndex, Target),
                     cdgEdgeAttributes(Edge, Palette, FunctionIndex));
  }
  Writer.endSubgraph();
}

DotPalette makeDarkDotPalette() {
  return DotPalette{
      "transparent", "#F3F4F6", "#D4D4D4", "#4B5563", "#6B7280",
      "#1E3A5F",     "#1F4D3A", "#4A3B16", "#7DD3FC",
  };
}

GraphDotSerializer::GraphDotSerializer()
    : GraphDotSerializer(makeDarkDotPalette()) {}

GraphDotSerializer::GraphDotSerializer(DotPalette Palette)
    : Palette(std::move(Palette)) {}

bool GraphDotSerializer::writeAst(
    std::ostream &Output, const ast::FunctionAstGraphs &FunctionGraphs) const {
  dot::DotWriter Writer(Output, "AST");
  writeDefaults(Writer, Palette);

  for (std::size_t Index = 0; Index < FunctionGraphs.size(); ++Index)
    writeFunctionGraph(Writer, Palette, FunctionGraphs[Index], Index);

  Writer.finish();
  return Writer.good();
}

bool GraphDotSerializer::writeCfg(
    std::ostream &Output, const cfg::FunctionCfgGraphs &FunctionGraphs) const {
  dot::DotWriter Writer(Output, "CFG");
  writeDefaults(Writer, Palette);

  for (std::size_t Index = 0; Index < FunctionGraphs.size(); ++Index)
    writeFunctionGraph(Writer, Palette, FunctionGraphs[Index], Index);

  Writer.finish();
  return Writer.good();
}

bool GraphDotSerializer::writeCdg(
    std::ostream &Output, const cfg::FunctionCfgGraphs &CfgGraphs,
    const cdg::FunctionCdgGraphs &CdgGraphs) const {
  if (CfgGraphs.size() != CdgGraphs.size())
    return false;
  for (std::size_t Index = 0; Index < CfgGraphs.size(); ++Index)
    if (CfgGraphs[Index].function().Id != CdgGraphs[Index].function().Id ||
        CfgGraphs[Index].graph().nodeCount() !=
            CdgGraphs[Index].graph().nodeCount())
      return false;

  dot::DotWriter Writer(Output, "CDG");
  writeDefaults(Writer, Palette);
  Writer.writeAttribute("ranksep", "0.65 equally");
  Writer.writeAttribute("outputorder", "edgesfirst");
  if (CdgGraphs.size() > 1)
    Writer.writeAttribute("newrank", "true");

  for (std::size_t Index = 0; Index < CdgGraphs.size(); ++Index)
    writeFunctionCdg(Writer, Palette, CfgGraphs[Index], CdgGraphs[Index],
                     Index);

  if (CdgGraphs.size() > 1) {
    // Rank the roots together and order them without packing away edge labels.
    Writer.beginSubgraph("function_roots");
    Writer.writeAttribute("rank", "same");
    for (std::size_t Index = 0; Index < CfgGraphs.size(); ++Index)
      Writer.writeNode(nodeId(Index, CfgGraphs[Index].entry()));
    Writer.endSubgraph();
    for (std::size_t Index = 1; Index < CfgGraphs.size(); ++Index)
      Writer.writeEdge(nodeId(Index - 1, CfgGraphs[Index - 1].entry()),
                       nodeId(Index, CfgGraphs[Index].entry()),
                       {{"style", "invis"}});
  }

  Writer.finish();
  return Writer.good();
}

} // namespace mycpptools::presentation
