// Headers and `import cpprequests;` in one translation unit. Every name is
// reachable twice (header declaration, module using-declaration) and both
// denote the same entity, so nothing is ambiguous or redefined.
#include "CppRequests.hpp"

import cpprequests;

int main() {
    using namespace RequestArgs;
    RawData raw{"abc"};
    Multipart multipart{Field{"a", "b"}, Memory::from("m", std::string("x"))};
    (void)multipart;
    HttpRequest client;
    CurlHttpRequest &same = client;
    (void)same;
    static_assert(cpprequests::config::version_major == CPPREQUESTS_VERSION_MAJOR);
#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    nlohmann::json payload = {{"k", "v"}};
    Json body{payload};
#endif
    return raw.body.size() == 3 ? 0 : 1;
}
