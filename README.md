# BallanceTAS

A Tool-Assisted Speedrun (TAS) framework for Ballance, providing comprehensive recording, generation, debugging, and execution capabilities through a sophisticated Lua-based scripting system.

## Overview

BallanceTAS is a framework that enables creators to develop precise, reproducible tool-assisted speedruns and puzzle solutions for Ballance. It bridges the gap between manual recording and precise scripting, offering both automated recording capabilities and a powerful manual scripting API with frame-perfect control at 132Hz.

## Features

### Core TAS Functionality
- **Frame-Precise Input**: 132Hz frame-accurate keyboard/mouse/joystick control
- **Reproducibility Verification**: Re-run a project and compare ball-physics frame-by-frame against a reference trace to confirm (or refute) that a run reproduces (`tas.validation.*`)
- **Lua Scripting Engine**: Embedded Lua 5.5 runtime with extensive APIs
- **Smart Recording System**: Converts gameplay input into structured Lua scripts
- **Real-time Debugging**: Comprehensive in-game OSD (remote REPL server available when built with `ENABLE_REPL`)

> Note on determinism: input is frame-precise, but IVP physics determinism is
> **not enforced** (the active fixed-timestep/RNG-control layer was removed due
> to side effects). `ResetPhysicsTime` + per-tick `SetLastDeltaTime` are
> best-effort. Whether a given project reproduces must be verified empirically
> with the validation tools above rather than assumed.

### Advanced API Categories
- **Input Control**: Keyboard, mouse, joystick with frame-precise timing
- **World Query**: Real-time game state, ball physics, object manipulation
- **Concurrency & Events**: Sophisticated coroutine system with event-driven programming
- **Mathematical Types**: Complete VxVector, VxQuaternion, VxMatrix, etc. bindings
- **Game Object Access**: Full CK3dEntity, CKCamera, PhysicsObject APIs
- **Record Playback**: Advanced TAS editing and frame manipulation tools

## Requirements

### System Requirements
- Windows 10 or later
- Ballance game installation
- BallancePlayer Win32 with a BML+ 0.4 build that supports prerelease Mod versions
- The Virtools x86 BML+ SDK and the same Virtools 2.1 SDK used to build the host

### Development Requirements
- Visual Studio 2022 with C++20 and the Win32 build tools
- CMake 3.25 or later
- Git

### Dependencies
- VirtoolsSDK
- BML+ (Ballance Mod Loader Plus)
- Lua 5.5 (embedded)
- MinHook (function hooking)
- sol2 (C++/Lua bindings)
- fmt (modern C++ formatting)
- zip (compression)

## Installation

### Building from Source

```bash
# Clone the repository
git clone <repository-url>
cd BallanceTAS

# Configure with CMake
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -DCMAKE_PREFIX_PATH="path/to/BML-SDK" -DVIRTOOLS_SDK_PATH="path/to/Virtools-SDK"

# Build the project
cmake --build build --config Release

# Install (default: ./install directory)
cmake --install build --config Release
```

### Verification

Run the native regression suite from the configured build directory:

```powershell
ctest --test-dir build -C Release --output-on-failure
```

For complete replay comparisons using an installation's existing Player, see
[installed-game verification](tools/physics-verification/README.md). The workflow
compares original repetitions before a rebuilt physics DLL, and includes an
optional ordinary-debris probe. Generated traces and reports stay under `build`.

The dedicated real-game harness uses the harness-enabled BallancePlayer to run
without dialogs, exchange versioned JSON request/results with BallanceTAS, enforce
both tick and wall-clock timeouts, return the test result as the process exit code,
and restore the original game files afterward:

```powershell
.\tools\run_ballance_harness.ps1 `
  -GameDir "C:\Games\Ballance" `
  -BuildDir ".\build" `
  -PlayerPath "..\BallancePlayer\build\src\Release\Player.exe"
```

The legacy log-driven runner remains useful for two-run validation comparison;
`-ValidationRoundTrip` compares the second trace with the first:

```powershell
.\tools\verify_ballance_lua_runtime.ps1 `
  -GameDir "C:\Games\Ballance" `
  -BuildDir ".\build" `
  -ValidationRoundTrip
```

### Setting Up the Framework

1. Ensure Ballance game with BML mod loader is installed
2. Copy `BallanceTAS.bmodp` and `BallanceTAS.bmodp.abi.json` from the installed `Mods` directory to `ModLoader/Mods`
3. Launch Ballance game
4. Access TAS functionality through the available interfaces

### Playback and recording behavior

Recorded frames use the live game delta, including variable-duration frames.
Transformation debris is suppressed while a TAS is armed or running and restored
for ordinary play when the session ends or the framework is disabled.

`TAS.PreserveLevelHistory` defaults to off: TAS level loads restore the first-load
physics baseline. Enable it for later loads that should inherit prior play in
the same process. The setting is captured at load start and does not change an
active simulation or recover initialization state missing from a recording.

Rebuilt physics runtimes can provide the versioned `PhysicsRT_GetStateApi`
interface for time, baseline, velocity, sleep and RNG access. Raw `PhysicsObject`
bindings remain specific to the original runtime.

## Quick Start

### Accessing TAS Features
- **TAS Menu**: Select the **TAS** button on the level-selection menu
- **In-Game OSD**: Press F11 during gameplay
- **REPL Server**: Connect to the remote debugging interface

### Basic Workflow
1. **Record**: Open the TAS menu from the level-selection screen and start recording; it generates a structured Lua script
2. **Edit**: Modify generated scripts with full IntelliSense support
3. **Debug**: Use F11 OSD and remote REPL for real-time debugging
4. **Validate**: Re-run a project and compare ball physics against a reference trace via `tas.validation.start/stop` to confirm reproducibility
5. **Execute**: Play back refined scripts through TAS menu

### Project Structure
```
/ModLoader/TAS/MyAwesomeTAS/
├── manifest.lua       -- Project metadata
└── main.lua           -- Entry script
```

## Usage Examples

### Basic Lua Script Example
```lua
-- Simple movement script
function main()
    -- Move forward for 120 frames
    tas.keyboard.press("W", 120)

    -- Jump at frame 60
    tas.keyboard.key("Space", 60, 1)

    -- Wait for ball to stabilize
    while not tas.ball.is_stable() do
        tas.wait(1)
    end

    tas.log("Movement complete!")
end
```

### World Query Example
```lua
function main()
    -- Get current ball position and velocity
    local pos = tas.ball.position()
    local vel = tas.ball.velocity()

    tas.log(string.format("Position: %.2f, %.2f, %.2f",
                           pos.x, pos.y, pos.z))
    tas.log(string.format("Velocity: %.2f", vel:length()))

    -- Wait for ball to reach certain height
    while pos.y < 50 do
        pos = tas.ball.position()
        tas.wait(1)
    end

    tas.log("Target height reached!")
end
```

## Architecture

The system follows a 6-layered architecture:

1. **User Interface Layer**: ImGui-based UI and in-game OSD
2. **Scripting Layer**: Lua scripts with coroutine-based execution
3. **Host API Layer**: sol2 bindings for C++/Lua integration
4. **Host Core Layer**: C++ BML mod with core framework logic
5. **Hooking Layer**: MinHook-based function interception
6. **Game Layer**: Ballance game with Virtools/CK physics engine

### Core Components
- **TASEngine**: Central coordinator and execution engine
- **InputSystem**: Input synthesizer and virtual keyboard state management
- **GameInterface**: Safe game world information provider
- **LuaScheduler**: Advanced coroutine management system
- **Recorder & ScriptGenerator**: Smart recording-to-script pipeline
- **UIManager**: Main UI and In-Game OSD management

## Contributing

### Development Guidelines
- Use modern C++20 features and best practices
- Follow existing code style and naming conventions
- Add comprehensive documentation for new APIs
- Include tests for new functionality
- Ensure deterministic behavior and frame-perfect precision

### Code Structure
- **src/**: Main C++ source code
- **deps/**: External dependencies
- **TASEditor/**: TAS editing tools and utilities
- **tests/**: Test infrastructure and API tests

### Build System
- CMake configuration with platform-specific optimizations
- Dependency management with submodule support
- Automatic versioning and build metadata

## License

This project is licensed under the MIT license - see the LICENSE file for details.

## Credits

- **Ballance**: Original game developed by Cyparade (2004)
- **BML+**: Ballance Mod Loader Plus framework
- **Virtools**: Game engine and physics system
- **Lua**: Scripting language and runtime
- **MinHook**: Function hooking library
