#pragma once

#include "mycpptools/ast/ast_graph.hpp"

#include <optional>
#include <string>
#include <unordered_map>

namespace clang {

class ASTContext;
class Decl;
class DynTypedNode;
class FunctionDecl;
class OpaqueValueExpr;
class SourceRange;
class Stmt;
class ValueDecl;

} // namespace clang

namespace mycpptools::clang_frontend {

class ClangAstMapper {
public:
  explicit ClangAstMapper(clang::ASTContext &Context);

  [[nodiscard]] ast::AstNode makeNode(const clang::Decl &Declaration) const;
  [[nodiscard]] ast::AstNode makeNode(const clang::Stmt &Statement) const;

  [[nodiscard]] ast::AstEdgeRole edgeRole(const clang::DynTypedNode &Parent,
                                          const clang::Decl &Child) const;
  [[nodiscard]] ast::AstEdgeRole edgeRole(const clang::DynTypedNode &Parent,
                                          const clang::Stmt &Child) const;

  [[nodiscard]] source::FunctionInfo
  makeFunctionInfo(const clang::FunctionDecl &Function) const;

private:
  [[nodiscard]] std::optional<source::SourceRange>
  sourceRange(clang::SourceRange Range) const;
  [[nodiscard]] std::string sourceText(clang::SourceRange Range) const;
  [[nodiscard]] std::size_t
  symbolFor(const clang::ValueDecl &Declaration) const;

  clang::ASTContext &Context;
  mutable std::unordered_map<const clang::Decl *, std::size_t> Symbols;
  mutable std::unordered_map<const clang::OpaqueValueExpr *, std::size_t>
      OpaqueValues;
};

} // namespace mycpptools::clang_frontend
