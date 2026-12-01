#include "CurlHttpRequest.hpp"
#ifdef CPPREQUESTS_HAS_POCO
#include "PocoHttpRequest.hpp"
#endif
#include <gtest/gtest.h>

class TemplatedRequests : public ::testing::Test {
  protected:
    CurlHttpRequest curlRequest;
#ifdef CPPREQUESTS_HAS_POCO
    PocoHttpRequest pocoRequest;
#endif
};

template <class T> void getRequest(T &request) {
    const std::string url = "http://127.0.0.1:5000/get";
    const auto resp = request.request("GET", url);
    EXPECT_EQ(resp.status, 200);
#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    const auto response = resp.json();
    EXPECT_EQ(response["method"].template get<std::string>(), "GET");
#else
    EXPECT_NE(resp.text.find("\"GET\""), std::string::npos);
#endif
}

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
template <class Json, class T> void postRequestJson(T &request) {
    const std::string url = "http://127.0.0.1:5000/post";
    nlohmann::json jsonData = {{"key", "value"}};
    request.post(url, Json(jsonData));
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].template get<std::string>(), "POST");
    EXPECT_EQ(response["data"]["key"].template get<std::string>(), "value");
}
#endif

TEST_F(TemplatedRequests, CurlGetRequest) { getRequest(curlRequest); }

#ifdef CPPREQUESTS_HAS_POCO
TEST_F(TemplatedRequests, PocoGetRequest) { getRequest(pocoRequest); }
#endif

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
TEST_F(TemplatedRequests, CurlPostRequestJson) {
    postRequestJson<CurlRequestArgs::Json>(curlRequest);
}

#ifdef CPPREQUESTS_HAS_POCO
TEST_F(TemplatedRequests, PocoPostRequestJson) {
    postRequestJson<PocoRequestArgs::Json>(pocoRequest);
}
#endif
#endif
