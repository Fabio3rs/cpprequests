// Module-based translation unit of the mixed_tus program. The functions
// defined in mixed_header_tu.cpp take and return the module's types: they
// must be the same entities (same layout, same mangled names, one definition).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

import cpprequests;

#define CPPREQUESTS_VERSION_STRING cpprequests::config::version
#include "api_smoke.hpp"

const void *header_tu_ok_address();
const void *header_tu_json_type_address();
HttpResponse header_tu_make_response();
int header_tu_feed(SseParser &parser, std::string_view chunk);
int header_tu_request_status(CurlHttpRequest &client, const std::string &url);

int main() {
    // inline variables: one object shared by both kinds of TU.
    CONSUMER_CHECK(header_tu_ok_address() == &HttpStatus::OK);
    CONSUMER_CHECK(header_tu_json_type_address() == &MediaType::JSON);

    const HttpResponse response = header_tu_make_response();
    CONSUMER_CHECK(response.status == HttpStatus::CREATED);
    CONSUMER_CHECK(response.retryAfter() == std::chrono::seconds{7});
    CONSUMER_CHECK(response.headerValues("retry-after").size() == 1);

    int events = 0;
    SseParser parser{[&](const SseEvent &ev) {
        events += ev.data == "x" ? 1 : 100;
    }};
    CONSUMER_CHECK(header_tu_feed(parser, "data: x\n\n") == 0);
    CONSUMER_CHECK(events == 1);

    if (const char *url = std::getenv("CPPREQUESTS_TEST_URL")) {
        CurlHttpRequest client;
        CONSUMER_CHECK(header_tu_request_status(client, url) == HttpStatus::OK);
    }
    return run_api_smoke<CurlHttpRequest>("modules/mixed_tus");
}
