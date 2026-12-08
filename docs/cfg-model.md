# CFG graph model and coverage

This document describes the project-owned control-flow graph produced by
`CfgPrinter` and exposed through both the Go API and browser analysis selector.

The explicit Supported, Abstracted, and Not implemented matrix is documented
in [Analysis support and guarantees](analysis-support.md).

## Pipeline and ownership

```text
Clang AST
    -> FunctionAstGraph
    -> project-owned CFG builder
    -> FunctionCfgGraph
    -> GraphDotSerializer
    -> DOT
```

Clang is used only to parse source and populate the project-owned AST. The CFG
builder consumes `FunctionAstGraph`; it does not access Clang objects, inspect
Clang node-name strings, or use `clang::CFG`, LLVM analysis passes, compiler CFG
dumps, or third-party CFG builders.

This is an architectural invariant: every valid function AST accepted by the
AST layer must produce a CFG. A known `AstNodeKind` is modeled explicitly when
it changes control flow. Other declarations, statements, and expressions are
kept as atomic operations, and unknown statement wrappers preserve the control
flow of their children. New Clang syntax therefore cannot be rejected merely
because the CFG has no dedicated spelling for it.

Completed CFGs own their operations, operands, and control-flow edges. AST IDs
and byte ranges provide provenance. Building a collection is transactional.
Success returns every function CFG. A structural failure returns one typed
error and leaves DOT output empty.

## Graph contract

Each function has exactly one `Entry` and one `Exit`. `Entry` is the graph root,
has no predecessors, and has one flow successor. `Exit` has no successors.

CFG nodes have these project-owned kinds:

| Kind | Meaning |
| --- | --- |
| `Entry`, `Exit` | unique function boundaries |
| `Operation` | an atomic declaration, expression, call, or ordinary statement |
| `Condition` | a Boolean, switch, exception, or assembly decision |
| `Transfer` | return, throw, coroutine return, or computed goto |
| `Anchor` | a suspended coroutine or a cycle containing only jumps |
| `NoReturn` | terminal for a non-returning call outcome or an exception escaping a nonthrowing function |

`break`, `continue`, and direct `goto` are annotations on execution edges.
The edge retains its original outcome, so a conditional edge can be both
`true` and a `continue`. Each jump owns its optional source range and the
target label for a direct goto. Labels attach to the resolved targets.

Edges distinguish normal flow, true and false branches, switch cases and
default, exceptions, indirect and assembly branches, assembly fallthrough, and
coroutine suspend and resume flow. Switch and label-target edges retain their
source spelling for DOT labels. An operation may have one exceptional
successor and either a flow successor or a no-return successor. An
indirect-goto transfer may have several target successors. Other transfer
nodes have one successor.

Nodes may retain their originating AST node ID and source range so later
analyses can relate CFG results to source without borrowing compiler state.
CFG DOT preserves available ranges using the same `source_range` attribute
as AST DOT. Entry and exit have no source range.

A CFG action owns its expression, declaration binding or result as applicable.
Expressions carry types, operand trees, and function-local IDs for known
symbols and intermediate values. An edge can write a value selected by its
branch. For example, both outcomes of `&&` may feed a later return through
one value, with only the true path of the left operand evaluating the right
operand. The DOT view displays used intermediate values as `%N`.

A conditional expression evaluates its condition and only the selected arm.
When a `return` directly consumes a conditional, the CFG puts a return on
each normal arm, including nested selections. It preserves the original
operand conversions and source range. A throwing arm transfers control to its
exception target. Calls that can throw retain an execution node before the
return.

When a later expression or declaration consumes the conditional result,
simple symbol and literal arms, including their implicit conversions, supply
the selected result on the outgoing edges. For `Flag ? Right : Left`, the
edges can read `true / %0 = Right` and `false / %0 = Left` before the action
that consumes `%0`. Nested conditionals write to the same result when one
feeds an arm of another. Nonthrowing implicit conversions on those arms are
part of the written expressions. The result retains the expression's value
category.
Arms with calls or other operations retain their execution nodes, and a
`void` conditional has no result write. A member access through the current
object retains a `this` receiver even when the source leaves it implicit.

A straight-line definition such as `int Sum = Left + Right;` is a single
declaration action. `return -1;` is a single transfer with a unary
expression operand. Expressions with separate control outcomes can still
appear ahead of the declaration or transfer that consumes their results.

The graph also retains unreachable nodes. `computeReachableNodes` derives
reachability from `Entry`. DOT renders unreachable nodes and their outgoing
edges with a dashed muted style. Reachable exception edges use a dashed
amber stroke.

## Construction rules

- Function parameters are stored as typed bindings on the CFG function.
- Constructor initializer expressions execute before the constructor body;
  function-try-block handlers cover exceptions from both regions. Reaching the
  end of a constructor or destructor function-try-block handler implicitly
  rethrows the active exception.
- Variable definitions retain the declarator and initialization form.
  List initializers own ordered elements, nested lists, and available array
  extents and implicit-fill information. When a list needs separate control
  flow, element evaluations still run in list order and feed the corresponding
  positions in the declaration. Structured bindings retain their ordered names,
  types, and symbol IDs so references in the body can identify them.
- `return` and `co_return` evaluate their value before transferring to `Exit`.
- Control-flow-transparent expression wrappers, including source parentheses
  and non-executable compiler cleanup wrappers, do not create CFG nodes; their
  single expression child carries the operation or condition.
- A direct call to a function declared `[[noreturn]]` has no normal successor,
  including when it is used as a condition. A potentially throwing call
  retains its exceptional successor and a separate `NoReturn` terminal. A
  call known to be nonthrowing is terminal itself. The terminal abstracts
  away what the callee does without returning control.
- `break`, `continue`, direct `goto`, source labels, switch fallthrough, and
  nested loop/switch targets are resolved explicitly.
- Indirect goto branches to address-taken labels in the function. If the AST
  contains no address-taken label, the builder conservatively uses all labels;
  a function without any label uses an `unknown` branch to `Exit`.
- `if`, classic `for`, `while`, `do`/`while`, range-for, and `switch` are built
  directly from semantic AST edge roles.
- A range-for evaluates and binds its range once. It declares separate
  begin and end values, compares them, initializes the loop variable from
  the dereferenced begin value, and increments begin on normal body
  completion or `continue`. Arrays use the range address and its bound.
  Other concrete ranges use member calls or argument-dependent lookup.
  A dependent-sized array retains its bound expression. An unresolved
  iterator protocol keeps conservative exceptional outcomes. Each protocol
  phase retains its own exception edge when it may throw, including when a
  nonthrowing protocol call has a potentially throwing argument.
- Array iteration uses the same cyclic CFG representation. Exact trip counts
  and termination proofs are outside this model.
- CFG labels combine short source snippets with typed expressions and
  intermediate results. Explicit casts retain their conversion spelling.
  Anonymous type spellings omit compiler-generated file locations.
- Built-in `&&`, `||`, and `?:` preserve short-circuit control flow. The comma
  operator preserves left-to-right sequencing.
- A Boolean test with a value known without side effects or undefined
  behavior has only the feasible Boolean edge. This applies to ordinary
  `if` and loop tests, conditional selectors, and built-in short-circuit
  operands. Nodes skipped by that test stay in the CFG. Reachability also
  accounts for other paths, such as jumps to labels. Evaluated side effects
  and explicit loop exits remain part of the flow.
- When C++ leaves the order of sibling expression evaluation unspecified, the
  CFG uses stable AST child order as a deterministic normalization. All sibling
  expressions remain present; the order is not a claim about one concrete
  runtime execution.
- Built-in assignments evaluate the right-hand side before the left-hand
  side. When either side needs separate control flow, the graph evaluates and
  records both operands in that order, including for assignment conditions.
  When shifts, subscripts, pointer-to-member operations, or calls need separate
  control flow, extracting an operand preserves any required earlier
  evaluation. This includes selecting a callable before evaluating arguments.
- Unevaluated operands such as those below `sizeof`, `noexcept`, and `requires`
  remain AST data but do not become executable CFG operations. A non-dependent
  `__builtin_choose_expr` builds only its selected expression.
- A lambda expression is atomic in its enclosing function. Its body does not
  leak into that function's CFG, while control flow in capture initializers is
  evaluated before lambda construction.
- For a non-dependent `if constexpr`, only the selected branch is built. A
  dependent primary template keeps both branches.
- `try`, typed handlers, catch-all handlers, explicit `throw`, and rethrow are
  represented with exceptional edges. Calls, construction, allocation,
  deletion, `dynamic_cast`, and `typeid` are conservatively marked as
  potentially throwing by the AST adapter. Default arguments and default
  member initializers can add exceptional outcomes of their own. Exceptions
  with an unknown type reach a shared handler dispatch. A known arithmetic
  throw goes directly to the first matching handler in the nearest applicable
  scope when the handler types are resolved. Arithmetic handler matching
  uses canonical types and ignores top-level cv-qualification and references.
  It does not apply arithmetic conversions. A handler without a local binding
  or class copy starts at its body. Named bindings and unnamed class catches
  by value retain initialization from the exception object. An exception
  from that copy reaches a `std::terminate` terminal. Propagation beyond
  the function reaches `std::terminate` at a known nonthrowing boundary
  and `Exit` otherwise. A throwing arm of a conditional has only
  its exceptional successor.
- `co_await` and `co_yield` use high-level ready, suspend, and resume flow.
  An await expression used as an operand supplies an abstract resume
  result. `co_return` transfers to the function exit. The generated state
  machine and complete exceptional behavior of hidden protocol calls
  remain abstractions.
- Ordinary inline assembly is atomic. `asm goto` has explicit label branches
  and a fallthrough path.

The builder resolves targets before publishing the graph. Empty sequences,
empty branch bodies, source labels, and loop or switch continuations collapse
to direct edges. A cycle made entirely of jumps keeps one program point with
a back edge so reachability and termination analysis can see that path.

## Abstraction boundaries

The CFG accepts every valid project AST, but acceptance is not the same as
reproducing every compiler lowering detail. The model deliberately remains
source-oriented:

- calls are intraprocedural atomic operations;
- potentially throwing operations are conservative rather than a complete
  language-level `noexcept` proof;
- unknown exceptions, rethrows, and throws outside the modeled arithmetic
  types use conservative handler branches. Class and pointer matching are
  outside exact handler selection;
- object lifetimes, implicit destructor calls, temporary cleanup regions, and
  compiler-generated coroutine machinery are not expanded;
- unspecified sibling evaluation order is normalized to stable AST order;
- general data-flow analysis, complete C++ object and scope semantics, and
  source regeneration remain outside this model. Opaque constructs retain
  their existing control-flow abstraction.

These are documented abstractions inside a valid CFG, not unsupported AST
constructs or reasons for the builder to fail. Builder errors are reserved for
broken AST invariants, missing required semantic roles or enclosing targets,
unresolved direct labels, and internal CFG invariant violations.

## Test coverage

Every source in `cpp/examples` is passed through the AST, CFG, and CDG pipelines.
Golden tests compare deterministic DOT byte for byte. Together the corpus
covers linear code, declarations, expression forms, branches, short-circuiting,
all loop forms, switch fallthrough, direct and indirect goto, labels, local
classes, lambdas, templates, `if constexpr`, exceptions, coroutines, ordinary
assembly, `asm goto`, unreachable regions, literals, escaping, and translation
units with no collected functions.

Unit tests validate graph invariants, reachability, short-circuit construction,
label resolution, exceptional flow, transactional failure, deterministic DOT
presentation, and output failure handling. An integration failure test verifies
invalid C++, diagnostics, non-zero status, and absence of partial DOT output.
