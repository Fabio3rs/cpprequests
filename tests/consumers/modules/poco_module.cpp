// `cpprequests.poco` together with `cpprequests`: no conflicting aliases;
// HttpRequest stays the libcurl client and POCO is named explicitly.
#include <chrono>
#include <cstdlib>
#include <string>

import cpprequests.poco;
import cpprequests;

int main() {
    static_assert(cpprequests::config::has_poco);
    PocoHttpRequest poco;
    HttpRequest curl;
    CurlHttpRequest &same = curl;
    (void)same;
    PocoRequestArgs::Multipart multipart{PocoRequestArgs::Field{"a", "b"}};
    (void)multipart;
    if (const char *url = std::getenv("CPPREQUESTS_TEST_URL")) {
        auto a = poco.request(HttpMethod::GET, url,
                              PocoRequestArgs::Timeout{std::chrono::milliseconds{5000}});
        auto b = curl.request(HttpMethod::GET, url,
                              RequestArgs::Timeout{std::chrono::milliseconds{5000}});
        return a.ok() && b.ok() ? 0 : 1;
    }
    return 0;
}
