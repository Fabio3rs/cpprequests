// Header consumer for cxx_execute (or any compiler driven by pkg-config):
//
//   cxx_execute --package=cpprequests http_get.cpp [URL]
//   cxx_execute --auto-link http_get.cpp [URL]     # DEB install, see README
//
// Equivalent without cxx_execute:
//   c++ -std=c++20 http_get.cpp $(pkg-config --cflags --libs cpprequests)
#include "CppRequests.hpp"

#include <chrono>
#include <iostream>

int main(int argc, char **argv) {
    const char *url = argc > 1 ? argv[1] : "https://httpbin.org/get";
    HttpRequest client;
    auto resp = client.request(
        HttpMethod::GET, url,
        RequestArgs::Timeout{std::chrono::milliseconds{10000}},
        RequestArgs::Accept{MediaType::JSON});
    std::cout << "cpprequests " << CPPREQUESTS_VERSION_STRING << ": GET " << url
              << " -> " << resp.status << "\n";
    return resp.ok() ? 0 : 1;
}
