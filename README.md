# ECUService

Portable ECU services extracted from ESP32-ECU-Flasher (`10b8b610298e16a804450dbb8ae453236a35135a`).

The original class names, APIs, request layouts, seed/key algorithms, and LZ4 format are retained:

- `IECUService`, `ECUService_GMCAN`, `ECUService_E38`, `ECUService_E78`, `ECUService_E92`
- `UDS`, including kernel block hashes, erase requests, and raw/LZ4 transfers
- `Kernel::EncodeLZ4Block` and `Kernel::DecodeLZ4Block`
- `CalculateSHA256(data, length)`, returning a 32-byte `std::array`

HTTP handlers, Wi-Fi, hardware initialization, kernel binaries, and the upload/download orchestration in the flasher's `main.cpp` stay in the application. The editor's JavaScript ECUService has not been replaced yet.

## Build and test

Requires CMake 3.30+, Git, and a C/C++17 compiler. The first configure downloads dependencies into the ignored `libs/` directory.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DECUService_build_tests=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`UDS::ProbeKernel()` sends `22 F1 A0` through the configured diagnostic transport.
It returns true only for the programming kernel version 1 response
`62 F1 A0 4D 50 4B 01`. The probe caps the session's response timeout at 250 ms by default. Select
the kernel's CAN bitrate before calling it.

The Google Test cases use an in-memory `ICommunicationService` and a simulated delay; no ECU is needed. They cover SHA-256 known vectors, E38/E78/E92 keys (including five-byte E78 seeds), receive-byte consumption, RAM download ordering, long timeouts, multi-request reads, UDS pending/negative replies, block inventories, compression fallback, compressed transfers, malformed LZ4 input, and callback cleanup. CMake fetches Google Test only when tests are enabled. Each case is registered individually with CTest and appears in the VS Code Testing tab after configuring and building, including in Release builds.

Tests default to disabled, matching EmbeddedIOServices. Enable them with `-DECUService_build_tests=ON`. When disabled, test executables are not built and Google Test is not fetched. The VS Code configuration enables tests explicitly.

## Use from CMake

```cmake
include(FetchContent)
FetchContent_Declare(ECUService
    GIT_REPOSITORY https://github.com/FL0WL0W/ECUService.git
    GIT_TAG main
    GIT_SHALLOW TRUE
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/libs/ECUService)
FetchContent_MakeAvailable(ECUService)
target_link_libraries(your_application PRIVATE ECUService)
```

Until this repository is published, point FetchContent at the local checkout:

```sh
cmake -S your_application -B build \
    -DFETCHCONTENT_SOURCE_DIR_ECUSERVICE=/path/to/ECUService
```

An existing `EmbeddedIOServices` target is reused. Otherwise CMake fetches its `main` branch. Crypto sources are pinned to specific commits: [amosnier/sha-2](https://github.com/amosnier/sha-2/tree/565f65009bdd98267361b17d50cddd7c9beb3e6c) and [kokke/tiny-AES-c](https://github.com/kokke/tiny-AES-c/tree/23856752fbd139da0b8ca6e471a13d5bcc99a08d). Only SHA-256 and AES-128 ECB are built. No ESP-IDF or PSA dependency is required.

Supply the same `EmbeddedIOServices::ICommunicationService*` and millisecond delay callback as before. Calls remain synchronous. The delay callback must let the transport receive replies; a future WebAssembly host will need to yield to browser I/O rather than busy-wait. The transport and delay callback remain application-owned. Serialize requests on each diagnostic connection; the original LZ4 workspace and transfer buffer are shared.

## Changes from the flasher

The implementation changes are limited to portability and small receive/timeout fixes:

- Removed ESP logging dependencies and one diagnostic log.
- Replaced E78's PSA hash/AES calls with the fetched portable implementations, keeping the algorithm and byte order.
- Reused the SHA-256 helper in the flasher's existing block comparison.
- Removed E38's unused ESP binary-symbol kernel copy. The kernel fields and load/run addresses remain; no service method used that allocation.
- Initialized kernel fields, widened GM timeout counters to avoid 8-bit wrap, and passed the requested timeout into its readiness wait.
- Returned consumed byte counts for handled GM/UDS replies so buffered transports do not retain them.
- Checked the NRC response length before reading its third byte in the two security callbacks.

`ECUService_GMCAN::WaitForReadyAndSend` retains its original send-after-readiness-timeout behavior. UDS retains its original synchronous transfer behavior, compression defaults, and timeout policy. This extraction does not add a scheduler, platform abstraction, flashing framework, or WebAssembly bindings.

The source retains the flasher's GPL-3.0 license in `LICENSE`. Dependencies retain their upstream licenses in `libs/`.


## CAN serial BAM

`ECUService_BAM` uses an EmbeddedIOServices `ICANService` to send CAN frames
and receive echoes. Supply a millisecond delay callback that lets the CAN
driver deliver incoming frames while the loader waits. Serialize receive
callbacks with loader calls. A failed download requires a new service instance
and a new BAM session.

`LoadBookEKernel` consumes kernel bytes from a caller-provided reader and
performs one E92 SBL load. The caller selects the baud rate before download
and switches to the kernel's baud rate to confirm readiness after the upload.

## E92 bootloader payloads

The E92 VLE SBL and Book E bridge are in `bootloaders/e92`. The SBL runs at
`0x4000F000` and loads the bridge immediately before the Book E kernel at
`0x40010000`. Clients can include `E92BookELoader.h` for the assembled
payloads. The generated header is checked in, so ordinary ECUService builds
need no PowerPC toolchain.

After editing either assembly source, run `python3 scripts/build_e92_tiny_sbl.py`
from the ECUService checkout. Put the NXP `powerpc-eabivle` tools on PATH or
set `E92_VLE_TOOLCHAIN` to their bin directory. The script regenerates
`include/E92BookELoader.h` and writes the raw binaries to `build/e92-bam-loader`.
