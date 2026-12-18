# Analysis support and guarantees

This page separates behavior the project guarantees from deliberate
abstractions and capabilities that do not exist yet. A valid construct is not
“unsupported” merely because the graph represents it at a higher level than a
compiler would.

The construct-by-construct AST and CFG coverage matrix is in the
[README](../README.md#c-ast-construct-coverage). Its **Shadowed** entries
are the construct-level form of the documented high-level abstractions below.
Invalid source code and malformed internal graphs are tested failure cases, not
language-support categories.

Support does not disappear between stages. Every valid function AST produces a
CFG, and every valid function CFG produces a CDG. A downstream stage may
deliberately omit details that are irrelevant to its analysis, but it must not
reject a valid upstream graph merely because its representation is more
abstract.

## Supported AST foundation

The following behavior is part of the tested AST contract:

- collection of user-written definitions in the main file, including methods,
  constructors, destructors, operators, primary templates, explicit
  specializations, and explicitly defaulted or deleted functions;
- exclusion of header-only definitions, implicit functions, implicit template
  instantiations, duplicate identities, and separate lambda call-operator
  graphs;
- owning rooted trees with one parent per non-root node, contiguous child
  order, source byte ranges, stable function identities, and no borrowed Clang
  state;
- lambda bodies in their enclosing function AST and local-class methods only
  in their own function graph;
- project-owned node kinds, edge roles, and typed metadata for every fact used
  by CFG.

The exact node and edge vocabulary is in [AST graph model and
coverage](ast-model.md).

## Supported CFG semantics

| Area | Guaranteed behavior | Regression corpus |
| --- | --- | --- |
| Function boundaries | Exactly one entry and exit; unreachable nodes retained and marked by reachability | `basic`, `unreachable` |
| Branches | `if`, nested conditions, `&&`, `||`, `!`, and conditional expressions preserve branching, including throwing arms. A directly returned conditional ends each normal arm with its own return. Other conditional consumers can use one shared result | `branches`, `expressions`, `control_semantics`, `templates_and_methods` |
| Known Boolean conditions | Only feasible outcomes are connected for side-effect-free known Boolean tests, including tests inside short-circuit expressions and loops. Skipped source nodes remain in the graph. | `constant_conditions`, `control_semantics` |
| Operand sequencing | Typed operands, right-before-left assignment, left-before-right shifts, and callable selection before arguments | `expressions`, `control_semantics` |
| Initialization | Typed declarations own ordered initializers, nested lists, and array dimensions and fill information when available. Structured bindings retain their symbols | `expressions`, `control_semantics` |
| Loops | Classic `for`, range-for, `while`, `do`/`while`, nesting, `break`, and `continue` | `loops`, `control_flow`, `range_for` |
| Range protocol | Separate range, begin, end, comparison, element binding, and increment operations. Constant or dependent array bounds and member or ADL lookup. Unresolved protocol operations conservatively retain exception outcomes | `range_for`, `control_semantics`, `range_for_noexcept` adapter fixture |
| Switch | Cases, default, ranges, and fallthrough have explicit branch edges | `control_flow`, `switch_and_goto`, `clang_extensions` |
| Labels and goto | Direct goto, break, and continue annotate edges. Computed targets, unreachable regions, and jump-only cycles retain their execution paths | `switch_and_goto`, `clang_extensions`, `exceptions_and_labels` |
| Exceptions | `try`, typed and catch-all handlers, throw, rethrow, default-argument exceptions, direct routing of known arithmetic throws, and non-returning termination at a known nonthrowing boundary or a throwing catch copy | `exceptions_and_labels`, `range_for`, `control_semantics` |
| Function try blocks | Constructor initialization is protected; constructor/destructor handlers implicitly rethrow on completion | `local_classes` |
| Calls | Potentially throwing calls have exceptional flow. A direct `[[noreturn]]` call preserves the outcome where control never returns, including when it can also throw | `branches`, `unreachable` |
| Compile-time selection | Non-dependent `if constexpr` and builtin choice keep only the selected branch; dependent forms preserve both | `constexpr`, `templates_and_methods`, `clang_extensions` |
| Lambdas | Capture initializers execute in the enclosing CFG; the lambda body remains opaque there | `lambdas` |
| Coroutines | `co_await`, `co_yield`, and `co_return` use high-level suspend, resume, and transfer flow, including use of an abstract resume result | `coroutines` |
| Assembly | Ordinary assembly is atomic; `asm goto` has label branches and fallthrough | `clang_extensions` |
| Unknown syntax | Valid AST nodes without specialized control behavior remain atomic or preserve child flow | all examples |

Focused unit tests assert semantic ordering, edge kinds, reachability,
transactionality, exceptional targets, and graph invariants. Golden tests then
exercise every example through Clang, the native analysis pipeline, and
deterministic AST, CFG, and CDG DOT serialization.

## Supported with deliberate abstraction

These behaviors work according to a narrower documented guarantee:

| Area | What is guaranteed | What is deliberately omitted |
| --- | --- | --- |
| Calls | Intraprocedural call operations and conservative exceptional edges | Callee CFG expansion and interprocedural propagation |
| Exceptions | Possible handler routing and uncaught flow | Complete C++ exception type matching and `noexcept` proof |
| Range-for | Project-owned iterator operations and separate exception outcomes | Complete iterator overload and lifetime lowering for dependent or opaque forms |
| Coroutines | Ready, suspend, resume, and return structure | Generated state machine and hidden protocol-call exceptions |
| Object lifetime | User-visible initialization and operations | Implicit destruction, temporary cleanup regions, and lifetime analysis |
| Evaluation order | Explicitly modeled sequencing and stable extraction in AST child order | Enumeration of every order permitted by C++ |
| Unknown parser nodes | Retention as atomic operations or transparent child flow | Specialized semantics until a project-owned kind or metadata field is added |

These are valid CFGs within the project model. They must not be reported as
parse failures or unsupported C++.

## Supported native CDG semantics

The [CDG branch hierarchy](cdg-model.md) assigns one parent to every program
node and records loop repetition separately. The function root, explicit
branch outcomes, and source ranges are preserved in native DOT. The
`cdg_hierarchy` case and native graph tests cover the lecture example, early
returns, nested loops, resolved tests, switch fallthrough, and source jumps.

Exception dispatch owns its `catch` bodies in the CDG. Handlers without a
dispatcher keep the containing branch as their owner. Throw-site routing,
uncaught propagation, and other unstructured transfers are CFG execution
detail. The `cdg_hierarchy` and `exceptions_and_labels` cases exercise both
dispatched and direct handler routing.

## Supported CDG presentation

The browser lays out the standalone CDG by structural levels. Graphviz
keeps branch labels and orders the function clusters in one top-aligned row.
Browser end-to-end tests check the lecture example, visible branch labels,
function focus, and source navigation.

## Not implemented

The project currently makes no claim to provide:
- data-flow, def-use, alias, value-range, or lifetime analysis;
- interprocedural CFG composition or call-graph analysis;
- complete type, template-argument, preprocessor, comment, or attribute graphs;
- public multi-tenant execution isolation.

These require explicit designs and tests before they can move into Supported or
Abstracted status.

## Browser input and source mapping

The browser sends one source buffer to Clang under C++20. The example menu
contains self-contained files that work with this input model. The full
native regression corpus also includes sources with adjacent headers, which
are supplied through their normal file paths during native testing.

All three browser graph types use the native node IDs and main-file byte ranges
for bidirectional highlighting. One caret position can match several nodes.
Clicking a node with a range highlights that exact range in the editor. A
synthetic node can be selected without a range. The mapping is valid for the
analyzed source snapshot and is cleared when the source changes.

## Running each evidence layer

```bash
ctest --test-dir cpp/build -L contract --output-on-failure
ctest --test-dir cpp/build -L golden --output-on-failure
ctest --test-dir cpp/build -L negative --output-on-failure
ctest --test-dir cpp/build -L architecture --output-on-failure
```

Run the complete CTest suite for native validation. The README lists the
monorepo quality checks, release build, and end-to-end commands. See
[Build and test](../README.md#build-and-test).
