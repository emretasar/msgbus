# Msgbus

A small C++20 publish/subscribe message broker. Clients connect over TCP, subscribe
to topics and publish messages; subscribers register callbacks that run when a
message arrives on one of their topics.

Built with CMake and tested with GoogleTest.

## Prerequisites

- CMake 3.25 or newer
- A C++20 compiler. The default on Windows is **MinGW-w64 GCC 11+**, for example from
  [MSYS2](https://www.msys2.org/) (`pacman -S mingw-w64-ucrt-x86_64-toolchain`) or
  [WinLibs](https://winlibs.com/). Its `bin` folder (e.g. `C:\msys64\ucrt64\bin`) must be
  on `PATH` so `g++`, `gcc` and `mingw32-make` are found.
  Visual Studio 2022 (MSVC), and GCC or Clang on Linux, work too.
- Internet access the first time you configure. The dependencies are downloaded into the
  build folder, each pinned to a release: spdlog, standalone Asio, CLI11 and GoogleTest
  (see `src/CMakeLists.txt`, `apps/CMakeLists.txt`, `tests/CMakeLists.txt`)

Check the tools from PowerShell or cmd:

```powershell
g++ --version
mingw32-make --version
cmake --version
```

## Build, test, run

On Windows with MinGW (default):

```powershell
cmake --preset mingw-debug                # configure (once)
cmake --build --preset mingw-debug        # build
ctest --preset mingw-debug                # run the tests
.\build\mingw-debug\bin\msgbus_app.exe
```

Use `mingw-release` instead of `mingw-debug` for an optimized build. With MinGW the
GCC runtime is linked statically, so the `.exe` files run without extra DLLs.

With Visual Studio 2022 (MSVC):

```powershell
cmake --preset vs2022
cmake --build --preset vs2022-debug
ctest --preset vs2022-debug
.\build\vs2022\bin\Debug\msgbus_app.exe
```

On Linux (needs Ninja: `sudo apt install ninja-build`):

```bash
cmake --preset ninja-debug
cmake --build --preset ninja-debug
ctest --preset ninja-debug
./build/ninja-debug/bin/msgbus_app
```

Run `cmake --list-presets` to see every preset. The `*-release` presets build an
optimized version, and the `*-asan` presets turn on AddressSanitizer to catch memory
bugs such as use-after-free and out-of-bounds access.

**AddressSanitizer and MinGW:** MinGW GCC does not ship the sanitizer runtime, so
there is no `mingw-asan` preset, and turning on the option with MinGW only prints a
warning. To hunt memory bugs, use `vs2022-asan` (MSVC) or `ninja-asan` on Linux/WSL.

You can also open the folder in VS Code with the CMake Tools extension (pick a
`mingw-*` preset) or in Visual Studio (File > Open > Folder). Both read `CMakePresets.json`.

## Everyday workflow (MinGW)

You do not run all of the commands above every time.

| When | Command |
| --- | --- |
| Once per build folder: the first time, or after deleting `build\` | `cmake --preset mingw-debug` |
| Every time you change code | `cmake --build --preset mingw-debug` |
| Run the program | `.\build\mingw-debug\bin\msgbus_app.exe` |
| When you want to run the tests | `ctest --preset mingw-debug` |

- Configure does not need to be repeated after editing a `CMakeLists.txt`: the next
  `cmake --build` notices the change and re-configures automatically.
- The build step also rebuilds the tests, but only `ctest` runs them.
- For a clean start, delete the `build\mingw-debug` folder and configure again.
- Use `mingw-release` in place of `mingw-debug` for an optimized build. It has its own
  folder, so it needs its own configure the first time.

## Layout

```
CMakeLists.txt         project name, version, C++ standard and options
CMakePresets.json      configure / build / test presets
cmake/                 helper modules (warnings, sanitizers, layering check)
docs/                  design, plan, decisions (ADRs) and the MVP task list
include/msgbus/<layer>/  headers of each layer, included as "msgbus/<layer>/<file>.hpp"
src/common/            msgbus_common:   ids, Message, errors, names, logging
src/protocol/          msgbus_protocol: frames, buffers, codec        (-> common)
src/net/               msgbus_net:      Connection, TcpServer          (-> protocol)
src/broker/            msgbus_broker:   the broker                     (-> net)
src/client/            msgbus_client:   the client library             (-> net)
learning/              msgbus_learning: C++ exercises (Buffer), not part of the broker
apps/                  executables (main.cpp is a demo until msgbusd arrives)
tests/unit/<layer>/    unit tests, one folder per layer
tests/integration/     in-process broker + real clients
tests/support/         helpers shared by tests
scripts/               rename.ps1 / rename.sh for starting a new project
```

Each layer is its own static library: `.cpp` files in `src/<layer>/`, headers in
`include/msgbus/<layer>/`. Always include with the layer name, e.g.
`#include "msgbus/common/logging.hpp"`. A layer may only include from itself and the
layers below it (the arrows above). The `layering` test fails, with file and line, if
an include breaks that rule. Add new `.cpp` files to the `CMakeLists.txt` in the same
`src/` folder, and new tests to `tests/CMakeLists.txt`. All tests build into one
`msgbus_tests` executable.

## Library layers

The code is split into layered static libraries (design.md §3.2). An arrow means
"links to and may include". A layer never includes anything from a layer above it.

```mermaid
flowchart BT
    subgraph apps ["Executables"]
        msgbusd["msgbusd<br/>(broker, T22)"]
        cli["msgbus-cli<br/>(T29)"]
    end

    broker["<b>msgbus_broker</b><br/>Broker, Session, TopicRouter,<br/>BrokerServer"]
    client["<b>msgbus_client</b><br/>Client (public API),<br/>CallbackDispatcher"]
    net["<b>msgbus_net</b><br/>Connection, TcpServer"]
    protocol["<b>msgbus_protocol</b><br/>Frame, Codec, FrameReader,<br/>BufferWriter / BufferReader"]
    common["<b>msgbus_common</b><br/>ids, Message, errors,<br/>name validation, logging"]

    spdlog[("spdlog")]
    asio[("Asio")]
    cli11[("CLI11")]

    msgbusd --> broker
    cli --> client
    broker --> net
    client --> net
    net --> protocol
    protocol --> common

    common -.-> spdlog
    net -.-> asio
    msgbusd -.-> cli11
    cli -.-> cli11
```

Solid arrows are our own libraries; dotted arrows are third-party dependencies.
Because every link is `PUBLIC`, a layer also gets everything below it: `msgbus_broker`
can use Asio, spdlog and the protocol types without listing them again.

The same rules as a table (the `layering` test enforces the "may include" column):

| Library | Folder | Links to | May include `msgbus/...` from | Third-party |
| --- | --- | --- | --- | --- |
| `msgbus_common` | `src/common/` | – | `common` | spdlog |
| `msgbus_protocol` | `src/protocol/` | common | `common`, `protocol` | – |
| `msgbus_net` | `src/net/` | protocol | `common`, `protocol`, `net` | Asio |
| `msgbus_broker` | `src/broker/` | net | `common`, `protocol`, `net`, `broker` | (Asio via net) |
| `msgbus_client` | `src/client/` | net | `common`, `protocol`, `net`, `client` | (Asio via net) |

`msgbus_broker` and `msgbus_client` sit side by side: neither may include the other.
They share only what is below them (the protocol and the networking code).

## Options

| Option | Default | Meaning |
| --- | --- | --- |
| `msgbus_BUILD_TESTS` | ON when top-level | Build the tests |
| `msgbus_BUILD_APPS` | ON when top-level | Build the executables in `apps/` |
| `msgbus_WARNINGS_AS_ERRORS` | OFF | Fail the build on any warning |
| `msgbus_ENABLE_ASAN` | OFF | AddressSanitizer (the `*-asan` presets turn it on; not available with MinGW) |

Example: `cmake --preset mingw-debug -Dmsgbus_WARNINGS_AS_ERRORS=ON`

## Logging

Msgbus logs with [spdlog](https://github.com/gabime/spdlog) (downloaded at configure
time, like GoogleTest). Include `"msgbus/common/logging.hpp"`, call
`msgbus::tools::log::init()` once at the start of `main()`, then use `spdlog::info(...)`,
`spdlog::debug(...)`, `spdlog::warn(...)`, `spdlog::error(...)` anywhere. Messages use `{}` placeholders: `spdlog::info("size is {}", n);`

- Output goes to the console (colored) and to `logs\msgbus.log`, relative to the folder
  you run the program from. The file rotates at 5 MB and keeps 3 old files.
- Default level: `debug` in Debug builds, `info` in Release builds.
- Override it without rebuilding: `$env:SPDLOG_LEVEL="trace"` (PowerShell) or
  `set SPDLOG_LEVEL=warn` (cmd). Levels: trace, debug, info, warn, error, critical, off.

## Formatting

`.clang-format` holds the formatting rules and `.editorconfig` the basic editor
settings. Visual Studio and VS Code use both automatically. From the command line:
`clang-format -i src/**/*.cpp include/**/*.hpp`.

## Troubleshooting

- **C++20 errors, or `g++` 6.3 / "MinGW.org" in `g++ --version`**: that is the old
  32-bit MinGW, which cannot compile C++20. Install a MinGW-w64 GCC 11 or newer
  (WinLibs or MSYS2 UCRT64) and put its `bin` folder first on `PATH`.
- **`AsioSmoke` tests fail, or link errors about `WSAStartup` / `AcceptEx`**: the Winsock
  libraries (`ws2_32`, `mswsock`) aren't linked. Link through `asio::asio` (or
  `msgbus::net`) instead of adding Asio's include folder by hand.
- **A dependency download (e.g. GoogleTest) fails with a TLS error such as "no trust anchors"**: the
  `cmake.exe` bundled with some MinGW packages cannot verify HTTPS certificates. Use
  the official CMake from [cmake.org](https://cmake.org/download/) (check which one runs
  with `where cmake`), or point CMake at a certificate bundle:
  `cmake --preset mingw-debug -DCMAKE_TLS_CAINFO=C:/path/to/cacert.pem`
  (download `cacert.pem` from [curl.se/docs/caextract.html](https://curl.se/docs/caextract.html)).
  Delete the build folder before trying again.
- **`Makefile: No such file or directory`** (or "could not find build directory"): you
  ran `cmake --build` before configuring. Run `cmake --preset mingw-debug` first.
- **`g++`, `gcc` or `mingw32-make` not found**: MinGW's `bin` folder is not on `PATH`.
  Add it (e.g. `C:\mingw64\bin`), then open a new terminal.

## Starting a new project from the template

1. Copy the `CppProjectTemplate` folder and give the copy your project's folder name.
2. Inside the copy, run the rename script with the new name (lowercase, `_` allowed):

   ```powershell
   .\scripts\rename.ps1 -Name msgbus
   # if scripts are blocked:
   powershell -ExecutionPolicy Bypass -File .\scripts\rename.ps1 -Name msgbus
   ```

   It replaces the template's placeholder name in the CMake files, presets, namespace,
   README and include folder, and deletes any `build/` folder that was copied along.
