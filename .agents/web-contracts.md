# Web contracts

## Responsibility boundary

The browser owns source editing, analysis selection, HTTP requests, Graphviz
layout, sanitized SVG display, interaction, and accessibility. It does not
parse DOT, infer analysis semantics from labels or shapes, or reproduce
native analysis rules.

The browser's analysis routes are a closed project-owned set (`ast`, `cfg`,
and `cdg`). CFG is the default build view. Each kind maps to its explicit
versioned API route. Request paths come from that fixed mapping.

## Selection and request lifecycle

- The user explicitly starts a build for the selected analysis.
- Changing the selected kind does not automatically run analysis.
- Changing the selected kind clears the previous result and error so a graph
  is never displayed under the wrong analysis label.
- Analysis selection is disabled while a request or layout is active.
- Starting a new request aborts the previous request and invalidates its
  result. Unmounting the application aborts any active request.
- An HTTP response or Worker response belonging to an older request or render
  must never replace the current result.
- AST, CFG, and CDG share one request/error implementation because their backend
  envelopes are identical. Kind-specific UI wording may differ.

## Rendering and trust boundary

DOT returned by the backend and SVG returned by Graphviz are untrusted data.
Graphviz layout remains inside a Web Worker. Every SVG is sanitized before it
is inserted into the DOM. Do not add main-thread layout, unsanitized previews,
manual DOT parsing, or DOM behavior derived from native node labels.

The generic graph view receives only a layout result and presentation text. It
does not receive an analysis kind and does not branch on analysis semantics.
Native presentation owns graph labels, colors, shapes, and layout constraints.
Each analysis request produces one SVG. CDG structural edges set hierarchy
levels. Repetition edges have no effect on ranks. When rendering a new
result, bind its source nodes and reset function focus. A source edit
invalidates the current result.

## Interaction and accessibility

- Analysis selection uses native radio semantics with an accessible group
  label.
- The build button, pane title, progress messages, and empty state identify the
  selected analysis kind.
- `Ctrl`/`Command` + `Enter` builds the selected kind when the application is
  ready.
- Double-clicking a function region focuses that graph without removing other
  functions from the sanitized SVG. `Escape` and Fit restore the complete
  view. The function selector remains the keyboard-accessible equivalent.
- Existing keyboard editing, zoom, fit, focus, status announcements, and
  accessible labels remain available for all graph kinds.
- Worker initialization failure remains recoverable without reloading the
  page.

## Evidence

Unit tests cover all endpoint mappings, structured errors, cancellation,
cross-kind stale-response protection, selection behavior, dynamic labels, and
Worker lifecycle state. Browser E2E uses the real AST, CFG, and CDG native tools and
checks successful rendering plus compiler diagnostics.
