# CppRequests

Modern C++20 HTTP client library with a composable variadic-argument API, RAII resource management, streaming/SSE support, and selectable **libcurl** (default) and **POCO** backends.

## Backend Selection

Include [`include/CppRequests.hpp`](include/CppRequests.hpp):
- Default backend: `CurlHttpRequest` (`HttpRequest` / `RequestArgs`).
- POCO backend: define `PREFER_POCO` before including `CppRequests.hpp` (requires `CPPREQUESTS_ENABLE_POCO=ON`).

## Requirements

| | Conventional library | C++20 named modules |
| --- | --- | --- |
| C++ | C++20 | C++20 |
| CMake | 3.18+ | 3.28+ to build, 3.28.4+ to import ([details](docs/modules.md#requirements)) |
| Compilers | Any C++20 compiler (validated: GCC 13, 14; Clang 18, 20, 23) | Clang 16+ (validated 18, 20, 23), GCC 14+ with [limitations](docs/modules.md#gcc-14-limitations) |
| Dependencies | libcurl 7.85+ (required), POCO (optional: Foundation, Net, NetSSL, Crypto, JSON), nlohmann/json (optional) | same |

On Debian/Ubuntu: `apt install libcurl4-openssl-dev nlohmann-json3-dev libpoco-dev`.

## Using cpprequests

| Mode | Entry point |
| --- | --- |
| Sub-project | `add_subdirectory` / `FetchContent` → `cpprequests::cpprequests` |
| Installed, CMake | `find_package(cpprequests)` → `cpprequests::cpprequests`, `cpprequests::modules` |
| Installed, other build systems | `pkg-config cpprequests` / `cpprequests-poco` |
| Named modules | `import cpprequests;` / `import cpprequests.poco;` ([docs/modules.md](docs/modules.md)) |
| Scripts | `cxx_execute --package=cpprequests` (or `--auto-link`) |
| Distribution packages | CPack DEB / TGZ / ZIP (`libcpprequests-dev`) |

### As a sub-project

The library is self-contained and exposes `cpprequests::cpprequests`. When it is consumed as a sub-project, its warnings, sanitizers, examples, tests and install rules are scoped to its own targets and default to `OFF`.

```cmake
add_subdirectory(vendor/cpprequests SYSTEM)

target_link_libraries(my_app PRIVATE cpprequests::cpprequests)
```

With `FetchContent`:

```cmake
include(FetchContent)
FetchContent_Declare(
    cpprequests
    GIT_REPOSITORY https://github.com/Fabio3rs/cpprequests.git
    GIT_TAG main
)
FetchContent_MakeAvailable(cpprequests)
target_link_libraries(my_app PRIVATE cpprequests::cpprequests)
```

### Building and installing

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCPPREQUESTS_ENABLE_SANITIZERS=OFF -DCPPREQUESTS_BUILD_TESTS=OFF
cmake --build build
cmake --install build --prefix /opt/cpprequests      # or a staging dir; relocatable
```

Or use the presets (CMake 3.25+), which build into `build/<preset>`:

| Preset | Purpose |
| --- | --- |
| `dev` | Debug, ASan + UBSan, tests and examples (workflow: configure, build, test) |
| `release` / `release-shared` | Optimised static / shared library with tests |
| `modules` | `release` plus the named modules (CMake 3.28+, Ninja) |
| `package` / `package-modules` | Release, prefix `/usr`, no tests or sanitizers; workflow runs CPack (DEB + TGZ) |

```bash
cmake --workflow --preset dev
cmake --workflow --preset package-modules   # → build/package-modules/libcpprequests-dev_*.deb, *.tar.gz
```

The library is **static by default**. Pass `-DBUILD_SHARED_LIBS=ON` (top level) or `-DCPPREQUESTS_BUILD_SHARED=ON` for `libcpprequests.so.0.1`. The SONAME carries the minor version while the version is 0.x, and the CMake package accepts the same minor version (`SameMinorVersion`). Static archives are built as PIC, so they can be linked into shared objects.

Installed layout (GNUInstallDirs):

```
include/cpprequests/              headers + generated cpprequests_config.hpp
lib/libcpprequests.{a,so*}
lib/cmake/cpprequests/            CMake package
lib/pkgconfig/cpprequests.pc      (+ cpprequests-poco.pc when built with POCO)
lib/cpprequests.modules.json      \
lib/libcpprequests-modules*.a      } only with CPPREQUESTS_BUILD_MODULES=ON
share/cpprequests/modules/*.cppm  /
share/doc/cpprequests/            README, LICENSE
```

Headers are included as `#include "CppRequests.hpp"`; the include directory is `include/cpprequests`. `cpprequests_config.hpp` records the variant (`CPPREQUESTS_VERSION_STRING`, `CPPREQUESTS_HAS_POCO`, `CPPREQUEST_ENABLE_NLOHMANN_JSON`, `CPPREQUESTS_SHARED_LIBRARY`, and the `cpprequests::config` constants). Every CMake and pkg-config consumer gets it automatically. To use the raw `include/` directory without CMake, define `CPPREQUESTS_NO_CONFIG_HEADER` and pass the feature macros yourself.

### `find_package`

```cmake
find_package(cpprequests 0.1 CONFIG REQUIRED)            # COMPONENTS poco json modules modules_poco
target_link_libraries(my_app PRIVATE cpprequests::cpprequests)
```

The package locates its dependencies with `find_dependency` (CURL; POCO and nlohmann_json only when the installed variant uses them). It also reports the variant in `cpprequests_SHARED`, `cpprequests_HAS_POCO`, `cpprequests_HAS_JSON`, `cpprequests_HAS_MODULES` and `cpprequests_MODULES_MANIFEST`. Requesting a component the installed variant lacks (for example `COMPONENTS poco` on a build without POCO) fails `find_package` with a message naming the missing component. The conventional package needs neither CMake 3.28 nor module support, even when modules are installed.

### pkg-config

```bash
c++ -std=c++20 app.cpp $(pkg-config --cflags --libs cpprequests)
c++ -std=c++20 -DPREFER_POCO app.cpp $(pkg-config --cflags --libs cpprequests-poco)
pkg-config --variable=has_poco cpprequests       # has_curl has_poco has_json has_modules: yes/no
pkg-config --variable=library_type cpprequests   # static / shared
```

- The `.pc` files are relocatable (`prefix=${pcfiledir}/...`). Set `-DCPPREQUESTS_PKGCONFIG_RELOCATABLE=OFF` for an absolute prefix.
- Dependencies appear in `Requires` only when their own `.pc` file existed at configure time (libcurl, nlohmann_json). Otherwise their flags are written out in link order. POCO ships no `.pc`, so `cpprequests-poco.pc` lists its flags and libraries directly.
- Static linking (`pkg-config --static --libs`) also needs the `-dev` packages of everything in libcurl's `Libs.private` (ssl, nghttp2, brotli, …). Many systems install only part of them, so prefer the shared libcurl.
- Module variables (`cxx_modules_manifest`, `cxx_module_cpprequests`, …) are described in [docs/modules.md](docs/modules.md#pkg-config-variables).

### C++20 named modules

```cpp
import cpprequests;          // HttpRequest, RequestArgs, constants, cpprequests::config, nlohmann::json
// import cpprequests.poco;  // PocoHttpRequest, PocoRequestArgs

int main() {
    HttpRequest client;
    auto resp = client.request(HttpMethod::GET, "https://httpbin.org/get",
                               RequestArgs::Timeout{std::chrono::milliseconds{5000}});
}
```

Build them with `-DCPPREQUESTS_BUILD_MODULES=ON` (or the `modules` preset), then link `cpprequests::modules`. The modules re-export the header API, so headers and modules share one implementation and can be mixed in one program. Requirements, GCC 14 limitations, using the modules without CMake, and the manifest format are covered in [docs/modules.md](docs/modules.md).

### cxx_execute

[cxx_execute](https://github.com/Fabio3rs/cxx_execute) runs a C++ file as a script, using pkg-config for its dependencies. Two examples live in [`examples/cxx_execute/`](examples/cxx_execute/):

```bash
cxx_execute --package=cpprequests examples/cxx_execute/http_get.cpp
cxx_execute --auto-link examples/cxx_execute/http_get.cpp
cxx_execute --modules --package=cpprequests \
    --source="$(pkg-config --variable=cxx_module_cpprequests cpprequests)" \
    examples/cxx_execute/http_get_module.cpp
```

- `--package=cpprequests` works with any install found through `PKG_CONFIG_PATH`.
- `--auto-link` maps the included header to its owning dpkg package, then to that package's `.pc` file. It therefore needs the DEB package installed, and it resolves only a package built **without POCO**. With POCO, `cpprequests.pc` and `cpprequests-poco.pc` both declare the include directory, and cxx_execute asks for `--package` instead of guessing.
- `--modules` builds only the interfaces it is given. cxx_execute reads the standard library's module manifest but not third-party ones, so pass the installed interface with `--source`.

`tests/consumers/run_cxx_execute_tests.sh --prefix DIR [--modules] [--auto-link]` runs these examples.

### Packages

With `CPPREQUESTS_INSTALL=ON`, CPack produces `libcpprequests-dev`:

- **DEB** where `dpkg-deb` exists. `Depends` covers libcurl, plus nlohmann-json3-dev and libpoco-dev when the variant uses them; override it with `CPPREQUESTS_DEB_DEPENDS`. Shared builds use shlibdeps.
- **TGZ** on every platform, **ZIP** on Windows.
- Each package describes its variant in its description. The maintainer is `CPPREQUESTS_PACKAGE_CONTACT`.
- Builds with sanitizers enabled get no packaging rules. The `package*` presets disable sanitizers.

```bash
cmake --workflow --preset package
sudo apt install ./build/package/libcpprequests-dev_0.1.0_amd64.deb
```

`tests/packaging/test_deb_in_container.sh <deb>` installs a package in a disposable `ubuntu:24.04` container, runs the external consumers (`MODULES=1` adds clang-18 module consumers, `CXX_EXECUTE=...` adds cxx_execute), removes the package and checks that no files are left behind.

### CMake options

| Option | Default (top level / sub-project) | Description |
| --- | --- | --- |
| `CPPREQUESTS_ENABLE_POCO` | `ON` | POCO backend (used when found) |
| `CPPREQUESTS_ENABLE_JSON` | `ON` | `nlohmann/json` helpers (used when found) |
| `CPPREQUESTS_BUILD_SHARED` | `BUILD_SHARED_LIBS` / `OFF` | Shared instead of static library |
| `CPPREQUESTS_BUILD_MODULES` | `OFF` | Named modules `cpprequests`, `cpprequests.poco` (CMake 3.28+, Ninja/VS) |
| `CPPREQUESTS_INSTALL` | `ON` / `OFF` | Install rules, CMake/pkg-config metadata, CPack |
| `CPPREQUESTS_PKGCONFIG_RELOCATABLE` | `ON` | `.pc` prefix relative to `${pcfiledir}` |
| `CPPREQUESTS_BUILD_TESTS` | `ON` / `OFF` | GoogleTest suite |
| `CPPREQUESTS_ENABLE_SANITIZERS` | `ON` / `OFF` | ASan + UBSan on cpprequests targets |
| `CPPREQUESTS_BUILD_EXAMPLES` | `ON` / `OFF` | `src/main.cpp` example binary |

Cache paths: `CPPREQUESTS_CMAKE_INSTALL_DIR`, `CPPREQUESTS_PKGCONFIG_INSTALL_DIR`, `CPPREQUESTS_MODULE_INSTALL_DIR`. Packaging: `CPPREQUESTS_PACKAGE_CONTACT`, `CPPREQUESTS_DEB_DEPENDS`.

### Build infrastructure

Each concern lives in its own file. The same layout can be reused in other repositories:

| File | Role |
| --- | --- |
| `CMakeLists.txt` | Targets, options, dependency discovery |
| `cmake/cpprequests_config.hpp.in` | Generated variant header |
| `cmake/CppRequestsInstall.cmake` | install(), exported targets, package config + version |
| `cmake/cpprequestsConfig.cmake.in` | `find_package` entry: dependencies, components, module targets |
| `cmake/CppRequestsPkgConfig.cmake`, `cmake/*.pc.in` | `.pc` generation from the targets' usage requirements |
| `cmake/CppRequestsModules.cmake` | Module targets, `FILE_SET CXX_MODULES`, manifest |
| `cmake/CppRequestsPackaging.cmake` | CPack metadata |
| `CMakePresets.json` | dev / release / modules / packaging presets |
| `tests/consumers/` | External consumers (find_package, pkg-config, modules, cxx_execute) built out of tree against an install |

### Known limitations

- **GCC 14 and modules:** see [docs/modules.md](docs/modules.md#gcc-14-limitations). Clang is recommended for module consumers.
- **CMake 3.28.0–3.28.3** (Ubuntu 24.04 ships 3.28.3) cannot import the installed modules. `find_package` then omits `cpprequests::modules`. Compile the interface directly (pkg-config) or use a newer CMake.
- **POCO 1.11 + Clang + C++20** (Ubuntu 24.04): `Poco/Format.h` makes an unqualified `format()` call that is ambiguous with `std::format`. This is a POCO header problem that affects any C++20 Clang user of that POCO version. The libcurl backend and GCC are unaffected.
- **POCO + CMake < 3.22:** POCO's `Poco::JSON` target requires a C feature. C++-only consumers on such CMake versions must `enable_language(C)`.
- **Macros and modules:** `import cpprequests;` does not provide macros (`CPPREQUESTS_VERSION_STRING`, `CURLOPT_*`). Use `cpprequests::config` and include `<curl/curl.h>` for `WithCurl`.

## Backend Capabilities

| Feature | libcurl (`CurlHttpRequest`) | POCO (`PocoHttpRequest`) |
| --- | --- | --- |
| HTTP/HTTPS (`GET`, `POST`, `PUT`, `PATCH`, `DELETE`) | Yes | Yes |
| `Json`, `RawData`, `Form`, `Multipart` (`Field`, `Fields`, `File`, `Files`, `Memory`) | Yes | Yes |
| `Timeout`, `ConnectTimeout` (ms) | Yes | Yes |
| `LowSpeedTimeout`, `IdleTimeout` (upload & download progress) | Yes | — |
| `OnData`, `OnSse`, `OnHeaders`, `SaveToStream`, `SaveToFile`, `MaxResponseSize` | Yes | Yes |
| `StopToken` (`std::stop_token`) | Yes | — |
| `Proxy` (`http://`, `https://`, `socks5://`, `Proxy{""}`) | Yes | HTTP proxy only |
| `CaInfo`, `Cert`, `Key`, `VerifySsl` | Yes | — |
| `WithCurl` native escape hatch | Yes | — |
| Safe `FollowRedirects` (disabled by default, cross-origin stripping, no HTTPS→HTTP downgrade) | Yes | Yes |
| Structured `TransportErrorCategory` (`CurlError`) | Yes | Throws `std::runtime_error` |
| Repeated response headers (`HttpResponse::headerValues`) | Yes | Yes |

## Usage Examples

### Basic & JSON Requests

```cpp
#include "CppRequests.hpp"

using namespace RequestArgs;
using namespace std::chrono_literals;

HttpRequest client;
auto resp = client.request(
    "POST",
    "https://api.example.com/v1/embeddings",
    Headers{{{"Authorization", "Bearer " + token}}},
    Json(nlohmann::json{{"model", "text-embedding-3-small"}, {"input", "hello"}}),
    ConnectTimeout{5s},
    Timeout{30s}
);
resp.raiseForStatus();
```

### Persistent Headers & Settings

Headers and defaults configured on the client (`setHeader`, `setTimeout`, `setProxy`, `setCaInfo`, `setVerifySsl`, `setFollowRedirects`) persist across requests, while per-request modifiers (`Headers`, `Timeout`, `Proxy`, `CaInfo`, `VerifySsl`, `FollowRedirects`, `WithCurl`) are isolated to that single call.

Header names are validated as RFC 7230 tokens and values reject control characters. Framing headers (`Content-Type`, `Content-Length`, `Transfer-Encoding`) set by the user are rejected when they conflict with body modifiers (`Multipart`, `Form`, `Json`, or `RawData` with an explicit `contentType`).

### Form (`application/x-www-form-urlencoded`)

```cpp
auto tokenResp = client.request(
    "POST",
    tokenEndpoint,
    Form{
        Field{"grant_type", "authorization_code"},
        Field{"code", code},
        Fields{{{"scope", "read"}, {"scope", "write"}}}
    }
);
```

### Multipart (`Field`, `Fields`, `File`, `Files`, `Memory`)

Allowed with `POST`, `PUT`, and `PATCH` (other methods throw `std::logic_error` before transfer).

```cpp
auto uploadResp = client.request(
    "POST",
    endpoint,
    Multipart{
        Field{"purpose", "assistants"},
        File{.name = "doc", .path = localPath, .filename = "report.pdf", .contentType = "application/pdf"},
        Memory{.name = "audio", .data = wavBytes, .filename = "clip.wav", .contentType = "audio/wav"}
    }
);
```

Use `Memory::from("file", bytesSpan, "data.bin", "application/octet-stream")` to copy from `std::string`, `std::string_view`, `std::span<const std::byte>`, or byte vectors.

### RawData

`RawData` is restricted to byte-like contiguous containers (`char`, `unsigned char`, `std::uint8_t`, `std::byte`). To send the raw byte representation of larger types, pass `std::as_bytes(std::span{values})`. Embedded `'\0'` bytes are preserved; C string literals strip only the single trailing null terminator.

```cpp
std::vector<std::uint32_t> values{1, 2, 3};
client.request("PUT", url, RawData{std::as_bytes(std::span{values}), "application/octet-stream"});
```

### Streaming, SSE, File Downloads, and Cancellation

```cpp
std::stop_source stop;
auto sseResp = client.request(
    "POST",
    endpoint,
    Json(payload),
    ConnectTimeout{5s},
    IdleTimeout{60s},
    Timeout{0s},
    StopToken{stop.get_token()},
    OnSse{[](const SseEvent& ev) {
        if (ev.data == "[DONE]") return StreamControl::Continue;
        std::cout << ev.data << '\n';
        return StreamControl::Continue;
    }}
);
```

- `SaveToStream{ostream}` / `SaveToFile{path}` stream response bytes directly without buffering the entire body in memory.
- `MaxResponseSize{16 * 1024 * 1024}` caps buffered responses.
- `OnHeaders{[](int status, const auto& headers) { ... }}` fires once when final response headers arrive.
- `SseParser` can also be used standalone (`SseParser parser{callback}; parser.feed(chunk);`).

### Proxy, TLS, and Native Escape Hatch

```cpp
auto resp = client.request(
    "GET",
    "https://internal.service/health",
    Proxy{"http://127.0.0.1:8080"},
    CaInfo{"/path/to/ca.pem"},
    Cert{"/path/to/client.pem"},
    Key{"/path/to/client.key"}
);

// Disable proxy (and ignore environment proxy variables):
client.request("GET", url, Proxy{""});

// Temporary libcurl option applied after curl_easy_reset():
client.request("GET", url, WithCurl{[](CURL* h) {
    curl_easy_setopt(h, CURLOPT_USERAGENT, "my-app/1.0");
}});
```

### Redirects

Automatic redirects are **disabled by default** (`FollowRedirects{false}`). When enabled via `FollowRedirects{true, maxRedirects}`:
- Only **same-origin** redirects are allowed by default (`allowCrossOrigin = false`); cross-origin redirects require `FollowRedirects{.enable = true, .allowCrossOrigin = true}`.
- Non-HTTP/HTTPS protocols are blocked.
- HTTPS → HTTP downgrades are blocked by default.
- Cross-origin redirects strip sensitive headers (`Authorization`, `Cookie`, `Proxy-Authorization`, `X-Api-Key`, `Api-Key`, etc.) and never reapply `Params`.
- `301`/`302` (`POST`) and `303` transition to `GET` and drop the request body; any cross-origin redirect that would resend a request body (`301`/`302` `PUT`/`PATCH`, `307`, `308`) is blocked.
- Note: native `WithCurl` callbacks run directly on the `CURL*` handle and can override transport options (including redirect-related libcurl flags), bypassing the library's redirect policy if configured manually.

### Error Handling & `Retry-After`

`CurlError` preserves `code()` (`CURLcode`), `category()` (`TransportErrorCategory`), `httpStatus()`, `headers()`, bounded `errorBody()`, and `partialTransfer()`. `HttpResponse` exposes `retryAfter()` (parsing seconds and HTTP-date), `headerValues(key)` (preserving repeated headers like `Set-Cookie`), `stoppedByCallback`, and `partial`.

CppRequests performs **one transfer per call** (excluding explicit redirects) and does not perform automatic retries; retry policies belong in the caller.

### Ownership, Lifetime, and Concurrency

- All handles (`CURL*`, `curl_slist*`, `curl_mime*`, POCO `PartSource`, `std::ofstream`) are RAII-managed.
- `CurlHttpRequest` configures `CURLOPT_NOSIGNAL = 1L` for multithreaded applications. Independent client instances can execute concurrently across threads without external locking. A single client instance must **not** be shared concurrently across threads or moved while a request is active.

### Custom Modifiers & Multipart Parts

Any callable `void(HttpRequest&)` can act as a request modifier, and any callable `void(Sink&)` can act as a `Multipart` part.

## Building & Running Tests

```bash
# Local test server used by the suite (Flask)
python3 -m venv .venv && .venv/bin/pip install flask
.venv/bin/python tests/testserver.py &

# Configure, build and test (Debug + sanitizers)
cmake --workflow --preset dev
# or: cmake -B build && cmake --build build -j && ctest --test-dir build --output-on-failure

# External consumers against an installed tree (out of the source tree)
cmake --install build/release --prefix /tmp/cpprequests-install
CPPREQUESTS_TEST_URL=http://127.0.0.1:5000/get \
    tests/consumers/run_consumer_tests.sh --prefix /tmp/cpprequests-install [--modules] [--cxx clang++]
```

`run_consumer_tests.sh` copies `tests/consumers/` to a scratch directory and builds:

- the `find_package` consumers (curl, plus POCO when available), which check that the macros match the package variables (`--expect-poco/json/shared/modules`);
- the pkg-config consumers;
- with `--modules`, the module consumers: import only, header and module in different TUs, header and import in one TU, and `cpprequests.poco`, built with CMake and directly through pkg-config.

The script fails if any compile command still references the source tree (`--source-tree`).

Tests share one local server and include timing-sensitive cases. Run `ctest` serially (`-j1`, the default) for reliable results.
