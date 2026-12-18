# Architecture

`my-cpp-tools` turns C++ source code into visual program-analysis graphs. The
project is deliberately split into parsing and analysis, service orchestration,
and browser presentation so each concern can evolve and be tested separately.

## System overview

The browser offers separate builds for AST, CFG, and CDG, with CFG
selected by default. The [CDG contract](cdg-model.md) specifies the branch
hierarchy.

```text
Browser AST -> POST /api/v1/ast -> AstPrinter -> AST DOT
Browser CFG -> POST /api/v1/cfg -> CfgPrinter -> CFG DOT
Browser CDG -> POST /api/v1/cdg -> CdgPrinter -> CDG DOT

DOT -> Graphviz Web Worker -> sanitized interactive SVG
```

The CDG route uses all three native analysis stages.

```text
POST /api/v1/cdg
    -> shared bounded native runner
    -> Clang AST
    -> project-owned function AST
    -> project-owned CFG
    -> project-owned CDG
    -> DOT
```

## Component responsibilities

### Native C++

The C++ component adapts Clang's parser output into owning project models and
contains all static-analysis semantics. `AstPrinter` writes an AST graph.
`CfgPrinter` transforms the same AST model into a CFG, and `CdgPrinter`
writes the function's CDG.

Clang supplies syntax, source locations, and semantic facts. It does not supply
the project's CFG. The implementation does not use `clang::CFG`, LLVM analysis
passes, or third-party CFG/CDG builders.

### Go backend

The backend exposes separate versioned AST, CFG, and CDG routes, validates requests,
manages one shared bounded pool of native processes, and maps failures to safe
errors. The standalone CFG route runs `CfgPrinter` and returns execution edges.
The backend invokes native tools for syntax and graph analysis. Native exit
codes distinguish rejected source from internal analysis failures.

### Web client

The browser provides the editor, analysis selection, and graph interaction.
The example selector loads a curated set of self-contained `.cpp` files
directly from the native example corpus. Loading a file replaces the editor
text. A build starts on explicit user action.

Graphviz runs in a Web Worker. The worker renders the native DOT and returns
the SVG, node IDs, and source ranges. The
client sanitizes the SVG before display and uses the supplied IDs to bind
interactions. It converts UTF-8 byte offsets to Monaco's UTF-16 coordinates
using the source snapshot submitted for analysis. Edits abort the current
HTTP request and invalidate any graph or pending layout for that snapshot.

The graph pane starts fitted to all functions. CDG DOT specifies a
top-aligned row of functions in source order and sets tree levels within
each function. The user can focus a single function in any graph.

## Native module layout

| Module | Purpose |
| --- | --- |
| `graph` | Generic directed storage and strongly typed node and edge IDs |
| `source` | Function identity and source byte ranges |
| `ast` | Owning function AST and its invariants |
| `cfg` | Owning CFG and the AST-to-CFG transformation |
| `cdg` | Owning branch hierarchy and loop repetition derived from the CFG |
| `dot` | DOT syntax and escaping |
| `presentation` | Graph colors, shapes, labels, and serialization |
| `clang_ast` | The only adapter from compiler objects to project AST values |

The analysis direction is one way:

```text
graph/source -> ast -> cfg -> cdg
```

The graph models do not depend on presentation, command-line tools, Go, or the
browser. Clang and LLVM types stay inside the adapter and native tool entry
points; completed AST, CFG, and CDG objects own ordinary project values.

## Graph and ownership design

`DirectedGraph` is reusable storage. AST, CFG, and CDG use it with different node and
edge payloads, but they are not subclasses of one another: they describe
different domains and have different invariants.

`FunctionAstGraph`, `FunctionCfgGraph`, and `FunctionCdgGraph` combine function
information with a validated graph. Builders transform one owning model into
another. A failed collection does not publish partial results.

DOT generation is a separate presentation step. `GraphDotSerializer` chooses
the visible graph policy, while the low-level writer is responsible only for
valid syntax and escaping. This keeps visualization choices out of analysis
algorithms.

## Supported analysis

The function AST includes user-written definitions from the main source file,
including functions, methods, constructors, destructors, operators, templates,
and explicit specializations. It keeps statements and expressions, owns source
ranges and semantic metadata, and isolates nested function bodies. The exact
selection rules, node kinds, edge roles, examples, and known gaps are described
in [AST graph model and coverage](ast-model.md).

The CFG handles ordinary sequencing, branches, all loop forms, switch and
fallthrough, short-circuit expressions, direct and indirect goto, exceptions,
constructor initializers, coroutines, inline assembly, unreachable code, and
compile-time branch selection. Syntax without specialized control behavior is
kept as an atomic operation rather than rejected. See
[CFG graph model and coverage](cfg-model.md) for the complete contract and its
deliberate abstractions.

The CDG is a function-rooted hierarchy of explicit branches. The
native CFG construction supplies branch ownership and source provenance
to the CDG builder. See [CDG branch hierarchy](cdg-model.md).

## Deliberate limits

- Analysis is function-local and intraprocedural. Each web request supplies
  one source file and uses C++20 parser flags.
- The source-oriented CFG abstracts object cleanup, exception type matching,
  and compiler coroutine lowering.
- Exact golden graph shape targets the documented Clang major version.
- Native parsing has time and output bounds but is not an OS sandbox, so the
  service remains local-only.

Build, test, and local-run instructions are in the [README](../README.md).
