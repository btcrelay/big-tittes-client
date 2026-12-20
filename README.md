# big-tittes-client

This repository contains the C++ source for a Windows client project.

## Repository layout

- `src/client/` — client, command, friends, macros, and profile code
- `src/engine/` — memory access, hooks, SDK abstractions, and Windows implementations
- `src/modules/` — combat, game, HUD, miscellaneous, movement, overlay, player, setting, and visual modules
- `LICENSE` — MIT license

## Building

This source snapshot does not include a CMake project, Visual Studio solution, Makefile, or other build configuration. It also includes Windows-specific implementations, so it is not expected to compile on Linux or macOS without additional platform and build setup.

A standalone build is not currently available. To build the project, add the `src` directory to a compatible C++ project and provide the missing project-specific dependencies and build configuration.

## Usage

No prebuilt executable or installation instructions are included. The repository is currently source-only.

## License

This project is licensed under the [MIT License](LICENSE).
