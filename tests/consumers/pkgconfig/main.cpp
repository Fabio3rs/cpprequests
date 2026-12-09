// Built with: c++ -std=c++20 main.cpp $(pkg-config --cflags --libs cpprequests)
// (or cpprequests-poco with -DPREFER_POCO).
#include "CppRequests.hpp"

#include "../common/api_smoke.hpp"

#if !defined(CPPREQUESTS_CONFIG_HPP)
#error "cpprequests_config.hpp was not found through pkg-config's include path"
#endif

int main() {
#ifdef PREFER_POCO
    return run_api_smoke<HttpRequest>("pkg-config/poco");
#else
    return run_api_smoke<HttpRequest>("pkg-config/curl");
#endif
}
