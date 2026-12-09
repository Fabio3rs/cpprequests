# C++20 named modules

cpprequests ships two named modules on top of the regular headers:

| Module | Contents | CMake target | pkg-config |
| --- | --- | --- | --- |
| `cpprequests` | libcurl backend (`HttpRequest`, `RequestArgs`, `CurlHttpRequest`, `CurlRequestArgs`), constants, `HttpResponse`, SSE parser, request bodies/modifiers, `cpprequests::config` and, when built with JSON, `nlohmann::json` / `ordered_json` | `cpprequests::modules` | `cpprequests` |
| `cpprequests.poco` | `export import cpprequests;` plus `PocoHttpRequest` and `PocoRequestArgs` | `cpprequests::modules_poco` | `cpprequests-poco` |

`cpprequests.poco` only exists in builds with POCO. It does not redefine `HttpRequest` or `RequestArgs`, so it can be imported together with `cpprequests`. `PREFER_POCO` is a header-only switch and has no effect on the modules.

## Design

- **One implementation.** The interfaces (`modules/*.cppm`) include the public headers in the global module fragment and re-export their names with `export using` declarations, the same approach libc++ uses for `std.cppm`. Every entity stays attached to the global module, so a program can mix `#include "CppRequests.hpp"` and `import cpprequests;` (even in the same TU on Clang) without ODR violations or duplicate symbols. All HTTP code still lives in `libcpprequests`. A module object only defines the module initializer.
- **Explicit inventory.** Each exported name is listed by hand: templates, CTAD (`RawData`, `Multipart`), constants, response, multipart parts, SSE, callbacks, auth, timeouts, cancellation and TLS options. Adding a public name to a header means adding it to the `.cppm` file as well. The in-tree and external module tests (`tests/consumers/common/api_smoke.hpp`) exercise the inventory.
- **No BMIs are installed.** A BMI is only valid for the exact compiler and flags that produced it, so consumers compile the installed interface sources themselves. CMake does this automatically through `cpprequests::modules`. Other build systems compile the interface named by pkg-config or the manifest.
- **Macros are not exported**, which is true of every named module. Use `cpprequests::config::version`, `has_poco`, `has_json` and `shared_library` instead of `CPPREQUESTS_VERSION_STRING` and friends, or include `cpprequests_config.hpp`. The `WithCurl` escape hatch needs `#include <curl/curl.h>` for the `CURLOPT_*` macros.

## Requirements

| | Build the modules | Import the installed modules |
| --- | --- | --- |
| CMake | 3.28+ with Ninja or Visual Studio generators | 3.28.4+. 3.28.0–3.28.3 build the imported BMI without the target's usage requirements and emit duplicate rules when several targets import it. `cpprequestsConfig.cmake` hides `cpprequests::modules` on those versions. |
| Clang | 16+ (validated: 18, 20, 23) | Same, plus `clang-scan-deps` |
| GCC | 14+ (validated: 14.2) | See below |

The conventional library and package keep working with CMake 3.18 and do not need any module support.

### GCC 14 limitations

All of these are GCC 14 compiler bugs. The interfaces use workarounds where one exists:

- With nlohmann/json enabled, importers hit an internal compiler error (inline `nlohmann::json` code in the GMF). The build warns about it. Use Clang, or build with `-DCPPREQUESTS_ENABLE_JSON=OFF` for GCC 14 module users.
- `cpprequests.poco` is not built on GCC < 15 (the interface itself hits an ICE).
- Explicit deduction guides declared in the GMF are not visible to importers. `Multipart` gets an explicit constructor so that CTAD still works. `RawData`, `Multipart` and `WithCurl` are re-exported as alias templates under `RequestArgs`.
- `Memory::from(...)` through `RequestArgs`/`CurlRequestArgs` does not resolve; use `RequestBody::Memory::from`.
- `#include "CppRequests.hpp"` and `import cpprequests;` in the *same* TU are ambiguous. Mixing them in different TUs of one program works.

## Consuming

### CMake (3.28.4+)

```cmake
cmake_minimum_required(VERSION 3.28)
project(app CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(cpprequests 0.1 CONFIG REQUIRED COMPONENTS modules
             OPTIONAL_COMPONENTS modules_poco)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE cpprequests::modules)   # links cpprequests::cpprequests
```

CMake scans `app` and builds the BMI for the consumer's flags. The config sets the imported targets' `CXX_EXTENSIONS` to the consumer's `CMAKE_CXX_EXTENSIONS`. Otherwise CMake would build the BMI as `gnu++20` while a `CMAKE_CXX_EXTENSIONS OFF` consumer compiles as `c++20`, and Clang rejects that mismatch.

In-tree builds (`add_subdirectory`/FetchContent with `-DCPPREQUESTS_BUILD_MODULES=ON`) use the same `cpprequests::modules` target. Because the project's policy floor is 3.18 (CMP0155 is OLD), importers in the same project need `CXX_SCAN_FOR_MODULES ON` unless their own policy settings enable scanning.

### Without CMake (pkg-config)

```bash
iface=$(pkg-config --variable=cxx_module_cpprequests cpprequests)

# Clang
clang++ -std=c++20 $(pkg-config --cflags cpprequests) -x c++-module --precompile "$iface" -o cpprequests.pcm
clang++ -std=c++20 -c cpprequests.pcm -o cpprequests_iface.o
clang++ -std=c++20 -fmodule-file=cpprequests=cpprequests.pcm -c main.cpp -o main.o
clang++ main.o cpprequests_iface.o $(pkg-config --libs cpprequests) -o app

# GCC 14+
g++ -std=c++20 -fmodules-ts $(pkg-config --cflags cpprequests) -x c++ -c "$iface" -o cpprequests_iface.o
g++ -std=c++20 -fmodules-ts -c main.cpp -o main.o
g++ main.o cpprequests_iface.o $(pkg-config --libs cpprequests) -o app
```

Link only `pkg-config --libs`. **Do not also link `libcpprequests-modules*.a`.** Those archives hold the interface objects CMake builds for `cpprequests::modules`, and linking them next to your own interface object would define the module initializer twice. `tests/consumers/run_consumer_tests.sh --modules` runs exactly this sequence.

### cxx_execute

```bash
cxx_execute --modules --package=cpprequests \
    --source="$(pkg-config --variable=cxx_module_cpprequests cpprequests)" \
    examples/cxx_execute/http_get_module.cpp
```

cxx_execute builds the modules of the units it is given and links the `--package` flags. It reads the standard library module manifest (`-print-library-module-manifest-path`) but **not** third-party manifests, so the interface has to be passed with `--source`. See the README for `--package` and `--auto-link` with headers.

## Discovery metadata

### pkg-config variables

`cpprequests.pc` (all builds):

| Variable | Values |
| --- | --- |
| `library_type` | `static` / `shared` |
| `has_curl`, `has_poco`, `has_json`, `has_modules` | `yes` / `no` |

When modules are installed, `cpprequests.pc` also carries:

| Variable | Meaning |
| --- | --- |
| `cxx_modules_manifest` | Path of `cpprequests.modules.json` |
| `cxx_module_dir` | Directory of the installed `.cppm` files |
| `cxx_modules` | Logical module names of this `.pc`, space separated (`cpprequests`) |
| `cxx_module_<name>` | Interface source of module `<name>`, with `.` written as `_` (`cxx_module_cpprequests`) |

`cpprequests-poco.pc` carries `cxx_module_dir`, `cxx_modules=cpprequests.poco` and `cxx_module_cpprequests_poco`. These variable names are a cpprequests convention, not a pkg-config standard. Other projects can reuse them: `cxx_modules` plus one `cxx_module_<name>` per module is enough for a generic tool.

### `lib/cpprequests.modules.json`

This file uses the format of libc++'s `libc++.modules.json` (the file `clang -print-library-module-manifest-path` reports), so tools that already parse that manifest can read it:

```json
{
  "version": 1,
  "revision": 1,
  "modules": [
    {
      "logical-name": "cpprequests",
      "source-path": "../share/cpprequests/modules/cpprequests.cppm",
      "is-interface": true,
      "is-std-library": false,
      "local-arguments": { "include-directories": ["../include/cpprequests"] },
      "_cpprequests": { "pkg-config": "cpprequests", "cmake-target": "cpprequests::modules", "imports": [] }
    }
  ],
  "_cpprequests": {
    "manifest-version": 1, "package-version": "0.1.0", "cxx-standard": 20,
    "library-type": "static", "has-poco": true, "has-json": true,
    "link-note": "..."
  }
}
```

- Paths are relative to the manifest's directory, as in libc++, so the install can be relocated.
- `local-arguments.include-directories` is the only flag the interface itself needs. Dependency flags (libcurl, nlohmann/json, POCO) come from the `pkg-config` entry named in `_cpprequests`.
- `is-std-library` is `false`. Tools that only want the standard library modules skip these entries.
- Keys prefixed with `_cpprequests` are extensions. `manifest-version` versions them independently of the libc++ `version`/`revision`.

Nothing discovers this manifest automatically yet: there is no search path convention for third-party manifests. It is installed so that build tools can be pointed at it through pkg-config (`cxx_modules_manifest`) or the CMake variable `cpprequests_MODULES_MANIFEST`.

## Installed files

```
include/cpprequests/*.hpp                    headers (+ generated cpprequests_config.hpp)
lib/libcpprequests.{a,so*}                   the library
lib/libcpprequests-modules*.a                CMake-only module objects (initializers)
lib/cpprequests.modules.json                 manifest
lib/pkgconfig/cpprequests{,-poco}.pc
lib/cmake/cpprequests/                       config, targets, cpprequestsModulesTargets.cmake, cxx-modules/
share/cpprequests/modules/*.cppm             interface sources
```
