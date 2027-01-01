# Build targets

Pass a short name or an LLVM triple to `--target` on `blood build`, `blood run` or `blood profile`.
The compiler reads every target from `TARGET_PROFILES` in
[`compiler/codegen/target_profile.blood`](../compiler/codegen/target_profile.blood).

## Supported targets

| Short name | Canonical LLVM triple | Outputs (`--emit`) | Status |
| --- | --- | --- | --- |
| `macos-arm64` | `aarch64-apple-darwin` | `exe`, `cdylib`, `staticlib`, `dylib`, `ir` | Tested in CI (macOS 15.0 floor); release binary |
| `macos-x64` | `x86_64-apple-darwin` | `exe`, `cdylib`, `dylib`, `ir` | Cross-compile only (15.0 floor; no `staticlib`, no CI) |
| `linux-x64` | `x86_64-unknown-linux-gnu` | `exe`, `cdylib`, `staticlib`, `dylib`, `ir` | Tested in CI (Ubuntu 24.04); release binary |
| `linux-arm64` | `aarch64-unknown-linux-gnu` | `exe`, `cdylib`, `staticlib`, `dylib`, `ir` | Release CI (cross-built, QEMU-smoked) |
| *(triple only)* | `x86_64-unknown-linux-musl` | `exe`, `staticlib`, `ir` | Cross-compile (needs `musl-dev` or `BLOOD_MUSL_SYSROOT`) |
| *(triple only)* | `aarch64-unknown-linux-musl` | `exe`, `staticlib`, `ir` | Cross-compile (needs `musl-dev` or `BLOOD_MUSL_SYSROOT`) |
| `windows-x64` | `x86_64-pc-windows-msvc` | `exe`, `cdylib`, `staticlib`, `dylib`, `ir` | Experimental; tested in CI (`windows.yml`) |
| `windows-arm64` | `aarch64-pc-windows-msvc` | `exe`, `cdylib`, `staticlib`, `dylib`, `ir` | Experimental, cross-compile only (ABI checks only) |
| `wasm32-unknown` | `wasm32-unknown-unknown` | `exe`, `cdylib`, `ir` | Tested in CI (`ui-preview`); needs `wasm-ld` |
| `wasm32-wasi` | `wasm32-wasip1` | `exe`, `cdylib`, `ir` | Cross-compile (no syscalls linked); needs `wasm-ld` |
| `ios-arm64` | `arm64-apple-ios17.4` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `ios-sim-arm64` | `arm64-apple-ios17.4-simulator` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `maccatalyst-arm64` | `arm64-apple-ios17.4-macabi` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `tvos-arm64` | `arm64-apple-tvos17.4` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `tvos-sim-arm64` | `arm64-apple-tvos17.4-simulator` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `visionos-arm64` | `arm64-apple-xros1.1` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `visionos-sim-arm64` | `arm64-apple-xros1.1-simulator` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `watchos-arm64` | `arm64-apple-watchos26.0` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK; 26.0+ only) |
| `watchos-sim-arm64` | `arm64-apple-watchos10.4-simulator` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK) |
| `watchos-arm64_32` | `arm64_32-apple-watchos10.4` | `staticlib`, `ir` | Cross-compile on macOS (Xcode SDK). ILP32 watches (Series 4 to 8, SE, first Ultra); CPU `apple-s4`. **Run only under emulation, never on a watch.** No crash trace; a C record by value is refused |
| `android-arm64` | `aarch64-unknown-linux-android31` | `exe`, `cdylib`, `staticlib`, `dylib`, `ir` | Cross-compile (Android NDK API 31+) |
| `android-x64` | `x86_64-unknown-linux-android31` | `exe`, `cdylib`, `staticlib`, `dylib`, `ir` | Cross-compile (Android NDK API 31+; SSE4.2 and POPCNT, no AVX) |
| `android-armv7` | `armv7-unknown-linux-androideabi31` | `staticlib`, `ir` | Cross-compile (Android NDK API 31+). 32-bit ARM (`armeabi-v7a`). **Run only under `qemu-arm`, never on a watch.** No crash trace; a program is linked from its IR with the NDK's clang |

## Other accepted spellings

- **WebAssembly aliases:** `wasm32` maps to `wasm32-unknown-unknown`; `wasi` and `wasip1` map to `wasm32-wasip1`.
- **Linux triples:** Vendor tokens from `clang -dumpmachine`, `amd64`, and `arm64` are accepted.
- **Apple triples:** Omitted or newer versions normalize to the floor (macOS 15.0 / `darwin24`); lower `macos`/`macosx`, `darwin<N>` and Apple app versions are refused. Override macOS with `MACOSX_DEPLOYMENT_TARGET` ([defaults](blood-defaults.md#macos-version)). `arm64e` and 32-bit Apple targets are unsupported; `arm64_32` is accepted for watchOS alone.
- **Android triples:** `android` defaults to API 31 (from API 29 a thread-local is read in place, below it through a call); `android<N>` is accepted for `N >= 31`. Set `ANDROID_NDK_HOME`, `ANDROID_HOME` or `BLOOD_CC` when linking.

## Notes

- `staticlib` works for arm64 Apple, Linux, Android and Windows targets, not Intel Mac or WebAssembly. Blood writes the ELF and COFF archives itself (no `llvm-ar`); Apple ones need `libtool`. On Windows it takes no `--lto` or `--rt-prefix`.
- Linux glibc cross-builds: if Clang lacks a sysroot, set `BLOOD_CC` to a wrapper named `clang` or `<triple>-clang` (no `.sh` suffix) passing `--target=<triple> --sysroot=<dir>` (optional `-B<gcc-dir>`).
- Linux musl isolates `c_sources` via `-nostdlibinc -isystem` (`musl-dev`, native musl, or `BLOOD_MUSL_SYSROOT`); `--emit ir` is host-free.
- Apple app targets (iOS, Mac Catalyst, tvOS, visionOS, watchOS) emit only `staticlib` and `ir`.
- `dylib` (`--emit dylib`) is a hot-reload image paired with a native `--export-rt` host built by the same Blood version.
- WebAssembly links (`exe`, `cdylib`; not `ir`) need `wasm32` Clang and `wasm-ld`; on macOS, `brew install llvm lld` or set `BLOOD_CC`/`BLOOD_WASM_LD`.
- See [`guide/ffi.md`](guide/ffi.md) for C library, Apple SDK and WebAssembly details, and [`windows-bootstrap.md`](windows-bootstrap.md) for Windows builds.
