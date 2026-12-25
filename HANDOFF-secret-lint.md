# secret-lint: compile-time secret-flow check (`@constant_time`)

## HANDOFF (work in progress)

Stopped mid-task for a handoff. Branch `vulti/secret-lint` of the Blood fork (base `dev` at 589866c1),
one WIP commit, not pushed. A copy of this file is committed at the branch root as
`HANDOFF-secret-lint.md` (delete it before any upstream PR).

### State in one line
Attribute plumbing, the analysis pass, the std helpers and a test file are written and pass
`blood check`; the pass's own tests have NEVER been run; nothing else of the plan is done.

### Finished and tested (numbers I actually have)
- `std/crypto/ct.blood`: `declassify`, `declassify_slice`, `declassify_view`, `classify` (identity
  functions). `blood test std/crypto/ct_tests.blood` with the installed 0.0.22 compiler:
  11 picked, 11 passed, 0 failed (includes the one new test).
- `blood check` (installed 0.0.22, run from the worktree root) reports `ok: check` for:
  `compiler/check/cfg_passes/secret_flow.blood`, `compiler/check/secret_flow_tests.blood`,
  `compiler/resolve/items_more.blood`, `compiler/codec/function.blood`,
  `compiler/print/items/items.blood`, `compiler/check/stage/body.blood`, `compiler/ir/diag.blood`,
  `compiler/check/sig/node/export.blood`, `std/crypto/ct.blood`.
  That is type-checking only, not behaviour.
- Baseline before my edits: the installed 0.0.22 builds `dev`
  (`blood build --dev blood.drive.main -o <out>/blood-dev`, about 2 minutes); 
  `blood test compiler/check/range_cfg_tests.blood` 9/9.

### Written but untested
- `@constant_time` / `@constant_time(public: [a, b])` / `@constant_time(public: a)` on top-level
  functions: resolve (`compiler/resolve/items_more.blood`, `item_constant_time`), `DefFn.constant_time`
  (`compiler/def.blood`), wire codec (`compiler/codec/function.blood`, ext bit 16, trailer byte 67),
  signature (`SigNode.Fn.constant_time`, `compiler/ir/sig.blood`, filled in
  `compiler/check/sig/node/export.blood`), printer (`compiler/print/items/items.blood`).
  No resolve, codec round-trip or printer round-trip test exists yet.
- The pass `compiler/check/cfg_passes/secret_flow.blood`, called from `state_finish` in
  `compiler/check/stage/body.blood` before the min/max and pattern-view lowerings.
- Diagnostic code `secret_flow` (`compiler/ir/codes.blood`, `compiler/ir/diag.blood`, rows in
  `apps/bdev/skill/errors.blood` and `skills/blood/references/errors.md`, the latter edited by hand,
  not regenerated with `blood-dev gen-errors`).
- `compiler/check/secret_flow_tests.blood`: 30 tests, accept and reject for each rule. The first run
  stopped at a syntax error in the test file (fixed since); NO test in it has executed. Expect some
  to fail on first run: fixture sources are guesses at what the std-less fixture accepts
  (closure syntax, trait call, `@intrinsic("min")`, `requires` lowering, the `other: <code>` path).

### Not started
- Running the new tests and fixing what they find; existing suites for regression (resolve, codec
  `compiler/codec/tests/codec_function_tests.blood`, print, check, `compiler/diag/render_tests.blood`,
  `compiler/derive/ir_tests.blood` name pins, `compiler/drive/skill_drift_tests.blood`).
- `blood lint` on touched files.
- Docs: `skills/blood/references/language.md` (attribute), any attribute list in guides.
- Rebuilding the compiler with the change, building a std store from the worktree.
- The whole demonstration on the ML-DSA signing and ML-KEM decapsulation ports (no annotated
  copies exist; nothing to copy from scratch).
- Draft upstream issue.

### Design as written (so the next person can judge it against the tests)
- All parameters of a `@constant_time` function are secret unless listed in `public:`; a slice
  length is always public. Not allowed on impl/layer ops or intrinsics.
- Per-function, flow-insensitive taint over the checked CFG: marks on temps and on index-erased
  place paths; references share marks with what they may point into (origin sets), so a write
  through a `mut` argument or a slice taints the underlying local.
- Refused when tainted: `Branch`/`Switch` condition (covers `if`, loops, `&&`, `||`, `match`,
  `requires`), any `Element` index in a place, `/` and `%` operands, any `Pure` op with
  `traps=true` (overflow-checked arithmetic; fix is `@overflow(wrap)`), `Assert`, closure capture,
  argument to a callee that is not `@constant_time` (or to a parameter the callee lists `public`),
  trait/layer/closure calls, intrinsics outside an allow-list, offset/bound operands of memory
  intrinsics.
- Call result is secret iff any argument is; `declassify*` result public; `classify` result secret.
- std cannot carry the new attribute until the seed compiler (pinned v0.0.22) knows it, so the pass
  holds a name table `SECRET_VOUCHED_STD` (`std.crypto.ct_*`, SHA-2/SHA-3/SHAKE, `std.slice.copy_bytes`),
  honoured only for rows whose package is vouched std. Cutover glue, to become attributes later.
- Secret shift amounts are NOT flagged (constant-time on arm64 and x86-64; not on every target).

### Known gaps to state in the final report
- Source/CFG-level only. LLVM may still introduce branches or variable-time selects; lowering is
  NOT pinned by this change (the `ct_*` helpers keep their `black_box` barriers).
- A `@constant_time` callee that mints a secret from no secret argument returns "public" to its caller.
- Flow-insensitive: a local that ever holds a secret is secret everywhere (false positives; the
  workaround is a second local or `declassify`).
- The ports use std calls not in the vouch table (`std.bytes.Bytes.zeroed`, `std.mem.volatile_zero*`
  are intrinsics or need rows, `std.bytes.load_u32_le`/`store_u32_le_slice` are intrinsics handled
  by the allow-list, `std.num.min`, `std.enc.hex_str`): expect to extend the table during the demo.
- Compiler quirks met with the seed compiler: a `view T -> view T from {x}` identity given a slice
  temporary inline, and a `[T] -> [T] from {x}` identity given an array to coerce, both fail with
  `[lower] invalid_bir (rule 33)`; let-bound slices and slice expressions work.

### Exact next steps
1. From the fork checkout on branch `vulti/secret-lint`:
   `blood load --stage-only .` then `blood test compiler/check/secret_flow_tests.blood`
   (installed release 0.0.22; first run about 20 to 60 s). Fix failures in the pass or the fixtures.
2. Add resolve, codec round-trip and printer tests for the attribute; run the suites listed above;
   `blood check` and `blood lint` on every touched file; regenerate `errors.md`.
3. `blood build --dev blood.drive.main -o <out>/blood-dev`; build a std store from the worktree
   (`--std-store DIR` / `BLOOD_STD_STORE`) so scratch packages see the new std helpers.
4. Demo: copy the `blood/mldsa` and `blood/mlkem` packages of the ports repository to a scratch
   folder, put `@constant_time` on signing (`sign_mu` and what it calls) and decapsulation, add
   `declassify` at: the two accept/retry decisions in `sign_mu` (`if bad == 0`,
   `if ((far | many) & 1) == 0`), `sample_in_ball` on the challenge hash, hint and `z` after
   acceptance (`pack_hint`), `rho` (`sk[0..32]`) for `expand_a`, `sample_eta` rejection. Then show:
   removing `@overflow(wrap)` from the hint-count sum (`ones = ones + hint_poly(...)` in `sign_mu`,
   `n = n + b` in `hint_poly`) is refused; three injected leaks (secret branch, secret index, `%`)
   are refused; count false positives and how each was worked around.
5. Write the full report and the upstream issue draft.

### Known failing tests
None observed, because the new tests have not run.
