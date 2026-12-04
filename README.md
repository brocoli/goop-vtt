# goop - which one day might become a VTT

This is a very early work-in-progress project, born out of a deep dissatisfaction with existing VTT (Virtual TableTop) applications. Virtually all viable offerings today are based on web technologies, which is understandable given what a VTT must do, but that ends up causing massive performance and UX problems down the line. The one good example of a VTT not based on web that I know of is Tabletop Simulator, but it is more geared towards board games, and the focus on diegetic interaction and an integrated physics engine hurts the possible scope of the UI/UX a lot. It is also heavy and the p2p netcode is very unstable in part due to its real-time nature.

The other motivation is simply learning. I'm an experienced C++ video-game programmer, but it's been a very long time since I did any full-scope development from close to scratch like this. C++ itself changed a lot since then, making much of the way we do memory in games more comfortable to do as well.

## Where this project is currently at

The foundation library implements arena-based memory management (bulk arenas, fixed-size pools, stack arenas with freelist reuse) that commits and prefaults memory in a background thread, plus miscellaneous utilities like deferred calls, error management, short hashed strings for quick equality testing ("names"), etc...

`main.cpp` initializes MemCentral and NameCentral, and `config.h` loads compile-time configurations from an embedded JSONC file `config/goop-embedded-configs.jsonc`. Currently all the application does is create a resizable window and starts a VulkanBackend renderer, that runs its render loop in a separate thread. Shaders are loaded and compiled at runtime. The Vulkan renderer currently only renders a hardcoded shaded triangle.

Also, the Vulkan swapchain is set up for wide gamut support if available (16bit per channel, linear color space). Obviously needs more work but this is a sticking point for me and I want to have this from the get-go.

## Design notes

### VTT Design requirements

When you think about it, the "ideal VTT" is very close to an "everything app":

- It needs to be decently cross-platform (at least for the major desktop platforms),
- It is an Editor / Productivity application (meaning, multiple views, large sets of tools, etc...),
- It is a video-game engine,
    - It is often restricted to 2D, but many games benefit from basic 3D,
    - It is often limited to turn-based gameplay, but many functions need to be real-time,
    - It is often limited to grid-based gameplay, but different games use different grid styles, and many games can benefit from gridless play as well,
    - It must be able to handle very busy scenes with lots of entities in them,
- It is synchronized through multiple simultaneous users through the web,
    - Ideally P2P to make the setup bearable,
    - Must be able to manage different levels of permissions for users (player, GM, etc...),
    - Similarly, different permissions can also affect what's visible and/or interactible and what's not, and those restrictions might require even more context than just an user type.
- It is a multimedia document management, edition and display application,
- It is typically an instant chat client
    - Often VTTs include the whole web conference suite, I personally think that's the one thing that's always included that is absolutely not necessary or desirable to have in the VTT itself.
- It must be deeply moddable / extendable both in data and capabilities.

That's a lot, and the complexities multiply between different requirements. So it's understandable that so many projects used common web frontend and backend tech to get ahead of many of these, however:

- By essentially being a browser page you bring in all the browser's keyboard shortcuts in addition to the OS's global keyboard shortcuts. Because a VTT is an Editor application, you really need as many intuitive keyboard shortcuts as possible, and being a web page already takes away most of them from you,
- These kinds of web applications are always clunky and very bulky. As much as web tech has advanced, there's a lot that you can't circumvent. Seeing a VTT trash memory constantly is a very common occurrence. And it comes with unbearable lag,
- You often need a proxy or some kind of server to run and serve the page for the GM and players.
- Web can be limiting in what you can genuinely parallelize efficiently on the client side. If you can divide work and dispatch it cleanly you can do it, but truly having multiple threads working on the same memory without heavy contention can be a nightmare to make happen.
- And then, there's the issue of having to essentially create an entire OS interface inside your own web page for the "multimedia document management" part of the application.

So I wanted to see how much work would it be to make a proper desktop application with efficient memory primitives and a parallelized renderer.

One thing that a video game engine typically needs that a VTT doesn't really need is separate modes for editing and a build. This is a double-edged sword because it means you have to be perfomant in the editor mode, but you also don't need to maintain a different build target with its own properties, doubled data formats, etc...

### This project's approach

#### Memory

"Fat-component" ECS architecture, and heavy use of Arenas, Pools, and Ring Buffers for the usual event-based processing, with a stateful Allocator to allocate and prefault memory in parallel.

We're avoiding std containers and libraries that allocate piecemeal in the standard heap as much as possible. So far, SDL3 is the main exception to this. Every other (such as {fmt}) is planned to be refactored to use our memory primitives at some point.

ECS Components should be rather big, so that each System can work on only a single type of Component. A journaling system will eventually be needed for inter-pass component memory harmonization.

#### Config System

Should be human-readable and ideally not use too many different formats. Currently we only have embedded (compile-time) config values in `config/goop-embedded-configs.jsonc`. Note that all config keys have a suffix indicating the type of data that it's going to become in the application:

- **_u32**: number, std::uint32_t, copied from raw as-is
- **_s32**: number, std::int32_t, copied from raw as-is
- **_size**: number, std::size_t, copied from raw as-is
- **_pow2**: number, std::size_t, copied as 2 to the power of the raw config value
- **_path**: string, const char*, view into loaded/embedded raw buffer, required to end in a `|`, converted to `\0` during loading/embedding for null-terminated c-style strings

Paths are like that because OS filesystem APIs, and in turn cwalk, all require c-style null-terminated strings. For now `|` is a special character and shouldn't be used in the config anywhere but to terminate _path configs, where it is mandatory.

Other types we don't use yet:

- **_name**: string, foundation::Name, short string for identifiers copied into g_NameCentral, guarantees null-termination
- **_utf8**: string, std::string_view, decoded and validated as utf-8 (for escaped characters) into an arena, guaranteed null-terminated
- **_str**: string, std::string_view, view into loaded/embedded raw string, *not null terminated*

User-defined properties should follow a similar format in the future.

#### UI / UX

It's kinda impossible to have a joyful interaction with an application that deals with so much content and tools with just the mouse. Most VTTs use the usual stacking ("floating") window design and those become cumbersome very quickly.

So, taking inspiration from the Niri scrolling desktop environment, we'll ban stacking (floating) "internal windows". Instead, we'll make infinitely horizontally-scrollable "tracks" of views, with the main operation centered around keyboard shortcuts, with a dedicated mode for reorganizing the layout rather than just switching focus / scrolling.

Views can have internal scroll bars, and it should be possible to merge views into a tabbed view in layout mode. Any "pop-ups" should be anchored to a view's side. Modal tools should be kept to a minimum, and should also have a clear visible change both for the mouse cursor as well as for keyboard-based navigation.

Strong undo support is an absolute necessity. This means that we need a command-based action architecture, which also goes well with a point later about networking.

#### Turn Planning for Tactical Games

This is a feature that's missing from most VTTs, but I believe it is actually essential for tactical games. When we play board games with physical media, we can typically plan our turn decently well in advance and the interaction is typically simple and intuitive, you can view the whole table, we interface with physical objects quite homogeneously and intuitively with our hands, and reactions / interruptions are handled relatively naturally.

In a VTT setting, the view is extremely limited, but the controls are heterogeneous, and trying to make them homogeneous by simulating real life doesn't work well. The interface locks you from reifying your planning until it is your turn. Communication isn't as instant, so handling reactions / interruptions takes way longer and is much more bothersome. Some systems interrupt actions with popups automatically, which never works well because it isn't clear who needs to do what for the game to continue, and other systems require players to basically shout and hope the active player stops doing what it's doing before manually rolling back becomes impossible.

To me, the fix for this is a plan+commit model of turns that lets other players interact with the plan to add reactions preemptively, with a grace period before the turn goes through, and a manual pause button for players or GMs who need time to decide whether to use a reaction / interruption or not.

#### Networking

P2P is a must, and with it, some sort of rollback support will probably be needed. Real-time updates aren't particularly important, so those shouldn't be able to affect the actual state of the game. It's the command queue that needs to be fully reversible and deterministic.

#### Dynamic Lighting

This is one of those things that seems to be a priority for most commercial VTTs. It never works well, and I don't think it's particularly useful either. If we ever make it, it's going to be very low in the priority stack! I'd rather implement 3D rendering and tools before this.

## Roadmap

The next steps are, in vague priority order:

- Make the Vulkan renderer actually do dynamic rendering.
- The basic "composer" functionalities - basically most of the Niri-inspired stuff,
    - Which also includes adding a logic thread and properly handling all the relevant SDL window events
- The ECS architecture,
    - Includes playing around with the logic threads, we might need to add some synchronization features to our memory primitives for this to work well
- The Netcode,
    - Might make a little instant chat + jigsaw puzzle (with no completion logic) to validate this step.

That's already enough to occupy me for a very, very long time.

# Contributing

TL;DR: don't. At least not for now.

As you might see this has a very restrictive AGPL-style license for now, out of an excess of safety. I'd like to one day relicense this with a more reasonable one, and that requires having authorship of the whole project to do, or permission from all involved authors.

If you really want to, contact me. But at the baseline, this is still a very personal project for now, and there's a lot I want to do in it before opening it for contributions. What you can do is fork the repo and build something of your own with it! Just keep in mind the license requires you to basically keep the same level of "viral copyleft" restrictions and permissions on your fork.

We're also currently experiencing plenty of rogue LLM-based coding agents contributing slop to a whole slew of projects, and I'd like to avoid that kind of heat and have to deal with the implications of it, personally.

# Dependencies

We use several external open-source libraries, most included as git submodules in `extern/`, but Vulkan is expected to be installed on the system.

## Git Submodules

### Main target

- **cwalk**: Cross-platform filesystem path manipulation
- **constexpr-xxh3**: Constexpr XXH3 64-bit hash (wrapped for constexpr as opposed to consteval)
- **daw_json_link**: Zero-copy JSONC parsing at compilation time for embedded configs
- **fmt**: Modern C++ formatting library
- **glm**: OpenGL Mathematics — GPU-compatible vector/matrix types
- **SDL3**: Cross-platform multimedia (window management, I/O, etc...)
- **stb**: Single-header game dev utilities (in particular, stb_image.h is used by tinygltf)
- **tinygltf**: glTF 2.0 loader/parser
- **unordered_dense**: dense hash maps
- **vma** Vulkan Memory Allocator
- **volk**: Vulkan function loader and utilities (its pinned version must match your Vulkan version)

### Tests target

- **Catch2**: Testing framework
- **trompeloeil**: C++ mocking framework (currently unused)

## System Dependencies

- **Vulkan SDK**: Cross-platform GPU API. The following components are required:
  - `shaderc_combined`: GLSL/HLSL to SPIR-V compiler library
  - `glslang`: GLSL reference compiler (backend for shaderc)
  - `SPIRV-Tools`: SPIR-V assembler, disassembler, optimizer, and validator

# Building and Running

## Prerequisites

- git
- CMake 4.4+
- Clang (currently required, though g++ might work. MSVC won't work yet due to #embed)
- Vulkan SDK and drivers installed on your system.

This project has currently only been tested on Linux.

## Setup

This project uses git submodules for several dependencies. Before building, run:

```bash
git submodule update --init --recursive
```

Note that we vendor the volk library for cross-compatibility of the include paths. The pinned version is set to align with the latest Vulkan version at the time of writing, but if you happen to have a different version, you should checkout the matching volk version as well.

TODO: a build script should do that automatically

## Build

```bash
cmake --build .
```

## Run

```bash
./bin/goop
```

## Testing

```bash
cmake --build . -DBUILD_TESTING=ON
ctest
```

# LICENSE

Copyright (c) 2026 Lune Felipe Angelini

Licensed under GNU Affero General Public License as stated in the [LICENSE](LICENSE):

```text
Copyright (c) 2026 Lune Felipe Angelini

This program is free software: you can redistribute it and/or modify it under
the terms of the GNU Affero General Public License as published by the Free
Software Foundation, either version 3 of the License, or (at your option) any
later version.

This program is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
details.

You should have received a copy of the GNU Affero General Public License along
with this program. If not, see https://www.gnu.org/licenses/
```
