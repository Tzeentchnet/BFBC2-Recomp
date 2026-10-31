# Architecture

Last verified: 2026-10-31

This document describes the current BFBC2 recompilation architecture, the
boundaries between project-owned code and ReXGlue, and the intended direction
for asset tooling, networking, and native rendering.

Related documents:

- [File formats and Blender importer roadmap](./FileFormats.md)
- [Networking](./Networking.md)
- [Rendering](./Rendering.md)

## Goals

- Recompile the Xbox 360 executables into native host code without shipping
  copyrighted game code or assets.
- Preserve the original executable and module lifecycle closely enough that
  guest behavior remains a reliable reference.
- Use ReXGlue's emulated Xenos path as the correctness baseline.
- Introduce native rendering incrementally, with a live fallback to emulated
  output.
- Keep reusable Frostbite 1.5 asset knowledge outside generated recompilation
  output so it can later support tools such as a Blender importer.

## System overview

```text
User-provided Xbox 360 files
          |
          v
   ReXGlue code generation
          |
          +--------------------+--------------------+
          |                    |                    |
          v                    v                    v
 Default.xex C++       Splash.xex C++       Game.xex C++
 linked into host      shared library        shared library
          |                    |                    |
          +--------------------+--------------------+
                               |
                               v
                 bfbc2_recomp host executable
                               |
             +-----------------+-----------------+
             |                 |                 |
             v                 v                 v
        ReXGlue kernel     Xenos graphics    audio/input/UI
        and dispatcher     emulation         host systems
```

The authoritative topology is declared in
[`bfbc2_recomp_manifest.toml`](../bfbc2_recomp_manifest.toml):

- `Default.xex` is the process entrypoint.
- `Splash.xex` is a dynamically loaded guest module.
- `Game.xex` is a dynamically loaded guest module.

`Splash.xex` and `Game.xex` intentionally reuse the same preferred image
address. They are alternatives in sequence, not simultaneously resident
modules.

## Build-time pipeline

1. The user extracts a supported disc into the ignored `game/` directory.
2. ReXGlue reads the project manifest and each module's supplemental function
   configuration.
3. Codegen decodes PPC instructions, discovers functions, lowers supported
   runtime operations, and emits C++.
4. Default's generated C++ is linked into `bfbc2_recomp`.
5. Splash and Game are built as host shared libraries exporting
   `ReXModule_Register`.
6. Generated module-registry code tells `KernelState` which guest path maps to
   which host library.

Generated C++ is derived from user-provided binaries and is not source material
for distribution. Project-owned configuration, SDK patches, and documentation
remain in the repository.

## Runtime startup

`Bfbc2RecompApp` derives from `rex::ReXApp`. Startup proceeds through the
following phases:

1. Resolve game, user-data, cache, and configuration paths.
2. Create the host window and select a graphics backend.
3. Construct the ReXGlue runtime and its memory, kernel, graphics, audio, and
   input systems.
4. Register the generated Splash and Game module descriptors.
5. Load `game:\Default.xex`.
6. Create and resume the main guest thread.

The extracted game directory is mounted into the guest virtual filesystem.
Guest paths such as `game:\dist\xenon\...` are resolved through that mount
rather than translated directly by project code.

## Executable lifecycle

The normal flow is:

```text
Default.xex
  -> XexLoadImage("Splash.xex")
  -> Splash DLL_PROCESS_ATTACH
  -> invoke Splash export 1
  -> title screen and Start input
  -> Splash DLL_PROCESS_DETACH
  -> unregister Splash functions and destroy its dispatcher table
  -> XexLoadImage("Game.xex")
  -> Game DLL_PROCESS_ATTACH
  -> invoke Game export 1
```

Dynamic module loading has four host-side parts:

1. Map and decode the XEX image into guest memory.
2. Load the corresponding native shared library.
3. Allocate a per-module guest function-dispatch table and thunk reserve.
4. Call `ReXModule_Register` to bind guest addresses to recompiled host
   functions.

Unload must reverse all four parts. In particular, the runtime retains the
exact normalized module-registry key selected at load time. Reconstructing the
key from `UserModule::path()` is incorrect because that path has already been
resolved to an Xbox device path.

Host library unloading is deferred until runtime teardown. Guest functions and
their dispatcher allocation are removed immediately, but deferring the native
`FreeLibrary`/`dlclose` prevents a thread from returning into unmapped host
code.

## Current memory map

| Module | Guest image range | Executable code range | Generated mappings |
| --- | --- | --- | ---: |
| Default | `0x82000000-0x820D0000` | `0x82010000-0x8201B9FC` | 350 |
| Splash | `0x82A00000-0x83150000` | `0x82DD0000-0x83061320` | 6,941 |
| Game | `0x82A00000-0x83E00000` | `0x82B50000-0x835F9710` | 54,582 |

The Splash code range includes both its normal `.text` section and the
executable `BINK` section. Function-table sizing therefore spans every
executable section rather than assuming a single `.text` section.

The shared Splash/Game base is valid only because Splash is fully unregistered
before Game initializes its function table.

## Function dispatch

Recompiled code still uses guest virtual addresses as its ABI:

- `PPCContext` contains guest registers and condition state.
- Guest memory remains big-endian.
- Direct calls may become native C++ calls.
- Indirect calls resolve through `FunctionDispatcher`.
- Kernel imports are registered as guest-callable thunks.
- Each module receives its own function table and thunk reserve.

The entrypoint module remains registered for the lifetime of the title.
Dynamic module registrations are recorded independently so their function
slots and thunk pools can be removed without disturbing Default.

Some guest behavior cannot be represented by a normal native call/return
sequence. Splash's `setjmp` and `longjmp` addresses are configured explicitly
so ReXGlue can lower them to host nonlocal-jump support.

## Test-only direct Game path

`--skip_splash` does not replace the entrypoint with `Game.xex`. The host still
loads and runs Default, then applies a revision-checked data patch that changes
Default's first module path from `GAME:\splash` to `GAME:\game`.

This preserves the launcher ABI and module-loading path while avoiding the
interactive title screen during Game bring-up. If the expected launcher bytes
do not match, the runtime fails explicitly rather than applying an unsafe
patch.

## Host subsystems

### Kernel and platform API

ReXGlue provides Xbox kernel and XAM exports, guest object handles, threads,
events, files, sockets, timing, and memory services. Implementations range from
complete host translations to compatibility shims and explicit stubs.

See [Networking](./Networking.md) for the current network subset.

### Graphics

The current project does not register a BFBC2 native renderer. Guest Xenos
commands are interpreted by ReXGlue and executed through the selected D3D12 or
Vulkan backend.

See [Rendering](./Rendering.md) for the native-render transition plan.

### Assets

The guest currently reads the original Xbox 360 archives through the virtual
filesystem. No project-owned asset conversion pipeline is in the runtime yet.

The archive and resource research intended for future runtime decoding and a
Blender importer is documented in [FileFormats](./FileFormats.md).

## Threads

A typical run contains:

- The host UI thread.
- The main guest thread running recompiled Default/Splash/Game code.
- GPU command and vertical-sync host threads.
- Audio worker and XMA decoder threads.
- Kernel dispatch and title-created guest worker threads.

Module attach/detach callbacks run outside the kernel global lock when they may
execute guest code. Registry mutation and module-list updates are then
performed under the lock.

## Ownership boundaries

| Area | Source of truth |
| --- | --- |
| Module topology | `bfbc2_recomp_manifest.toml` |
| Manual branch/nonlocal-jump targets | `config/*.toml` |
| App-specific launch behavior | `src/` |
| Reusable runtime behavior | `third_party/rexglue-sdk/` plus reproducible patches |
| Generated guest code | `generated/` |
| User-owned game data | ignored `game/` directory |
| Format and subsystem research | `docs/` |

Changes to ReXGlue required by BFBC2 are stored as patches and applied by
`scripts/Initialize-Sdk.ps1`. This keeps the pinned SDK reproducible while the
changes are evaluated for possible upstreaming.

## Current status

Verified:

- Default launches Splash.
- The title screen renders through the emulated graphics path.
- Start input reaches the launcher handoff.
- Splash unregisters cleanly.
- Game maps at the reused base and registers 54,582 functions.
- `--skip_splash` reaches the same Game initialization path directly.

Not yet complete:

- Game exits during early initialization.
- Main-menu and gameplay execution have not been reached.
- No BFBC2 native scene renderer is registered.
- Network service, matchmaking, and online identity behavior are not
  implemented.
- Asset decoding is research/tooling work rather than a runtime subsystem.

## Design rules

- Preserve the original module lifecycle unless a test option is explicit.
- Do not disable overlap or validation checks globally.
- Treat emulated output as the rendering oracle until native parity is
  measured.
- Keep platform-neutral asset structure separate from Xenon/PC payload
  decoding.
- Default networking to offline and require explicit user opt-in before
  contacting any external service.
- Never ship proprietary game assets, generated guest code, service secrets,
  or copyrighted data samples.
