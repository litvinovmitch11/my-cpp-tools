# CDG model and semantics

The native CDG stage transforms each project-owned `FunctionCfgGraph` into a
project-owned `FunctionCdgGraph`. It does not use `clang::CFG`, LLVM analysis
passes, compiler control-dependence output, or a third-party graph builder.

`CdgPrinter` and the HTTP API provide the two edge sets in DOT. The browser
lays them out on a shared set of node positions.

## Function and node coverage

Every valid `FunctionCfgGraph` produces a `FunctionCdgGraph`. Construction does
not reject a CFG because it contains unreachable code, exceptional flow,
indirect branches, assembly branches, no-return operations, or paths that may
execute forever.

The CDG contains exactly one node for every CFG node, in CFG insertion order.
Each node owns:

- its `CfgNodeId` origin;
- a CDG kind mapped from the CFG kind;
- the CFG display label and optional source range;
- whether the CFG node is reachable from the function entry.

The kind mapping is:

| CFG kind | CDG kind |
| --- | --- |
| `Entry` | `Entry` |
| `Exit` | `Exit` |
| `Operation` | `Operation` |
| `Condition` | `Predicate` |
| `Transfer` | `Transfer` |
| `Anchor` | `Anchor` |
| `NoReturn` | `NoReturn`, including modeled `std::terminate` terminals |

Post-dominators and control dependence use the completed CFG after
continuations and direct jumps have been resolved. Jump annotations and
branch value writes remain available through the controlling CFG edge.
A CFG branch marked `true / continue` still gives a `true` control dependence.

The CDG root is the node originating from the CFG entry. Unreachable CFG nodes
remain in the CDG with `ReachableFromEntry == false`; control dependence inside
an unreachable component is still computed from that component's structure.

## Strong post-dominance

The implementation uses strong, termination-sensitive post-dominance. A CFG
node `D` post-dominates a node `N` when every maximal path beginning at `N`
visits `D`. A maximal path may be:

- a finite path ending at the function exit;
- a finite path ending at another terminal node, such as a no-return
  operation;
- an infinite path through a cycle.

Post-dominance is reflexive. A terminal node therefore post-dominates itself,
but the ordinary function exit does not post-dominate a branch that can instead
reach a no-return terminal or execute forever.

The relation is computed directly as a least fixed point of mandatory
reachability. No synthetic edge connects no-return or non-terminating regions
to the function exit. This avoids claiming termination that the CFG does not
guarantee.

`PostDominatorRelation` also reports two separate existential properties:

- `canReachFunctionExit(N)` is true when at least one path from `N` reaches the
  CFG exit;
- `mayDiverge(N)` is true when at least one infinite CFG path begins at `N`.

These properties document termination behavior but do not change the
post-dominator relation. `immediatePostDominator(N)` is returned only when the
closest strict post-dominator is unique. It may be absent for terminal nodes
and non-terminating regions.

These properties are relative to the CFG. A cyclic array range-for may have
an infinite path in the abstract graph even when the concrete array has a
fixed number of elements.

## Control dependence

For each CFG edge `A -> S`, the builder first ignores the edge when `S`
post-dominates `A`; such an edge does not represent a control choice. Otherwise
a CFG node `X` is control-dependent on that edge when:

1. `X` post-dominates `S`; and
2. `X` is `A`, or `X` does not post-dominate `A`.

The CDG then contains an edge from the CDG node for `A` to the CDG node for
`X`. Loop predicates may therefore have a self-dependence edge: taking the loop
branch controls whether the predicate executes again.

There is one CDG edge for each controlling CFG edge and dependent node. The CDG
edge retains:

- the originating `CfgEdgeId`;
- the complete `CfgEdgeKind`, including true, false, case, default, exception,
  indirect, assembly, fallthrough, suspend, and resume edges;
- the optional CFG edge label;
- whether the dependency is ordinary or exceptional control.

An infeasible Boolean outcome omitted from the CFG contributes no control
dependence. A test with a single successor introduces no control choice.
Potentially throwing operations can act as controllers because normal and
exceptional successors are alternative control outcomes. Indirect goto and
`asm goto` targets are handled the same way as structured branches.

For example, in `branches.cpp`, the node that reads `Ready` in
`Ready ? Right : Left` has `false` dependencies from the earlier test of
`Ready` and from `Right == 0`. Either false outcome bypasses the early
`return Left` along its own CFG branch. In particular, the comparison
`Right == 0` is reached only after the earlier `Ready` test succeeds and
`Left < Right` fails. Each edge label describes its own controlling outcome.

## Determinism and complexity

Nodes follow CFG node order. Control-dependence edges follow CFG edge order and
then dependent CFG node order. Results are deterministic for the same CFG.

For a CFG with `V` nodes and `E` edges, mandatory reachability is computed once
per candidate post-dominator in `O(V * (V + E))` time and `O(V^2)` relation
storage. CDG construction then checks each CFG edge against every CFG node in
`O(E * V)` time. This deliberately favors a small, auditable implementation;
an individual immediate-post-dominator lookup is `O(V^2)` and is not needed by
CDG construction. The API can later preserve the same semantics behind a more
compact relation representation if profiling proves it necessary.

## Product integration

`CdgPrinter` and `POST /api/v1/cdg` return one deterministic DOT graph with a
shared set of nodes, execution edges, and control-dependence edges. Each
dependence edge identifies its originating CFG branch with `cfgbranch` and
shows that branch's label or kind. The `sharedcfg` attribute marks dependencies
whose endpoints match their originating branch. Dashed amber edges show
exceptional execution in the CFG. Dotted purple arrows show control
dependencies on exceptional outcomes. An explicit throw with a single
resolved successor contributes an execution edge. That successor
post-dominates the throw, so the transition yields no CDG edge. Nodes with
source ranges inherit them from the CFG.

The browser requests the layered result when building in CFG mode. The
browser worker computes the layout using only CFG edges, then routes
control dependencies at the fixed node positions. A CFG build starts with
only execution edges visible. **Dependencies** shows the control dependence
layer on the same sanitized SVG. Click **CDG only** or press `Shift+D` in
the graph viewport to switch between the CDG-only view and the overlay.
Selecting a CFG branch arrow in the overlay shows its dependents. Selecting
a dependent node shows its controllers and highlights its source range
when available. Clearing the selection restores every dependence in the
current function view.

In the overlay, a dependency that connects the endpoints of its own
controlling CFG branch shares that branch's arrow and label. A shared
exceptional arrow uses the dependence color and the CFG dash pattern. Its
tooltip identifies both roles. Dependencies to other nodes use their own
arrows, and the remaining CFG edges are dimmed while dependencies are visible.
A focused function without visible dependencies keeps its execution edges at
full opacity. Switching layers preserves the function view and node positions.
