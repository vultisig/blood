# staticlib: `--emit staticlib` beyond Apple arm64 and Linux ELF

## HANDOFF (work in progress)

State: **investigation and design done, no compiler code written.** The branch `vulti/staticlib`
(in the fork checkout's worktree `blood-fork-wt/staticlib`) is still at `dev` 589866c1 apart from
one WIP commit that carries a copy of this note (`WIP-HANDOFF-staticlib.md`, delete it before any
upstream PR). Nothing below is tested as a change, because there is no change yet.

### Finished (measured on the original machine: Apple silicon, macOS 25.6, Apple clang 21, Blood seed 0.0.22)

- Stage-1 compiler built from the worktree with the installed 0.0.22 (about 2 min), then a std
  store for it (`build --std-store`, about 2 min). A compiler built this way cannot compile a
  package outside the checkout without `BLOOD_STD_STORE` pointing at that store: every `std.*`
  name fails with `[load] rejected unbound_name`. The recipe in `emit-ir.md` does not say this.
- Baseline probe of the unmodified `dev` compiler on a copy of the `xchacha` package
  (`build xchacha --release --emit staticlib --target T`):

  | target | result |
  |---|---|
  | macos-arm64 | ok, 609112-byte archive, 19+ members named `o<64 hex>.o` |
  | macos-x64 | refused before the store: "--staticlib supports Blood's arm64 Apple slices only" |
  | linux-x64 | objects compile (80 s cold), then "could not start llvm-ar" |
  | android-arm64 | refused: "supported for arm64 Apple and Linux ELF targets only" |
  | windows-x64 | refused, same message |
  | macos-x64 `--emit cdylib` | link fails: `unsupported relocation with subtraction expression, symbol '_.fn_870ef397…' can not be undefined in a subtraction expression`, then Apple `ld` dies with `Bus error: 10` |

- **Rosetta is not installed** on that machine (`arch -x86_64 /usr/bin/true` gives "Bad CPU type
  in executable", no `/Library/Apple/usr/libexec/oah`). x86_64 code could be linked there but not
  run. A known-answer run of the x86_64 library needs an Intel Mac or a machine with Rosetta.
- Host tools present: `/usr/bin/ar`, `libtool`, `lipo`, Xcode `nm` (llvm-nm, reads ELF and COFF
  archives: `nm --print-armap`). Absent: `llvm-ar`, `lld`, NDK, any Windows linker.

### Where the exclusions live (all read, none changed)

- `compiler/drive/build/targets.blood`, `qv2_link_refusal`: the two refusal texts. Pinned by
  `compiler/drive/build/targets_tests.blood` (line ~882 asserts the windows-x64 text).
- `compiler/drive_core/toolchain/link_apple.blood`:
  - `link_static_archive_unsupported` repeats the same two gates at link time.
  - `staticlib_prelink_argv` hardcodes `"-arch", "arm64"` for the `--rt-prefix` `ld -r` step;
    it must take the target's arch for macos-x64.
  - `link_static_archive` uses Apple `libtool -static -D`, which is arch-agnostic; nothing else
    there is arm64-specific. `link_is_apple_arm64`'s doc says Intel is "refused rather than
    archived untested", i.e. the gate is a test-coverage gate, not a format one.
- `compiler/drive_core/toolchain/elf_archive.blood`, `link_elf_static_archive`: the only archive
  step is `llvm-ar rcsD` (`elf_staticlib_ar_program*`, `elf_staticlib_ar_argv`); BSD `ar` on macOS
  is deliberately not used (no `-D`, no ELF symbol table). `--lto` and `--rt-prefix` additionally
  need `ld.lld -r` and `llvm-objcopy`; those are real tool dependencies and stay.
- `link_is_linux_elf` (`compiler/drive_core/link_policy.blood`) is `is_elf && is_linux`, so
  Android (ELF) is excluded only by that predicate.
- `compiler/emit/std_archive/build.blood` also shells out to `llvm-ar`; separate concern, untouched.
- Docs that state the supported set: `docs/compiler-workflow.md` ("Static libraries build for
  Linux … and for Apple arm64"), `docs/targets.md`, `--help` text in
  `compiler/drive/cli_parse.blood` / `guide_data.blood` (not yet checked for wording).

### Design decided, not written

1. **Archive writer in `pkg/binfmt`** (the canonical owner: it already has `parse_ar`, `ArMember`,
   `ArArchive`, `parse_elf64`, `ByteSink`; `compiler/` already depends on it). New file
   `pkg/binfmt/ar_write.blood` (add it to the README file list; `pkg/binfmt` has no batch list):
   - `elf64_archive_symbols(bytes) -> Option<Vec<str>>`: names from `SHT_SYMTAB` (24-byte entries,
     strtab at `sh_link`) with binding not LOCAL, `st_shndx != SHN_UNDEF`, type not SECTION/FILE.
     Hidden-visibility globals are included, as llvm-ar does.
   - `coff_archive_symbols(bytes) -> Option<Vec<str>>`: machine 0x8664/0xAA64, 18-byte symbol
     records, skip aux records, class EXTERNAL (2) with section != 0 or value != 0, class
     WEAK_EXTERNAL (105) only when aux characteristics == 3 (alias); long names via the string
     table after the symbol table. Refuse bigobj (`Sig1 == 0 && Sig2 == 0xFFFF`).
   - `write_ar(members, format) -> Vec<u8> fails { … }` with `format` Gnu or Coff, byte-compatible
     with `llvm-ar rcsD`: magic; `/` symbol member (u32 BE count, u32 BE member-header offsets,
     NUL-terminated names, padded to even); `//` long-name table when a name exceeds 15 bytes
     (`name/\n` entries for Gnu, `name\0` for Coff); members with mtime/uid/gid 0, mode 644, name
     `name/` or `/offset`, `\n` padding to even. Coff adds the second linker member (u32 LE member
     count + offsets, u32 LE symbol count, u16 LE 1-based member indices, names sorted). Refuse
     offsets ≥ 4 GiB (no `/SYM64/`) and > 65535 Coff members.
   - Tests beside it in the `binfmt_tests.blood` style: round-trip through `parse_ar`, exact
     header bytes, symbol-table offsets pointing at member headers, odd-size padding, long names,
     malformed objects refused.
2. **`link_elf_static_archive`**: replace the `llvm-ar` spawn with the writer (read
   `link_dedup_objects_for(plan, inputs, true)` or the single `prelink.o`, write to `scratch.tmp`
   with `write_file_bytes`, then `link_publish`). Delete `elf_staticlib_ar_is_llvm`,
   `elf_staticlib_ar_program*`, `elf_staticlib_ar_argv` and their tests in
   `elf_archive_tests.blood` (repo rule: no second path kept).
3. **Gates**: allow every Mach-O target (libtool), every ELF target (Linux and Android), and COFF
   (windows-x64/arm64) in both `qv2_link_refusal` and `link_static_archive_unsupported`; keep
   refusing wasm with a message that says so. Pass the arch to `staticlib_prelink_argv`. Update
   `targets_tests.blood`, `link_apple_tests.blood`, docs and help text in the same commit.
4. **macos-x64 cdylib**: not diagnosed beyond the error above. The undefined `_.fn_<hash>` in a
   subtraction expression suggests a cross-object label difference (a local `.fn_` symbol
   referenced from another object, legal on arm64 Mach-O relocations but not x86_64), probably in
   trap/unwind or function-table metadata emitted under `compiler/llvm/`. Next step: rerun with
   the linker snapshot clang prints, find which object references the symbol (`nm -m` over the
   objects), then find the emitter. Whether the same objects break a static archive link on
   x86_64 is unknown until gate 3 is lifted; check that first, since it decides whether
   priority (1) is a gate change or a codegen fix.

### Not started

Everything in the task's verification list: `lipo -info` on x86_64 objects, linking a C program
with `clang -arch x86_64`, the universal archive via `lipo -create`, `nm --print-armap` on
Linux/Android/Windows archives, demonstrations on `mlkem`, the known-answer check, the upstream
issue draft, `blood check`/`blood lint`.

### Rebuild and rerun

`W` is the fork checkout's `vulti/staticlib` worktree, `O` any directory outside it, `SEED` the
released Blood 0.0.22 binary (the pin in `.github/release/seed.json`).

```sh
cd $W
BLOOD_DB=$W/.blood/store $SEED load --stage-only .
BLOOD_DB=$W/.blood/store $SEED build --dev blood.drive.main -o $O/blood-dev      # ~2 min
export BLOOD_CACHE_DIR=$O/cache BLOOD_DB=$O/store
$O/blood-dev load --stage-only .                                                # ~45 s
$O/blood-dev build --std-store $O/std-store                                     # ~2 min
# after edits: tests of the touched files, then rebuild
$O/blood-dev test pkg/binfmt/
$O/blood-dev test compiler/drive_core/toolchain/elf_archive_tests.blood compiler/drive/build/targets_tests.blood
$O/blood-dev build --dev blood.drive.main -o $O/blood-dev2

# probe on a COPY of a crypto package (vulti-blood/blood/xchacha or blood/mlkem), own store:
cd /path/to/copy/xchacha
BLOOD_CACHE_DIR=$O/cache BLOOD_DB=$O/store-xchacha BLOOD_STD_STORE=$O/std-store \
  $O/blood-dev build xchacha --release --emit staticlib --target macos-x64 -o xchacha-x64.a
# targets probed: macos-arm64 macos-x64 linux-x64 android-arm64 windows-x64; also --emit cdylib
```

Known failing tests: none run. No compiler test suite was run on this branch.
