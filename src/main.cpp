#include "CppRequests.hpp"
#include "stdafx.hpp"

int main() {
    std::cout << "Hello, World!" << std::endl;

    HttpRequest request;

    request.get("http://localhost:5000/get");

    auto response = request.getResponseJson();

    std::cout << response.dump(4) << std::endl;
    return 0;
}
