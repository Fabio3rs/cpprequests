// Named-module consumer for cxx_execute. cxx_execute builds modules only from
// units it is given, so pass the installed interface explicitly; pkg-config
// names it:
//
//   cxx_execute --modules --package=cpprequests \
//       --source="$(pkg-config --variable=cxx_module_cpprequests cpprequests)" \
//       http_get_module.cpp [URL]
//
// Link only `pkg-config --libs cpprequests`: the interface object compiled
// here already provides the module initializer, so do not also link
// libcpprequests-modules.a.
#include <chrono>
#include <iostream>

import cpprequests;

int main(int argc, char **argv) {
    const char *url = argc > 1 ? argv[1] : "https://httpbin.org/get";
    HttpRequest client;
    auto resp = client.request(
        HttpMethod::GET, url,
        RequestArgs::Timeout{std::chrono::milliseconds{10000}},
        RequestArgs::Accept{MediaType::JSON});
    // Macros do not cross module boundaries: use cpprequests::config.
    std::cout << "cpprequests " << cpprequests::config::version << " (module): GET "
              << url << " -> " << resp.status << "\n";
    return resp.ok() ? 0 : 1;
}
