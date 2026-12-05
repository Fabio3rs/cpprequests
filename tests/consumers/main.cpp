#include <CppRequests.hpp>

int main() {
    CurlHttpRequest request;
    request.setHeaders({{"Accept", "application/json"}});
    return request.getResponseHeaders().empty() ? 0 : 1;
}
