#include "CppRequests.hpp"

#include "api_smoke.hpp"

// The installed cpprequests_config.hpp must agree with the CMake package.
#if defined(CPPREQUESTS_HAS_POCO) != EXPECT_POCO
#error "CPPREQUESTS_HAS_POCO disagrees with cpprequests_HAS_POCO"
#endif
#if defined(CPPREQUEST_ENABLE_NLOHMANN_JSON) != EXPECT_JSON
#error "CPPREQUEST_ENABLE_NLOHMANN_JSON disagrees with cpprequests_HAS_JSON"
#endif
#if CPPREQUESTS_SHARED_LIBRARY != EXPECT_SHARED
#error "CPPREQUESTS_SHARED_LIBRARY disagrees with cpprequests_SHARED"
#endif

int main() {
#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    HttpResponse json;
    json.text = R"({"ok":true})";
    CONSUMER_CHECK(json.json()["ok"].get<bool>());
#endif
#ifdef PREFER_POCO
    return run_api_smoke<HttpRequest>("find_package/poco");
#else
    return run_api_smoke<HttpRequest>("find_package/curl");
#endif
}
