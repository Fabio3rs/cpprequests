# CppRequests

Modern C++20 HTTP client library with a composable variadic-argument API, RAII resource management, streaming/SSE support, and selectable **libcurl** (default) and **POCO** backends.

## Backend Selection

Include [`include/CppRequests.hpp`](include/CppRequests.hpp):
- Default backend: `CurlHttpRequest` (`HttpRequest` / `RequestArgs`).
- POCO backend: define `PREFER_POCO` before including `CppRequests.hpp` (requires `CPPREQUESTS_ENABLE_POCO=ON`).

## CMake Integration

When using POCO, enable both C and CXX in the consuming project if the POCO
package exports C compile features. This is required by some POCO packages
with older CMake releases.

CppRequests requires CMake 3.18, a C++20 compiler, and libcurl 7.85 or newer. POCO and nlohmann/json are optional. All consumption modes expose `cpprequests::cpprequests`.

```cmake
add_subdirectory(vendor/cpprequests)

target_link_libraries(my_app PRIVATE cpprequests::cpprequests)
```

With `FetchContent`:

```cmake
include(FetchContent)
FetchContent_Declare(cpprequests SOURCE_DIR "${CPPREQUESTS_SOURCE_DIR}")
FetchContent_MakeAvailable(cpprequests)
target_link_libraries(my_app PRIVATE cpprequests::cpprequests)
```

Set `CPPREQUESTS_SOURCE_DIR` to a local checkout for offline builds. For remote FetchContent, use `GIT_REPOSITORY https://github.com/Fabio3rs/cpprequests.git` and set `GIT_TAG` to a commit you have validated.

### Installed package

```sh
cmake -S . -B build -DCPPREQUESTS_ENABLE_SANITIZERS=OFF
cmake --build build --config Release
cmake --install build --config Release --prefix /path/to/prefix
```

Add the prefix to the consumer's `CMAKE_PREFIX_PATH`.

```cmake
find_package(cpprequests 0.1.0 EXACT CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE cpprequests::cpprequests)
```

Version 0.1.0 is the initial package version. Versioned requests use exact matching during early development. The package resolves libcurl and any optional dependencies enabled in the installed build. Keep their packages discoverable after moving the cpprequests prefix.

### CMake Options

| Option | Default (Top-Level / Subproject) | Description |
| --- | --- | --- |
| `CPPREQUESTS_ENABLE_POCO` | `ON` | Enable optional POCO backend |
| `CPPREQUESTS_ENABLE_JSON` | `ON` | Enable optional `nlohmann/json` helpers |
| `CPPREQUESTS_BUILD_TESTS` | `ON` / `OFF` | Build GoogleTest suite |
| `CPPREQUESTS_ENABLE_SANITIZERS` | `ON` / `OFF` | Enable ASan + UBSan on CppRequests targets |
| `CPPREQUESTS_BUILD_EXAMPLES` | `ON` / `OFF` | Build `src/main.cpp` example binary |
| `CPPREQUESTS_INSTALL` | `ON` / `OFF` | Install the library, headers, and CMake package |

Build warnings are private. Sanitizer instrumentation in a static build requires the final executable to link the sanitizer runtimes, so instrumented builds propagate the necessary link options to consumers.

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
# Start local test server
.venv/bin/python tests/testserver.py &

# Configure, build, and run tests
cmake -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```
