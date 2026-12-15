# Design critique: the language, the repo, and writing Orbit with agents

Status: **proposed audit (2026-12-15)**. This page criticizes the current
design with evidence, then proposes a direction whose centre is not human
ergonomics alone: Orbit should be a language an AI agent can write
*correctly* by construction, because agents are now among its authors.
Nothing here is implemented. Items are proposals with proof obligations,
in the same style as `REPRESENTATION.md` and `SUBLEASES.md`.

Method: read-only inspection of this tree (largest files, the language
reference, the shipped examples) plus the build-cost record in
`BUILD_COST.md`. No code was changed to write this.

## Verdict in one paragraph

Orbit's engineering discipline is ahead of its written language. The gates,
the trusted fixed point, the measurement culture and the plain documentation
voice are professional-grade. The language a programmer touches is not yet:
a flat namespace, readings through `unknown` decoded by assertion,
stringly-typed database and HTTP boundaries, keywords doing several jobs
at once, and shipped examples that teach manual JSON assembly. The repo can
prove a claim about itself faster than the language can prevent a wrong
program. Closing that gap is the work.

## 1. The language as written

### Keywords and statement forms do too many jobs

- `route`, `model`, `fn`, `val`, `var`, `const`, `match`, `try`, `catch`,
  `ok`, `err`, `budget` (routes today, functions in the sub-lease proposal)
  form a small vocabulary, but several words change meaning by position.
  `err 400 "..."` is a statement in one example and a value constructor in
  expressions; `ok 201 payload` ends a route like a return but is spelled
  like a value. `if created { return ok 201 payload }` (bare boolean from
  a database call) sits two lines away from `if found is err` territory.
  A reader must infer the convention per site instead of reading it off
  the keyword.
- `try` as an expression (`val body = try f() catch e { return ... }`)
  hides a route-level `return` inside a binding. Expression-oriented
  error handling is fine for values; it is the wrong form for control
  decisions such as fallbacks, which are statements.
- Declarations pack unlike things into one line: parameters, budget
  budget line, return type. The sub-lease design already shows the strain; its
  own first example was hard to read and had to be rewritten as a proposal
  before any code existed.

### Types that do not constrain

- An unannotated binding is `unknown` downstream, and a read through it
  "answers with whatever type the reader asserts rather than with whatever
  the value holds" (`docs/LANGUAGE_REFERENCE.md` § *What Orbit does not
  promise about values*). The documented rule — annotate when you read it
  back — is advice the compiler does not enforce. For a human this is a
  footgun; for an agent it is worse: generated code that compiles is not
  evidence of correct code, and the feedback loop cannot tell the two
  apart.
- A list's element type is decided by the first push when undeclared.
  Order-dependent typing makes whole-program reasoning depend on
  execution order of the first mutation.
- `int` overflow wraps silently, and a runtime division by zero exits the
  process with status 2. Both are documented plainly; neither is a
  contract an agent can rely on without reading the fine print first.
- Generics have no constraints (`docs/LANGUAGE_REFERENCE.md`, generics
  section): a generic function discovers the kind of its type parameter
  at each use site, so misuse appears late and locally, not at the
  definition.

### HTTP and database boundaries are stringly-typed

The shipped CRUD example (`examples/posts_crud.orb`) is the evidence:

- Validation is manual string comparison against `""` and `"{}"`.
- `Post.create(payload)` takes a JSON string; `Post.find(id)` answers
  one; responses are assembled by interpolation inside triple-quoted
  literals (`"""{"count":${n}}"""`), which is manual JSON encoding with
  its injection and escaping hazards.
- Success is a bare boolean (`if created`), failure a hand-written status
  and literal body. There is no typed response value to misuse, and none
  to rely on.

`M.where(cond)` takes a runtime-validated condition string, reads return
JSON strings instead of typed rows, and there are no joins or
transactions (`docs/LANGUAGE_REFERENCE.md`, SQLite section). The schema is
known to the checker; the boundary throws that knowledge away.

### Modules, memory, concurrency

- The namespace is flat: two modules declaring `helper` collide by name
  alone, with no origin and no overload (`docs/LANGUAGE_REFERENCE.md`
  § *The namespace is flat and collisions are fatal*). The documented
  workaround is a naming convention (prefix every public name) enforced
  by nobody.
- `private` is decorative: the reference says so itself. A keyword that
  does nothing is worse than no keyword, because readers (and agents)
  correctly assume it scopes.
- Transitive imports leak every declaration, nothing tree-shakes, and a
  dead import still emits its code. Multi-file programs pay for all of
  it, in compile time and in how often names collide.
- Memory is arena-only per worker with whole-arena reset per request; there
  is no ownership or borrowing in the language (`docs/internals/ARENA.md`
  contrasts this with Rust explicitly). That is a defensible design, but
  it means a long-lived value's lifetime is invisible in the source.
- There is no concurrency in the language: `async fn` parses and is
  refused, and no thread API is exposed. The worker pool is infrastructure
  the generated server owns, unnamed by the programmer.

## 2. The repository as a machine for changing the compiler

- The compiler is six very large files wearing module names: `builder.orb`,
  `c_backend.orb`, `sema.orb` and `doctor.orb` are each roughly
  250–283 KB, and `lower.orb` is 133 KB. Nothing in `compiler/` is small
  enough to hold in view at once, which taxes every reader — human or
  agent — on every change.
- The tooling repeats the pattern: `measure.py`, `trust.py`,
  `doctor_gates.py` and `corpus_gates.py` are each 112–194 KB.
  `scripts/dev.py` exists to end tribal knowledge about gate invocations;
  the knowledge moved, but the files did not get smaller.
- The canonical C is a committed 7.8 MB single translation unit
  (209,054 lines at the last anatomy). Every promote rewrites it whole.
  The CI promote job and per-function numbering (see `BUILD_COST.md`)
  shrink the *review* cost; the artifact itself is still one file no
  human or agent can read end to end.
- Two repositories are coupled by a pin (orbit-lang pins an orbit-r6
  commit). Nothing is wrong with that, but it means a codegen change can
  needs two repos, two CI systems and a pin move before its effect is
  measurable — and the perf gate is the only always-on cross-repo proof.
- Hygiene: `examples/` ships a compiled `.exe` beside its source and a
  generated `.c` demo; one example is excluded from `fmt --check` by name.
  Small things, but they teach readers that the tree is not held to the
  standard the gates claim.

## 3. Documentation

- 29 markdown files under `docs/` plus root pages. The map
  (`docs/README.md`) is good; the territory is duplicated: the language
  reference runs prose sections first and a *Syntax by example* appendix
  after them (page 1,020 of 2,177 lines and beyond), restating much of
  the front half in a second voice. A reader must guess which copy is
  authoritative when they differ.
- The reference mixes four jobs — tutorial, reference, limitations log
  and diagnostic catalogue (the `E…` section runs to the end of the
  file). Written plainly, but it punishes lookup: the answer to "what does X do"
  is rarely in one place.
- The writing rules ban a private vocabulary (`shape`, `surface`,
  `lane`, `load-bearing`, … in `CONTRIBUTING.md`). A project that must
  outlaw its own metaphors in contributor docs is telling on itself:
  the concepts never got plain names.
- Code blocks in docs are checked for citation *existence* and counts,
  not for compilation. The examples that teach style are the .orb files
  in `examples/`; the snippets inside prose pages can rot silently.

## 4. Why agents struggle with Orbit today (the backend view)

Agents fail where feedback is late, ambiguous or absent. Concretely:

1. **Late feedback.** A build+verify cycle historically cost minutes of
   saturated CPU (now shards, cache and the CI promote job cut the
   *review* cost; the seed unity compile and emits still dominate a
   promote). Agents iterate poorly against slow oracles.
2. **Ambiguous feedback.** `unknown` bindings compile and compute wrong
   answers by assertion (`docs/LANGUAGE_REFERENCE.md` § *What Orbit does
   not promise*). The suite passes; the program is wrong. No diagnostic
   fires, because by design none exists.
3. **Name collisions.** Flat namespace + decorative `private` means an
   agent writing a second file breaks the first with a duplicate symbol,
   and the documented cure is a manual prefix convention.
4. **Stringly boundaries.** JSON strings in, JSON strings out, hand-built
   response literals in the shipped example. An agent copying the example
   copies manual JSON assembly — the exact pattern a typed boundary
   would make impossible.
5. **Monolith context.** 250 KB source files and a 209k-line canonical
   exceed useful working context. Agents skim, miss the second definition
   of a rule, and edit the wrong layer (the cross-file name-closure rules
   in `AGENTS.md` are a standing trap here).
6. **Human-oriented diagnostics.** `doctor` findings have a JSON format and
   an LSP server publishes diagnostics, but `orbit check`/`build`
   diagnostics on the main path are prose with error codes and no
   structured fix information for an agent to act on mechanically.
7. **Invisible lifetimes and effects.** Arena lifetime, route budgets and
   the worker pool are runtime facts a reader cannot see in a function
   signature. An agent cannot reason about cost it cannot read.

None of this is an argument that agents are careless. It is the list of
places where the language declines to help whoever — or whatever — writes
the next line.

## 5. Direction: principles for an agent-first revision

Each principle is stated with the change it implies and how CI proves it.
Syntax sketches are proposals, not commitments.

1. **Strict by default for new code.** A `--strict` mode (later the
   default) rejects `unknown` bindings that are read back, requires list
   element annotations, and requires route budgets. Proof: negative cases
   pinning each rejection; the existing suite passes under strict or is
   annotated at the binding. This converts silent wrong answers into
   compile errors an agent can act on in one iteration.
2. **Machines get first-class diagnostics.** `orbit check --format json`
   emitting stable codes, ranges, and where possible a fix-it; the
   existing LSP then consumes the same structure. Proof: a gate feeds
   broken programs and asserts code+range+fix invariants, in the style
   of the current negative suite's pinned texts.
3. **Typed boundaries, stringly inside only by escape.** Model reads
   return typed rows; handlers return a typed response value; JSON
   encoding/decoding is a stdlib function with errors, never hand-formed
   literals. Proof: the CRUD example rewrites without a single
   hand-assembled JSON literal, and a negative case shows a field typo
   failing at check time.
4. **Real modules.** Namespaces per file, `private` that scopes, no
   transitive leak by default, dead-code elimination for uncalled
   imports. Proof: the flat-namespace example from the reference becomes
   legal; a private-name probe fails to link from another module.
5. **One obvious way per task.** Canonical examples (compiled, tested,
   and *the* pattern agents copy) for handler, model CRUD, and error
   fallback; the current example's manual JSON and boolean success move
   to the limitations log as anti-patterns. Proof: docs snippets compile
   in CI (extend the cites/counts machinery to snippet compilation).
6. **Readable contracts.** Budgets (if sub-leases land) sit on their own
   line under the signature; error handling for control decisions is
   statement-oriented, not expression-oriented. The rewritten example in
   `SUBLEASES.md` is the first instance; the same pass applies to
   route declarations generally.
7. **Files an agent can hold.** Split the 250 KB compiler files along
   the module-closure seams `AGENTS.md` already documents, and cap new
   file growth with a counts-style gate. Proof: file-size report in CI
   (the anatomy subcommand is the model) and a green fixed point.
8. **Fast feedback loops.** Keep the promote job, per-shard
   cache and `TIMING` lines; extend timing attribution to corpus/R6
   preparation (audit finding 11) so the next bottleneck is measured,
   not guessed. Proof: build-cost numbers in `BUILD_COST.md` repeated
   per release.

## 6. What not to change

- The trusted fixed point and its one-writer promote discipline. The CI
  promote job exists to make it usable, not to weaken it.
- The gate culture: every claim carries a command and a number, negative
  tests pin diagnostics, documentation counts are checked. The critique
  above is possible *because* the repo measures itself.
- The formatter as a gate, and the plain writing rules — minus the
  private vocabulary that should be replaced by plain concepts, not
  policed word lists.
- Arena memory as the base allocator. The proposal is to make lifetimes
  and costs *visible* and optionally checked (budgets, strict mode), not
  to import a borrow checker into a one-word value model wholesale.

## 7. Suggested order

1. Strict mode + structured diagnostics (no syntax break; immediate agent
   feedback win; provable with negative cases).
2. Typed boundaries (model rows, response values) behind the existing
   string APIs as deprecated alternates, then flip the examples.
3. Module namespaces and real `private` (the one breaking change; do it
   once, with the flat-namespace reference section rewritten in the same
   commit).
4. Compiler-file splits guided by the module-closure rules, measured by
   the anatomy report before and after.
5. Sub-leases on the redesigned syntax (contract line + statement-oriented
   fallback), not on the inherited syntax criticized above.

The through-line: Orbit already knows how to measure itself. The next
step is to make the language measure up for its authors — including the
ones that are not human.
