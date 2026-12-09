// Pure module consumer: no cpprequests header is included.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

import cpprequests;

// api_smoke.hpp prints the version through this macro.
#define CPPREQUESTS_VERSION_STRING cpprequests::config::version
#include "api_smoke.hpp"

int main() {
    static_assert(cpprequests::config::has_curl);
    using namespace RequestArgs;

    // Overloads and templates resolve as with the headers.
    CurlHttpRequest client;
    client.setTimeout(std::chrono::milliseconds{1500}).setTimeout(2L);
    auto bearer = RequestModifiers::BearerAuth{"token"};
    bearer(client);
    WithCurl native{[](CURL *) {}};
    (void)native;
    StopToken stop{};
    (void)stop;
    CONSUMER_CHECK(classifyCurlCode(static_cast<CURLcode>(0)) ==
                   TransportErrorCategory::None);

    static_assert(cpprequests::config::has_json == CONSUMER_HAS_JSON);
#if CONSUMER_HAS_JSON && !defined(CONSUMER_GCC14_MODULE_LIMITS)
    // nlohmann::json is re-exported when the variant has it.
    nlohmann::json payload = {{"model", "test"}};
    Json body{payload};
    CONSUMER_CHECK(body.body.find("model") != std::string::npos);
#endif
    return run_api_smoke<HttpRequest>("modules/import_only");
}
