#include "cfg_expression.hpp"

#include <utility>

namespace mycpptools::cfg {

CfgExpression valueReference(CfgValueId Id, std::string Type) {
  return {CfgExpressionKind::Value, std::move(Type), {}, {}, Id};
}

CfgExpression symbolReference(const ast::AstNodeMetadata &Metadata) {
  return {CfgExpressionKind::Symbol,
          Metadata.TypeName.value_or(""),
          Metadata.Name.value_or(""),
          {},
          {},
          Metadata.Symbol};
}

CfgExpression conversionExpression(const ast::AstNodeMetadata &Metadata) {
  CfgExpression Result{CfgExpressionKind::Conversion,
                       Metadata.TypeName.value_or(""),
                       Metadata.Operator.value_or("")};
  Result.Category = Metadata.Category;
  Result.CastSyntax = Metadata.SemanticSpelling;
  Result.CastTargetType = Metadata.ExplicitCastType;
  return Result;
}

bool isAssignmentOperator(std::string_view Operator) {
  return !Operator.empty() && Operator.back() == '=' && Operator != "==" &&
         Operator != "<=" && Operator != ">=" && Operator != "!=";
}

static CfgExpressionKind expressionKind(const ast::AstNode &Node) {
  using AstKind = ast::AstNodeKind;
  using Kind = CfgExpressionKind;
  if (Node.Metadata.Form) {
    switch (*Node.Metadata.Form) {
    case ast::ExpressionForm::Subscript:
      return Kind::Subscript;
    case ast::ExpressionForm::Construct:
      return Kind::Construct;
    case ast::ExpressionForm::InitializerList:
      return Kind::InitializerList;
    case ast::ExpressionForm::ValueInitialize:
      return Kind::ValueInitialize;
    case ast::ExpressionForm::OpaqueValue:
      return Kind::Opaque;
    case ast::ExpressionForm::This:
      return Kind::This;
    }
  }
  switch (Node.Kind) {
  case AstKind::LiteralExpression:
    return Kind::Literal;
  case AstKind::DeclarationReferenceExpression:
    return Kind::Symbol;
  case AstKind::AddressOfLabelExpression:
    return Kind::LabelAddress;
  case AstKind::UnaryExpression:
    return Kind::Unary;
  case AstKind::BinaryExpression:
    return Node.Metadata.Operator &&
                   isAssignmentOperator(*Node.Metadata.Operator)
               ? Kind::Assignment
               : Kind::Binary;
  case AstKind::CastExpression:
    return Kind::Conversion;
  case AstKind::CallExpression:
    return Kind::Call;
  case AstKind::MemberExpression:
    return Kind::Member;
  default:
    return Kind::Opaque;
  }
}

CfgExpression
describeExpression(const ast::AstGraph &Ast, ast::AstNodeId Node,
                   const std::vector<std::optional<CfgValueId>> &Values) {
  const auto &Payload = Ast.node(Node).Payload;
  const auto &Metadata = Payload.Metadata;
  const auto &Children = Ast.outgoingEdges(Node);
  if (Values[Node.value()]) {
    auto Reference =
        valueReference(*Values[Node.value()], Metadata.TypeName.value_or(""));
    Reference.Category = Metadata.Category;
    return Reference;
  }
  if (Metadata.IsTransparent && Children.size() == 1)
    return describeExpression(Ast, Ast.edge(Children.front()).Target, Values);

  const CfgExpressionKind Kind = expressionKind(Payload);
  CfgExpression Result =
      Kind == CfgExpressionKind::Conversion
          ? conversionExpression(Metadata)
          : CfgExpression{Kind, Metadata.TypeName.value_or("")};
  if (Kind == CfgExpressionKind::Symbol) {
    auto Symbol = symbolReference(Metadata);
    Symbol.Category = Metadata.Category;
    return Symbol;
  }
  Result.Category = Metadata.Category;
  Result.ArrayExtent = Metadata.ArrayExtent;
  Result.FillsRemainingElements = Metadata.FillsRemainingElements;
  if (Kind == CfgExpressionKind::Opaque)
    Result.Text = Metadata.SemanticSpelling.empty() ? Payload.Display.Label
                                                    : Metadata.SemanticSpelling;
  else
    Result.Text = Metadata.Operator.value_or(Metadata.Value.value_or(
        Metadata.TargetLabel.value_or(Metadata.Name.value_or(""))));
  Result.Symbol = Metadata.Symbol;
  if (Kind == CfgExpressionKind::Unary &&
      Metadata.SemanticSpelling == "postfix")
    Result.Postfix = true;
  if (Kind == CfgExpressionKind::Member)
    Result.Text += Metadata.Name.value_or("");
  if (Metadata.ChildrenAreUnevaluated)
    return Result;
  for (const auto Id : Children) {
    const auto &Edge = Ast.edge(Id);
    if (Edge.Payload.Role != ast::AstEdgeRole::LambdaBody)
      Result.Operands.push_back(describeExpression(Ast, Edge.Target, Values));
  }
  return Result;
}

bool usesValueReference(const CfgExpression &Expression) {
  if (Expression.Kind == CfgExpressionKind::Value)
    return true;
  for (const auto &Operand : Expression.Operands) {
    if (usesValueReference(Operand))
      return true;
  }
  return false;
}

static std::string displayOperands(const std::vector<CfgExpression> &Operands,
                                   std::size_t First = 0) {
  std::string Text;
  for (std::size_t Index = First; Index < Operands.size(); ++Index) {
    if (Index != First)
      Text += ", ";
    Text += displayExpression(Operands[Index]);
  }
  return Text;
}

static std::string displayOperand(const CfgExpression &Expression) {
  if (Expression.Kind == CfgExpressionKind::Conversion &&
      Expression.CastSyntax.empty() && Expression.Operands.size() == 1)
    return displayOperand(Expression.Operands.front());
  std::string Text = displayExpression(Expression);
  if (Expression.Kind == CfgExpressionKind::Binary ||
      Expression.Kind == CfgExpressionKind::Assignment)
    return "(" + Text + ")";
  return Text;
}

std::string displayExpression(const CfgExpression &Expression) {
  const auto &Operands = Expression.Operands;
  switch (Expression.Kind) {
  case CfgExpressionKind::Value:
    return Expression.Text.empty() && Expression.Value
               ? "%" + std::to_string(Expression.Value->Index)
               : Expression.Text;
  case CfgExpressionKind::ValueInitialize:
    return "{}";
  case CfgExpressionKind::This:
    return "this";
  case CfgExpressionKind::InitializerList:
    return "{" + displayOperands(Operands) + "}";
  case CfgExpressionKind::Conversion:
    if (Operands.size() == 1) {
      const auto &Operand = Operands.front();
      if (Expression.CastSyntax.empty())
        return displayExpression(Operand);
      const auto &TargetType = Expression.CastTargetType.empty()
                                   ? Expression.Type
                                   : Expression.CastTargetType;
      if (Expression.CastSyntax == "c-style")
        return "(" + TargetType + ")" + displayOperand(Operand);
      if (Expression.CastSyntax == "functional") {
        if (Operand.Kind == CfgExpressionKind::InitializerList)
          return TargetType + displayExpression(Operand);
        return TargetType + "(" + displayExpression(Operand) + ")";
      }
      return Expression.CastSyntax + "<" + TargetType + ">(" +
             displayExpression(Operand) + ")";
    }
    break;
  case CfgExpressionKind::Unary:
    if (Operands.size() == 1) {
      const auto Operand = displayOperand(Operands.front());
      return Expression.Postfix ? Operand + Expression.Text
                                : Expression.Text + Operand;
    }
    break;
  case CfgExpressionKind::Binary:
  case CfgExpressionKind::Assignment:
    if (Operands.size() == 2)
      return displayOperand(Operands[0]) + " " + Expression.Text + " " +
             displayOperand(Operands[1]);
    break;
  case CfgExpressionKind::Subscript:
    if (Operands.size() == 2)
      return displayExpression(Operands[0]) + "[" +
             displayExpression(Operands[1]) + "]";
    break;
  case CfgExpressionKind::Call:
    if (!Operands.empty()) {
      const auto &Target = Operands.front();
      const std::string Callee =
          Expression.Text.empty() || usesValueReference(Target) ||
                  Target.Kind == CfgExpressionKind::Member
              ? displayExpression(Target)
              : Expression.Text;
      return Callee + "(" + displayOperands(Operands, 1) + ")";
    }
    if (!Expression.Text.empty())
      return Expression.Text + "()";
    break;
  case CfgExpressionKind::Construct:
    return Expression.Type + "(" + displayOperands(Operands) + ")";
  case CfgExpressionKind::Member:
    if (Operands.size() == 1)
      return displayExpression(Operands.front()) + Expression.Text;
    break;
  case CfgExpressionKind::LabelAddress:
    return "&&" + Expression.Text;
  case CfgExpressionKind::CaughtException:
    return "exception object";
  case CfgExpressionKind::DependentRangeEndpoint:
    return Expression.Text + "(" + displayOperands(Operands) + ")";
  default:
    break;
  }
  return Expression.Text;
}

} // namespace mycpptools::cfg
