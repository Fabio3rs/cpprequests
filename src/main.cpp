#include "CppRequests.hpp"
#include "stdafx.hpp"

int main() {
    std::cout << "Hello, World!" << std::endl;

    HttpRequest request;

    const auto resp = request.request("GET", "http://127.0.0.1:5000/get");

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    std::cout << resp.json().dump(4) << std::endl;
#else
    std::cout << resp.text << std::endl;
#endif
    return 0;
}
