# vaudio-unreal

Unreal Engine plugin for Vercidium Audio with realistic muffling, reverb, ambience and visualisation.

This repository requires Vercidium Audio v1.12.1 to run. Download it from [vercidium.com](https://vercidium.com)

> Please note that the Vercidium Audio SDK is not free for commercial use. See [vercidium.com/eula](https://vercidium.com/eula)

## Features

SDK features:
- Muffle sounds in real time
- Accurate reverb in any environment
- Innovative event-based raytracing system
- Realistic energy-based model using materials
- Dynamic scene updates - automatically handles moving objects

Unreal features:
- Runs on Windows, Mac and Linux
- Raytrace against landscapes, splines, meshes and simple collision
- Supports world partition and level instancing
- Supports networked voice chat
- Supports ARM64 on Mac, 5.x for Linux, 5.7 onwards for Windows
- Can run on dedicated servers

## Requirements

- Unreal Engine 4.27, 5.x
- A C++ project (this plugin is a C++ module, so your project needs a `Source` folder. If you have a Blueprint-only project, Unreal will offer to create one the first time you add a C++ plugin)
- Visual Studio (or another C++ toolchain) installed and set up for Unreal development
- [Vercidium Audio SDK](https://vercidium.com)

## Installation

Setup instructions and plugin usage vary by operating system and Unreal version. Please see the [documentation here](https://vercidium.com/docs/unreal/getting-started).

## Licencing

The Vercidium Audio SDK is free for non-commercial products only. To purchase a licence for commercial use, see [vercidium.com](https://vercidium.com).
