# Building and Running

## Prerequisites
- CMake 4.0+
- A C++23 compatible compiler (GCC, Clang, or MSVC)
- Vulkan SDK and drivers installed on your system.

## Setup
This project uses git submodules for several dependencies. Before building, run:

```bash
git submodule update --init --recursive
```

## Build
```bash
cmake --build .
```

## Run
```bash
./bin/goop
```

## Testing
To run tests, enable `BUILD_TESTING`:

```bash
cmake --build . -DBUILD_TESTING=ON
ctest
```

# Dependencies
This project utilizes several external libraries. Most are included as git submodules within the `extern/` directory, while others are expected to be installed on the system.

## Git Submodules
- **fmt**: Modern C++ formatting library.
- **SDL**: Cross-platform development library for multimedia and graphics.
- **Catch2** (Testing only): Lightweight testing framework.
- **trompeloeil** (Testing only): C++ mocking framework.

## System Dependencies
- **Vulkan**: Cross-platform graphics and compute API.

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
