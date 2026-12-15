# Sub-leases: budgets on functions, refusal as a value

Status: **proposed (2026-12-15); not implemented**. This page records the
design before any code changes, in the same way `REPRESENTATION.md` did.
Nothing below is language today. The first slice is defined at the end, with
the gates that must prove it. If the slice cannot prove its premise in CI,
the idea is recorded in `DEFECTS.md` as rejected, not softened.

## Context

Orbit already declares resource budgets in source, on routes:

```orbit
route GET "/heavy" budget time 5ms mem 4mb db 8 { ... }
```

The declared budget caps the request lease. The composition rule is
tighter-only: a declared `mem` lowers the arena limit, a declared `db`
lowers the DB limit, and admission pressure can still tighten further
(`docs/LANGUAGE_REFERENCE.md`, `docs/ADMISSION.md`). The ledger records
declared against consumed per route and counts a breach when a request
exceeds its declaration. A breach is counted after the request finishes.

Two limits follow from budgets living only on routes:

- A helper function has no declared ceiling. One expensive helper can
  consume the whole route budget, and the ledger can name only the route.
- Exceeding `mem` ends the whole request with a 503. The generated code
  catches the failure at the request boundary with `setjmp`, because a
  `setjmp` inside a shared helper returns garbage (`docs/ADMISSION.md`).
  There is no fallback. A program cannot try an expensive query and then
  answer with a cheap one when the expensive one refuses.

The runtime already holds the pieces a finer mechanism needs. The arena
has checkpoint and rewind (`runtime/arena_checkpoint.c`), and a child
arena can be promoted into its parent. Nothing in the generated server
path calls checkpoint or rewind today. The request path resets the whole
arena per request (`docs/internals/ARENA.md`).

## Proposal

Extend `budget` from routes to functions. A budgeted function runs under
a child lease, called a sub-lease here:

- Effective limits are the minimum of three values: what the parent lease
  has left, what the function declared, and what admission allows. This is
  the same tighter-only rule routes use today, applied one level down.
- On entry, the backend checkpoints the arena and snapshots the counters
  the lease charges (arena bytes, DB operations, deadline state, and the
  string pool, which lives outside the arena).
- If a charge exceeds the child cap, control unwinds to the call site.
  The arena rewinds to the checkpoint, the counters restore, the lease
  pops, and the caller receives an ordinary `err(...)`. The caller handles
  it with `try`/`catch`, the same mechanism every other failure uses.
- On success nothing rewinds. The child's retained allocations stay in the
  parent arena, and its consumption charges upward to the parent lease.
- The ledger counts refusals at the call that spent, beside the existing
  per-route breach count. Attribution becomes per function.

```orbit
fn topNotes(author: string) budget mem 64kb db 1 -> result {
    val rows: result = ok(Note.where("author_id = ?", author))
    return rows
}

route GET "/posts" budget time 5ms mem 4mb db 8 {
    val body: string = try topNotes(req.query("author")) catch e {
        return ok 200 "[]"
    }
    return ok 200 body
}
```

The expensive call can now fail without killing the request. The cheap
fallback is a normal branch a reader can see.

## Limits, stated plainly

- The static check is ceiling containment, not a consumption guarantee.
  A callee whose declared ceiling exceeds its caller's ceiling is a
  compile error. Two sequential calls, or a call in a loop, still add up
  under the parent lease. The parent lease stays authoritative.
- Time is cooperative. The deadline is checked at allocation, DB and
  response points (`docs/ADMISSION.md`). A pure CPU loop overruns until
  the next charge point. This proposal does not claim preemption.
- Rollback reclaims memory and counters only. It never undoes a database
  write. The first slice therefore rejects mutating model calls
  (`create`, `update`, `delete`) inside a budgeted function at compile
  time.
- A rewind that crosses an arena segment boundary is already refused by
  the checkpoint API. That case escalates to today's request-boundary
  503. It does not leak silently.

## What this replaces, and what it does not

Rust made ownership its signature mechanism: a property of values,
checked before the program runs, that removes a class of bugs. Orbit has
no ownership or lifetime syntax, and the arena design rejects compile-time
lifetime annotations on purpose (`docs/internals/ARENA.md`). Values are
one machine word with no tag (`docs/ARCHITECTURE.md`), and `unknown` is
accepted where the checker has no type. Epoch annotations on values
(`string @request` against `string @live`) are the direct ownership
analogue, and the arena already thinks in epochs. Enforcement needs escape
analysis over that value model. That is a multi-phase research programme,
not one slice, and claiming it earlier would break this repository's rule
that claims carry measurements.

Sub-leases take the other unusual asset Orbit already has: a budget
declared in source and enforced by a lease the ledger audits. The
proposal turns that route annotation into a language-wide mechanism.
Refusal becomes a value the caller can handle, instead of a request
death counted after the fact. That is the class of failure this design
removes, and it is checkable in CI with named gates.

Two smaller candidates were considered and ranked below this one:

- Typed model rows. `Note.where(...)` would return `list<Note>` instead
  of a JSON string, with field access checked. This removes a real class
  of runtime JSON errors and reuses the schema sema and DDL codegen
  already know. It is feature completion, not a signature mechanism, and
  two row representations would coexist during migration.
- A fixed-point build manifest. `orbit build` would embed source and
  canonical hashes, served at a reserved endpoint and recomputable by
  `doctor`. The claim is weaker than it looks: binary bytes are
  toolchain-specific, so the manifest can cover generated C and IR only.
  It is packaging, not a mechanism a programmer writes.

## Cost, by phase

- Parser and AST: reuse the route budget triple parser for function
  declarations. The function node gains the same budget fields the route
  node carries.
- Semantic analysis: validate kinds, units, duplicates and zero values
  exactly as routes do. Add the ceiling comparison between caller and
  callee.
- IR: `IRFunction` already carries route budget fields and the emitter
  already writes them to IR JSON when present. Function budgets add the
  same fields for plain functions.
- Builder: copy the budget from AST to IR, as routes do today.
- C backend: wrap each budgeted call in a generated wrapper frame that
  pushes the lease, checkpoints the arena and holds the `jmp_buf`. One
  buffer per budgeted call frame, never one in a shared helper. That is
  the documented `setjmp` hazard in `docs/ADMISSION.md`, designed around
  rather than rediscovered.
- Runtime: a bounded lease-frame stack in admission (today there is one
  current lease), the allocation charge consulting the frame stack
  before the request boundary, snapshot and restore of the string pool
  on rewind, and a refusal counter in the ledger beside `breaches`.
- Native backend: parses and stores route budgets today and does not
  enforce them (`docs/LANGUAGE_REFERENCE.md`). Function budgets start
  with the same documented gap. Enforcement there is later work, stated
  as a gap rather than claimed.

## First slice

The smallest end to end proof:

1. `budget` triples on result-returning function declarations only.
   Tighter-only composition. Mutating model calls rejected inside
   budgeted functions.
2. One example service in `examples/`: a budgeted helper allocates past
   its `mem` cap on a crafted request, and the route's `catch` answers a
   cheap 200 fallback.
3. Acceptance, each item able to fail:
   - `negative` cases pin ceiling-over-caller, duplicate kind, zero and
     bad unit with their measured texts.
   - `runtime_c` cases assert child-cap refusal restores the arena
     cursor and leaves the parent lease intact.
   - `suite` runs the fallback program to exit 0, where the same program
     without the sub-lease gets a 503.
   - The live server gate returns 200 on the crafted request, and the
     ledger JSON shows the refusal counted apart from `breaches`.
   - `schema`, `walk`, `counts`, `flags` and `cites` pass over the new
     AST field and this page.
   - The promote lands in one commit (canonical C, refreshed goldens,
     sources and `PUBLISHED_C` together) and `verify_seed` passes.

Non-goals for the slice: native enforcement, time preemption, rollback of
database writes, and any per-function ledger view beyond the new JSON
fields.
