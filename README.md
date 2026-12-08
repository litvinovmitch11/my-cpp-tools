# my-cpp-tools

[![CI](https://github.com/litvinovmitch11/my-cpp-tools/actions/workflows/ci.yml/badge.svg)](https://github.com/litvinovmitch11/my-cpp-tools/actions/workflows/ci.yml)
[![Security](https://github.com/litvinovmitch11/my-cpp-tools/actions/workflows/security.yml/badge.svg)](https://github.com/litvinovmitch11/my-cpp-tools/actions/workflows/security.yml)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)

`my-cpp-tools` turns C++ source code into interactive program-analysis graphs.
The local product provides complete AST, CFG, and CDG browser pipelines: edit C++,
select an analysis, run the Clang-backed project tools through the local Go API,
and inspect the result as an interactive graph.

> [!WARNING]
> The backend is local-only and must not be exposed to untrusted
> networks. Clang runs as a native process and is not isolated by a container
> or OS sandbox.

![Analysis viewer with a C++ editor and interactive graph](docs/assets/ast-viewer.png)

## Architecture

```text
React editor + AST/CFG/CDG selector
              │
              ├── POST /api/v1/ast ── AstPrinter ── AST DOT ──┐
              ├── POST /api/v1/cfg ── CfgPrinter ── CFG DOT ──┤
              └── POST /api/v1/cdg ── CdgPrinter ── CDG DOT ──┤
                                                              ▼
                                                      Graphviz Web Worker
                                                              │ sanitized SVG
                                                              ▼
                                                   interactive graph view
```

The monorepo has three components:

- `cpp/` contains the Clang-based AST adapter and the project-owned AST, CFG,
  and native CDG analysis.
- `backend/` contains the Go API, validation, process limits, and error mapping.
- `web/` contains the React/TypeScript editor and Graphviz visualization.

The browser exposes AST, CFG, and CDG. `CfgPrinter` builds CFG manually from the
project-owned AST. `CdgPrinter` derives strong control dependence manually from
that CFG through the project-owned post-dominator relation. The project does not use
`clang::CFG`, LLVM analysis passes, or third-party CFG/CDG builders.

See [AST graph model and coverage](docs/ast-model.md) for the exact function
selection rules, node and edge categories, tested constructs, and known gaps.
See [CFG graph model and coverage](docs/cfg-model.md) for CFG invariants,
construction rules, semantic abstractions, and tested constructs.
See [CDG model and semantics](docs/cdg-model.md) for strong post-dominance,
control-dependence rules, termination behavior, and CFG traceability.
See the [architecture overview](docs/architecture.md) for component ownership,
dependency boundaries, supported analysis, and deliberate limits.
See [analysis support and guarantees](docs/analysis-support.md) for the detailed
per-layer guarantees and their test evidence.

## Prerequisites

- CMake 3.28.3 or newer
- LLVM and Clang 22 with development packages (the reference toolchain)
- Go 1.27.4 or newer
- Node.js 24.15.0 or later in the 24.x line, or Node.js 26 or newer
- `make` and `rg` (ripgrep)

The code may build with another matching LLVM/Clang release, but exact AST shape
is compiler-version-dependent and the checked-in golden output targets Clang 22.
On Ubuntu, the required packages are commonly named `clang-22`,
`clang-format-22`, `clang-tidy-22`, `llvm-22-dev`, and `libclang-22-dev`.

## Start from a fresh clone

```bash
git clone https://github.com/litvinovmitch11/my-cpp-tools.git
cd my-cpp-tools
make bootstrap
make dev
```

Open `http://127.0.0.1:5173`. `make dev` builds `AstPrinter`, `CfgPrinter`, and
`CdgPrinter`, starts the Go API on `127.0.0.1:8080`, starts Vite, and stops both
services together. **Load example** opens one of eight self-contained samples
from `cpp/examples`. The selector keeps the example name and marks edits.
**Reset example** restores the original sample. **CFG** is selected by default.
Choose **AST** to inspect the syntax tree. Click **Build** or press
<kbd>Ctrl</kbd>/<kbd>⌘</kbd> + <kbd>Enter</kbd> to run the selected analysis.
Click **my-cpp-tools** in the top left to reload the initial workspace.

Drag the divider to resize the source and graph panes. Double-click the
divider to reset to an even split. The divider arrows expand either pane and
restore the previous split. A focused divider responds to the arrow keys to
resize and to <kbd>Enter</kbd> to reset.

Click a graph node to highlight its source range, or place the caret in the
editor to highlight every node whose range contains that position. Synthetic
nodes such as CFG entry and exit can be selected without a source highlight.
Editing or replacing the source clears the old graph and its mapping.

The first result starts fitted to the pane with all functions visible. Rebuilding
the same analysis keeps the current zoom. Double-click a function graph or
choose it in the function selector to show it by itself.
**Fit** fits the current view. Click the graph background or use <kbd>Tab</kbd>
to focus the graph. Press <kbd>F</kbd> to fit the current view or
<kbd>Shift</kbd> + <kbd>F</kbd> to fit all functions. Zoom with <kbd>+</kbd> and
<kbd>−</kbd> around the center of the visible graph. The same keys work with
<kbd>Ctrl</kbd>/<kbd>⌘</kbd> outside the editor and diagnostics.
<kbd>Escape</kbd> clears the selection, then returns to all functions.
Click **?** or press <kbd>?</kbd> to list the shortcuts. Click outside the
help panel or press <kbd>Escape</kbd> to dismiss it.

**Dependencies** shows the CDG over the CFG from the same build. **CDG only**
shows just the control dependency edges. Use <kbd>D</kbd> or
<kbd>Shift</kbd> + <kbd>D</kbd> while the graph has focus to switch these views.
Click a CFG branch arrow to show its dependents, or click a dependent node to
show its controllers and highlight its source range when available.
Click the background to clear the selection and restore all
dependencies in the current view. In the overlay, a dependence and its
originating CFG branch share an arrow when they connect the same nodes.
Other CFG arrows are dimmed while dependencies are shown. A
CDG label such as `false` gives the outcome of the controlling branch. Hover
over the arrow or its label for the controlling expression and outcome.
Dashed amber arrows show exceptional execution. Dotted purple arrows show
dependencies on exceptional outcomes. A shared exceptional arrow combines the
purple color with the CFG dash pattern.

Configuration is environment-based. See [`.env.example`](.env.example) for all
supported local settings; it contains no secrets. `HTTP_ADDRESS` accepts only
`localhost` or a numeric loopback address with a numeric port; startup rejects
wildcard, LAN, and public bindings.

## Build and test

The following commands configure and build all C++ libraries, tools, and tests:

```bash
cmake -S cpp -B cpp/build -DCMAKE_BUILD_TYPE=Debug
cmake --build cpp/build --parallel
```

If CMake cannot discover LLVM and Clang, provide their package directories:

```bash
cmake -S cpp -B cpp/build -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_COMPILER=clang++-22 \
  -DLLVM_DIR=/usr/lib/llvm-22/lib/cmake/llvm \
  -DClang_DIR=/usr/lib/llvm-22/lib/cmake/clang
```

Run the native test suite and quality checks with:

```bash
ctest --test-dir cpp/build --output-on-failure
cmake --build cpp/build --target format-check
cmake --build cpp/build --target tidy
./scripts/cpp-coverage.sh
```

The test suite is labeled by evidence layer. For a focused run, use `-L
contract`, `-L golden`, `-L negative`, or `-L architecture` with CTest. The
unfiltered run remains the merge gate.

To build only deployable native artifacts without tests, configure a separate
release directory:

```bash
cmake -S cpp -B cpp/build-release \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF
cmake --build cpp/build-release --parallel
```

Run `AstPrinter` directly with a source file followed by Clang arguments:

```bash
./cpp/build/src/tools/AstPrinter/AstPrinter \
  cpp/examples/control_flow.cpp -- -std=c++20
```

Run the native CFG stage in the same way:

```bash
./cpp/build/src/tools/CfgPrinter/CfgPrinter \
  cpp/examples/loops.cpp -- -std=c++20
```

Run the native CDG stage in the same way:

```bash
./cpp/build/src/tools/CdgPrinter/CdgPrinter \
  cpp/examples/branches.cpp -- -std=c++20
```

Golden tests never modify their expected output. After an intentional graph or
presentation change, inspect the failing diff and explicitly update the
affected goldens with:

```bash
cmake --build cpp/build --target update-ast-goldens
git diff -- cpp/tests/golden/ast

cmake --build cpp/build --target update-cfg-goldens
git diff -- cpp/tests/golden/cfg

cmake --build cpp/build --target update-cdg-goldens
git diff -- cpp/tests/golden/cdg
```

For the complete monorepo, `make bootstrap` configures CMake and installs
Go, web, and Playwright dependencies. `make check` runs the component quality
checks and repository hygiene. `make e2e` runs the native API integration
tests and the Playwright browser-to-native checks.

## API

`POST /api/v1/ast`, `POST /api/v1/cfg`, and `POST /api/v1/cdg` accept the same
JSON object:

```json
{
  "code": "int main() { return 42; }"
}
```

Send requests with `Content-Type: application/json`. The v1 API still accepts
an absent content type for compatibility with the original AST client, but
rejects an explicitly non-JSON media type.

A successful response contains the requested DOT graph:

```json
{
  "dot": "digraph CFG { ... }"
}
```

Each DOT node has a stable `id` within the result. Where the native analysis
has a source range, `source_range="begin:end"` gives half-open UTF-8 byte
offsets into the submitted source.

Errors use a stable envelope and may include sanitized compiler diagnostics:

```json
{
  "error": {
    "code": "invalid_source",
    "message": "source code could not be parsed",
    "diagnostics": "input.cpp:1:1: error: ..."
  }
}
```

AST, CFG, and CDG share limits of 256 KiB for source, 8 MiB for DOT output,
and 64 KiB for captured diagnostics. The runner defaults to a 5-second
timeout and two concurrent native analyses. It exposes compiler diagnostics
only when a native tool explicitly reports invalid source. Internal analysis
failures use a generic error. `GET /healthz` is the local health endpoint.

## Developer commands

| Command          | Purpose                                                                  |
| ---------------- | ------------------------------------------------------------------------ |
| `make bootstrap` | Configure C++, download Go modules, install web and browser dependencies |
| `make format`    | Apply Go, C++, and web formatters                                        |
| `make lint`      | Run Go vet, clang-tidy, ESLint, and TypeScript checks                    |
| `make test`      | Run Go race tests, CTest, and web unit tests                             |
| `make coverage`  | Enforce Go, C++, and web coverage thresholds                             |
| `make e2e`       | Exercise all native API routes and AST/CFG/CDG browser pipelines          |
| `make check`     | Check formatting, lint, builds, coverage, and repository hygiene         |
| `make dev`       | Start the local development stack with process cleanup                   |

Coverage gates start at 70% for Go, 60% lines for project-owned C++, and 70%
lines/functions plus 60% branches for selected web production code.

## Continuous integration

Pull requests and pushes to `main` run the same repository gates in GitHub
Actions:

- repository hygiene and generated-file checks;
- Go formatting, vet, race tests, and coverage;
- C++ formatting, clang-tidy, build, CTest, and LLVM source coverage;
- mandatory Go-to-native integration tests for AST, CFG, and CDG endpoints;
- web formatting, lint, type checking, unit coverage, and production build;
- a full Playwright end-to-end test after component jobs pass;
- CodeQL, secret scanning, Go vulnerability checks, and npm audit.

The C++ CI job uses Clang 22, so its golden tests match the documented reference
toolchain. Workflow actions are pinned to immutable commit hashes and run with
read-only repository permissions unless a security upload requires more.

## Security model

Submitted code is parsed, never compiled into an executable or run. The backend
uses a private temporary directory, a minimal child environment, bounded output,
a timeout, and bounded concurrency. These controls reduce accidental resource
use but are not a security sandbox. Do not run the service outside a trusted
local development environment.

## Alpha 2 limits

- The web editor and API submit one C++20 translation unit at a time.
  The request carries only source text. Project headers and additional compiler
  flags require running the native CLI with the appropriate build settings.
- Graphs cover collected function definitions in the main file. AST shows
  function syntax, CFG models possible flow within each function, and CDG
  derives control dependence from that CFG. Call graphs, interprocedural
  flow, data flow, and runtime values are outside this model.
- CFG actions carry typed inputs and results. The graph resolves direct jumps
  onto execution edges and shows separate range, begin, end, comparison,
  binding, and increment operations for range-based loops.
- Coroutine protocol steps and exception paths are conservative. Exceptions
  escaping a known nonthrowing function reach a `std::terminate` terminal.
  Implicit destruction, temporary cleanup, exact exception type matching,
  and source regeneration are outside the CFG model.
- Source highlighting requires a valid byte range in the submitted source.
  Macro ranges use expansion locations. Synthetic nodes and nodes without a
  valid range in the main file can appear without any editor highlight.
- Run the service on loopback for trusted local use. See the security model above.

See the [coverage matrix](#c-ast-construct-coverage) and
[analysis guarantees](docs/analysis-support.md) for construct-level detail.

Contributor automation should read the project constraints in
[AGENTS.md](AGENTS.md) before changing analysis logic.

## C++ AST construct coverage

This matrix covers every Clang declaration, statement, and expression that can
be encountered while traversing a collected function. **Supported** means the
project has a dedicated representation or lowering. **Shadowed** means the
construct is preserved through a generic project node, an atomic CFG operation,
or another documented high-level abstraction. **Not supported** means the
layer does not currently represent that information. The exact Clang class name
is retained as diagnostic metadata even when its project representation is
shadowed.

| C++ / Clang AST construct | Project AST | CFG | CDG |
| --- | --- | --- | --- |
| Function definitions: free functions, methods and operators | **Supported** — `FunctionDeclaration` | **Supported** — function entry, body and exit | **Supported natively** — derived from the documented CFG representation |
| Constructors and destructors | **Supported** — `FunctionDeclaration` with function category | **Supported** — initializers, body and function-try-block rules | **Supported natively** — derived from the documented CFG representation |
| Primary function templates and explicit specializations | **Supported** — collected `FunctionDeclaration` | **Supported** — concrete or dependent control flow | **Supported natively** — derived from the documented CFG representation |
| Explicitly defaulted or deleted functions | **Supported** — collected `FunctionDeclaration` | **Supported** — valid empty function CFG | **Supported natively** — derived from the documented CFG representation |
| Function parameters (`ParmVarDecl`) | **Supported** — `ParameterDeclaration` | **Shadowed** — descriptive, not executable | **Supported natively** — derived from the documented CFG representation |
| Local variables (`VarDecl`) | **Supported** — `VariableDeclaration` | **Supported** — initializer before declaration operation | **Supported natively** — derived from the documented CFG representation |
| Fields (`FieldDecl`) | **Supported** — `FieldDeclaration` | **Shadowed** — descriptive unless used by an expression | **Supported natively** — derived from the documented CFG representation |
| Records and local classes (`RecordDecl`) | **Supported** — `RecordDeclaration` | **Shadowed** — declaration is atomic; methods have separate CFGs | **Supported natively** — derived from the documented CFG representation |
| Structured bindings | **Supported** — decomposition declaration with ordered binding metadata | **Supported** — named and typed component bindings; tuple dispatch is abstracted | **Supported natively** — derived from the documented CFG representation |
| Other traversed declarations: enums, aliases, using declarations, access declarations and static assertions | **Shadowed** — `OtherDeclaration` with concrete Clang kind | **Shadowed** — atomic or descriptive operation | **Supported natively** — derived from the documented CFG representation |
| Compound statements and declaration statements | **Supported** — `CompoundStatement`, `DeclarationStatement` | **Supported** — ordered child sequence | **Supported natively** — derived from the documented CFG representation |
| Runtime `if` | **Supported** — `IfStatement` with semantic edge roles | **Supported** — true and false branches | **Supported natively** — derived from the documented CFG representation |
| `if constexpr` | **Supported** — `ConstexprIfStatement` with selection metadata | **Supported** — selected branch or both dependent branches | **Supported natively** — derived from the documented CFG representation |
| `switch` | **Supported** — `SwitchStatement` | **Supported** — case, default and fallthrough flow | **Supported natively** — derived from the documented CFG representation |
| `case`, GNU case range and `default` | **Supported** — `CaseStatement`, `DefaultStatement` | **Supported** — labeled branch targets | **Supported natively** — derived from the documented CFG representation |
| Classic `for` | **Supported** — `ForStatement` | **Supported** — initializer, condition, increment, body, break and continue | **Supported natively** — derived from the documented CFG representation |
| Range-based `for` | **Supported** — `RangeForStatement` | **Supported** — explicit iterator operations, bounds or lookup, and exception outcomes | **Supported natively** — derived from the documented CFG representation |
| `while` and `do` / `while` | **Supported** — `WhileStatement`, `DoStatement` | **Supported** — loop condition, back edge, break and continue | **Supported natively** — derived from the documented CFG representation |
| `return` | **Supported** — `ReturnStatement` | **Supported** — value evaluation followed by transfer to exit | **Supported natively** — derived from the documented CFG representation |
| `break` and `continue` | **Supported** — `BreakStatement`, `ContinueStatement` | **Supported** — resolved loop or switch transfer | **Supported natively** — derived from the documented CFG representation |
| Direct `goto` and source labels | **Supported** — `GotoStatement`, `LabelStatement` | **Supported** — resolved target and unreachable regions | **Supported natively** — derived from the documented CFG representation |
| GNU indirect goto and address-of-label | **Supported** — `IndirectGotoStatement`, `AddressOfLabelExpression` | **Supported** — explicit possible-target branches | **Supported natively** — derived from the documented CFG representation |
| C++ `try`, typed `catch` and catch-all | **Supported** — `TryStatement`, `CatchStatement` | **Supported** — handler dispatch and function-try semantics | **Supported natively** — derived from the documented CFG representation |
| `throw` and rethrow | **Supported** — `ThrowExpression` | **Supported** — exceptional transfer through handler dispatch, to exit, or to a non-returning terminal | **Supported natively** — derived from the documented CFG representation |
| Ordinary inline assembly | **Supported** — `AsmStatement` | **Shadowed** — atomic operation | **Supported natively** — derived from the documented CFG representation |
| `asm goto` | **Supported** — `AsmStatement` with target metadata | **Supported** — label branches and fallthrough | **Supported natively** — derived from the documented CFG representation |
| Coroutine body | **Supported** — `CoroutineBodyStatement` | **Shadowed** — high-level coroutine body, not generated state machine | **Supported natively** — derived from the documented CFG representation |
| `co_return` | **Supported** — `CoReturnStatement` | **Supported** — value evaluation and transfer to exit | **Supported natively** — derived from the documented CFG representation |
| `co_await` and `co_yield` | **Supported** — `CoAwaitExpression`, `CoYieldExpression` | **Shadowed** — high-level ready, suspend and resume flow | **Supported natively** — derived from the documented CFG representation |
| Other traversed non-expression statements | **Shadowed** — `OtherStatement` with concrete Clang kind | **Shadowed** — transparent child flow or atomic operation | **Supported natively** — derived from the documented CFG representation |
| Lambda expressions and captures | **Supported** — `LambdaExpression`; body retained in enclosing AST | **Supported** — captures execute; lambda body is opaque in enclosing CFG | **Supported natively** — derived from the documented CFG representation |
| Function, member and overloaded-operator calls | **Supported** — `CallExpression` | **Shadowed** — atomic intraprocedural call with conservative exceptional flow | **Supported natively** — derived from the documented CFG representation |
| Built-in binary operators, including assignment, comma, `&&` and `||` | **Supported** — `BinaryExpression` | **Supported** — sequencing and short-circuit flow where required | **Supported natively** — derived from the documented CFG representation |
| Built-in unary operators | **Supported** — `UnaryExpression` | **Supported** for `!`; otherwise **Shadowed** as an atomic expression | **Supported natively** — derived from the documented CFG representation |
| Conditional expressions (`?:` and GNU omitted-middle form) | **Supported** — `ConditionalExpression` | **Supported** — conditional value flow | **Supported natively** — derived from the documented CFG representation |
| GNU `__builtin_choose_expr` | **Supported** — `CompileTimeConditionalExpression` | **Supported** — selected or dependent branch flow | **Supported natively** — derived from the documented CFG representation |
| Declaration references and member access | **Supported** — `DeclarationReferenceExpression`, `MemberExpression` | **Shadowed** — atomic value operations | **Supported natively** — derived from the documented CFG representation |
| Explicit and implicit casts | **Supported** — `CastExpression` | **Shadowed** — atomic or transparent around control-relevant children | **Supported natively** — derived from the documented CFG representation |
| Integer, floating, character, string, Boolean and null-pointer literals | **Supported** — `LiteralExpression` | **Shadowed** — atomic values | **Supported natively** — derived from the documented CFG representation |
| Construction, `new`, `delete`, `this`, subscripting, initializer lists, `sizeof`, `noexcept`, `typeid`, `requires`, pack and trait expressions | **Shadowed** — `OtherExpression` with concrete Clang kind and semantic metadata | **Shadowed** — atomic or transparent; unevaluated children do not execute | **Supported natively** — derived from the documented CFG representation |
| Any other traversed Clang expression | **Shadowed** — `OtherExpression` with concrete Clang kind | **Shadowed** — atomic operation or preserved child control flow | **Supported natively** — derived from the documented CFG representation |
| Implicit expressions | **Supported** — retained under their explicit or fallback expression kind | **Supported / Shadowed** according to their project kind | **Supported natively** — derived from the documented CFG representation |
| Implicit declarations | **Not supported** as nodes; relevant descendants are still traversed | Not applicable | Not applicable — no function CFG node exists |
| Declarations without definitions | **Not supported** as function graphs | Not applicable | Not applicable — no function CFG node exists |
| Header-only definitions, implicit template instantiations and duplicate function identities | **Not supported** as separately collected function graphs | Not applicable | Not applicable — no function CFG node exists |
| Lambda call operators as separate functions | **Not supported** as separate graphs; lambda body stays in its enclosing AST | Not applicable | Not applicable — no function CFG node exists |
| Translation-unit structure outside collected function definitions | **Not supported** | Not applicable | Not applicable — no function CFG node exists |
| Types, template arguments and complete template structure as independent nodes | **Not supported**; selected type text and template semantics may be metadata | Not applicable | Not applicable — no function CFG node exists |
| Attributes, comments and preprocessor directives as independent nodes | **Not supported**; selected attributes such as `noreturn` may become metadata | Not applicable | Not applicable — no function CFG node exists |
| Name lookup, overload sets and symbol-reference edges | **Not supported** | Not applicable | Not applicable — no function CFG node exists |

Support must not disappear downstream: every valid `FunctionAstGraph` produces
a `FunctionCfgGraph`, and every valid `FunctionCfgGraph` produces a
`FunctionCdgGraph`. A downstream graph may omit syntax irrelevant to its
analysis, but it must not reject an otherwise valid upstream graph. Invalid
source code and malformed internal graphs are negative inputs rather than
coverage categories.

## License

Licensed under the [Apache License 2.0](LICENSE).
