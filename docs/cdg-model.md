# CDG branch hierarchy

The native CDG follows the branch hierarchy illustrated by the Fibonacci
graph in slide 17 of
V. M. Itsykson's *Introduction to Verification and Program Analysis*.

The project-owned CDG groups operations by the branches that contain them.
It is a rooted tree of structural edges with separate loop repetition
edges. Tree edges describe structural ownership. An edge from the function
root means that the node belongs to the function's outer level, even when
an early return can skip the node at runtime.

## Structural edges

Use the function entry as the root. Each program node has one structural
parent. Use the decision of the innermost enclosing branch, or the function
root when there is no enclosing branch. A child's level is one greater than
its parent's level. The root is at level zero.

- A sequence uses the same enclosing branch for each of its elements. A
  compound statement supplies a sequence.
- Build an `if` decision at the surrounding level. Explicit `then` and
  `else` bodies get their own outcome from that decision. The first
  statement after the whole `if` uses the surrounding level again.
- An already resolved single outcome introduces no new level. Build the
  selected body using the surrounding branch context.
- For `while` and `for`, build the first condition check at the surrounding
  level and the body under the true outcome. A `for` initializer is at the
  surrounding level. Its increment belongs to the same outcome as the body.
  Code after the loop uses the surrounding level.
- A range-based `for` places range and iterator setup at the surrounding
  level. The element binding, body, and increment belong to the true outcome.
- A `do while` body enters at the surrounding level because the first
  iteration starts before the condition. The condition also belongs to
  that level.
- The right operand of `&&` or `||` belongs to the outcome that evaluates it.
  The two arms of `?:` belong to their respective selector outcomes.
  For a compound condition used by a statement, its first branching test
  represents the combined decision. When the outcome maps to a single CFG
  branch from that test, the edge carries that branch's provenance and label.
  This also labels a lowered negation using the outcome of the test shown.
  A combined outcome without a corresponding CFG branch has an unlabeled
  structural edge in DOT.
- In a `switch`, a case owns its labeled statement and the following
  sequence up to the next case. Compound blocks, source labels, and attribute
  wrappers carry the case through that sequence. A case nested in an `if` or
  loop owns its labeled statement, and neighboring statements keep their
  enclosing control scope. For stacked labels the innermost label supplies
  the structural outcome. The CFG carries dispatch and fallthrough paths.
  A switch with only a default case keeps the outer level.
- Jumps affect execution flow. The enclosing branch still determines the
  ownership of a jump's target. Compacted jumps keep their CFG edge annotations.
- The `try` body and its exception dispatcher use the surrounding branch.
  When the CFG emits a dispatcher, each `catch` body belongs to its labeled
  handler outcome. Without a dispatcher, handler bodies use the surrounding
  branch. This applies to a known throw routed directly to its handler.
  Edges to dispatchers and uncaught propagation describe execution in the CFG.
  Indirect jumps, assembly branches, and coroutine suspension and resumption
  also keep their execution edges in the CFG.

Record the owning branch while building the CFG from the project AST and
preserve it through CFG compaction. The CDG retains a node for each CFG node
with its source range and reachability. The synthetic exit stays available
for node mapping outside the hierarchy. Root edges have no branch outcome.
When a CFG is supplied without ownership metadata, each program node has
the function root as its parent.

## Loop repetition

A loop condition has a separate self-edge when its test can select the
body and a path from that iteration reaches the test again. The search
stays inside the iteration and follows resolved transfers. A break followed
by reentry through an outer loop does not count as an inner repetition.
Loops without a condition have no test node for a repetition edge. Repetition
edges have no effect on parent assignment or levels.

## Reference graphs

The lecture uses this Fibonacci function.

```cpp
int fib(int n) {
  int a = 0, b = 1, c, i;
  if (n < 2)
    return n;

  for (i = 1; i < n; i++) {
    c = a + b;
    a = b;
    b = c;
  }
  return c;
}
```

The table lists the structural edges for the operations shown on the slide.

| Parent | Children |
| --- | --- |
| `fib(n)` | `a = 0`, `b = 1`, `n < 2`, `i = 1`, `i < n`, `return c` |
| `n < 2`, true | `return n` |
| `i < n`, true | `c = a + b`, `a = b`, `b = c`, `i++` |

There is a repetition edge from `i < n` back to itself. The reference shows
both individual operations and grouped operations. Their structural parent is
the same in either presentation.

The following function bodies have equivalent execution paths. Their
structural parents for `return 0` differ.

| Function body | Parent of `return 1` | Parent of `return 0` |
| --- | --- | --- |
| `if (p) return 1; return 0;` | `p`, true | function root |
| `if (p) return 1; else return 0;` | `p`, true | `p`, false |

For `while (n > 0) { if (stop) return 1; --n; } return 0;`, the function
root owns the loop check and `return 0`. The true outcome of `n > 0` owns
both `stop` and `--n`. The true outcome of `stop` owns `return 1`.
The loop check also has a repetition edge.

## Native output and presentation

`CdgPrinter` and `POST /api/v1/cdg` return standalone CDG DOT. Analysis edges carry
the `structural` or `loop-repetition` role. A structural edge includes CFG
branch provenance when a specific execution edge supplies the outcome.
The function root uses its qualified name, and its synthetic CFG exit is
omitted. Node IDs and source ranges identify corresponding operations in
both analyses.

Structural edges set ranks from top to bottom. Repetition is drawn as a
dashed self-edge. Function clusters run left to right in source order,
aligned at the top. A shared rank and invisible ordering edges between
function roots arrange the row. These layout edges carry no `cdgrole` and
do not express control dependencies.

Select **CDG** and build to open the hierarchy. Native tests assert parents
and repetition before layout. Web tests verify the function row, tree
ranks, and source selection.
