# GakuAudio

## Repository & Branch Model

- Single-branch `main` repository (`git-work/GakuAudio/main`).
- Make local Git checkpoints on `main` after validating requested changes; do not push to remote repositories unless explicitly authorized.

## Build & Verification

- Use `build.ps1` (`-Target Runtime|Tests|All`) for local MSVC/MSBuild builds (`GakuAudio.vcxproj`) and test runs.
- Use `tests/run_tests.ps1` for offline C++ verification (`test_gakuaudio.cpp`).
- Run `powershell -NoProfile -ExecutionPolicy Bypass -File tools\check_contract_headers.ps1` (also invoked by `tests/run_tests.ps1`) to verify SHA256 parity of vendored `GakuLoader-API` headers (`GakuPlugin.h`, `GakuPluginMetadata.h`, `GakuPaths.h`, `GakuPaths.hpp`) against sibling `GakuLoader-API` / `GakuLoader` checkouts.

## Contract & ABI Stability

- Preserve C ABI stability for `gakuaudio.core/v1` (`GAKU_SERVICE_AUDIO_CORE`, `GAKU_AUDIO_VERSION`) in `include/GakuAudio.h`; do not break existing struct layouts, field offsets, enum values, or function signatures across v1 structs.

## Hygiene & Boundaries

- Keep all `.ps1` scripts strictly ASCII-only (Windows PowerShell 5.1 ANSI parsing).
- Store local handoff/planning notes under `DevAgents/handoffs/` (gitignored via `DevAgents/`).
- Do not deploy to any game directory or push to remote repositories unless authorized.
