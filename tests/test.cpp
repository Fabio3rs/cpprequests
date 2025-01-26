#include "CurlHttpRequest.hpp"
#include "PocoHttpRequest.hpp"
#include <gtest/gtest.h>

class TemplatedRequests : public ::testing::Test {
  protected:
    CurlHttpRequest curlRequest;
    PocoHttpRequest pocoRequest;
};

template <class T> void getRequest(T &request) {
    const std::string url = "http://localhost:5000/get";
    request.get(url);
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].template get<std::string>(), "GET");
}

template <class Json, class T> void postRequestJson(T &request) {
    const std::string url = "http://localhost:5000/post";
    nlohmann::json jsonData = {{"key", "value"}};
    request.post(url, Json(jsonData));
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].template get<std::string>(), "POST");
    EXPECT_EQ(response["data"]["key"].template get<std::string>(), "value");
}

TEST_F(TemplatedRequests, CurlGetRequest) { getRequest(curlRequest); }

TEST_F(TemplatedRequests, PocoGetRequest) { getRequest(pocoRequest); }

TEST_F(TemplatedRequests, CurlPostRequestJson) {
    postRequestJson<CurlRequestArgs::Json>(curlRequest);
}

TEST_F(TemplatedRequests, PocoPostRequestJson) {
    postRequestJson<PocoRequestArgs::Json>(pocoRequest);
}
