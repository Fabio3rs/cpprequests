// Offline checks shared by the external consumer tests. They exercise the
// public API through whatever interface the consumer uses (headers or
// modules) without needing a server; a live request is made only when
// CPPREQUESTS_TEST_URL is set (e.g. http://127.0.0.1:5000/get).
#pragma once

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#define CONSUMER_CHECK(cond)                                                   \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__,        \
                         __LINE__, #cond);                                     \
            std::exit(1);                                                      \
        }                                                                      \
    } while (0)

// GCC 14 cannot see explicit deduction guides through `import` and cannot
// use Memory as a nested-name-specifier there; module consumers built with it
// spell those two constructs explicitly (README, "C++ modules").
#if defined(CONSUMER_USES_MODULES) && defined(__GNUC__) &&                     \
    !defined(__clang__) && __GNUC__ < 15
#define CONSUMER_GCC14_MODULE_LIMITS 1
#endif

// Requires: HttpRequest/RequestArgs (or Curl*), SseParser, HttpStatus, ...
// declared by the includer before this function template is instantiated.
template <class Client> int run_api_smoke(std::string_view label) {
    using namespace RequestArgs;

    CONSUMER_CHECK(HttpStatus::SUCCESS_RANGE.contains(HttpStatus::OK));
    CONSUMER_CHECK(HttpMethod::POST == "POST");
    CONSUMER_CHECK(MediaType::JSON == "application/json");

    HttpResponse response;
    response.status = HttpStatus::NOT_FOUND;
    CONSUMER_CHECK(response.isClientError() && !response.ok());

    int events = 0;
    SseParser parser{[&](const SseEvent &ev) {
        CONSUMER_CHECK(ev.data == "hello");
        ++events;
        return StreamControl::Continue;
    }};
    parser.feed("data: hello\n\n");
    CONSUMER_CHECK(events == 1);

    // Class template argument deduction and constrained constructors.
#ifndef CONSUMER_GCC14_MODULE_LIMITS
    RawData raw{"abc", MediaType::TEXT};
    Multipart multipart{Field{"a", "b"},
                        Memory::from("m", std::string("xyz"), "m.bin")};
#else
    RawData<std::string> raw{"abc", MediaType::TEXT};
    Multipart multipart{Field{"a", "b"},
                        Memory{"m", {'x', 'y', 'z'}, "m.bin", {}}};
#endif
    CONSUMER_CHECK(raw.body.size() == 3);
    (void)multipart;

    Client client;
    client.setHeader("X-Consumer", std::string(label));
    if (const char *url = std::getenv("CPPREQUESTS_TEST_URL")) {
        auto live = client.request(HttpMethod::GET, url, Timeout{std::chrono::milliseconds{5000}},
                                   RequestModifiers::UserAgent{"consumer"});
        CONSUMER_CHECK(live.ok());
        std::printf("%.*s: live GET %s -> %d\n", static_cast<int>(label.size()),
                    label.data(), url, live.status);
    }
    std::printf("%.*s: cpprequests %s OK\n", static_cast<int>(label.size()),
                label.data(), CPPREQUESTS_VERSION_STRING);
    return 0;
}
