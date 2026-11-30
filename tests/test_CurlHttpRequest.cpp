#include "CurlHttpRequest.hpp"
#include <gtest/gtest.h>

class CurlHttpRequestTest : public ::testing::Test {
  protected:
    CurlHttpRequest request;
};

// GET Request Test
TEST_F(CurlHttpRequestTest, GetRequest) {
    const std::string url = "http://127.0.0.1:5000/get";
    request.get(url);
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "GET");
}

// POST Request with JSON Data
TEST_F(CurlHttpRequestTest, PostRequestJson) {
    using namespace CurlRequestArgs;
    const std::string url = "http://127.0.0.1:5000/post";
    nlohmann::json jsonData = {{"key", "value"}};
    request.post(url, Json(jsonData));
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "POST");
    EXPECT_EQ(response["data"]["key"].get<std::string>(), "value");
}

// PUT Request with Raw Data
TEST_F(CurlHttpRequestTest, PutRequestRawData) {
    using namespace CurlRequestArgs;
    const std::string url = "http://127.0.0.1:5000/put";
    std::string raw_data = "This is raw data";
    request.put(url, RawData{raw_data, "text/plain"});
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "PUT");
    EXPECT_EQ(response["raw_data"].get<std::string>(), raw_data);
}

// PATCH Request with Form Data
TEST_F(CurlHttpRequestTest, PatchRequestFormData) {
    using namespace CurlRequestArgs;
    const std::string url = "http://127.0.0.1:5000/patch";
    request.patch(url, Form{Field{"key", "value"}});
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "PATCH");
    EXPECT_EQ(response["form_data"]["key"].get<std::string>(), "value");
}

// DELETE Request Test
TEST_F(CurlHttpRequestTest, DeleteRequest) {
    const std::string url = "http://127.0.0.1:5000/delete";
    using namespace CurlRequestArgs;
    const auto response = request.delete_(ResponseJson(), url);
    EXPECT_EQ(request.getResponseCode(), 200);
    EXPECT_EQ(response["method"].get<std::string>(), "DELETE");
}

// Header Test
TEST_F(CurlHttpRequestTest, CustomHeaders) {
    using namespace CurlRequestArgs;
    const std::string url = "http://127.0.0.1:5000/get";
    const auto response = request.get(
        ResponseJson(), url, Headers{{{"X-Test-Header", "TestValue"}}});
    EXPECT_EQ(request.getResponseCode(), 200);
    EXPECT_EQ(response["headers"]["X-Test-Header"].get<std::string>(),
              "TestValue");
}

// Timeout Test
TEST_F(CurlHttpRequestTest, TimeoutSetting) {
    // This test requires a server that delays response
    const std::string url = "http://127.0.0.1:5000/timeout_test";
    EXPECT_THROW(request.setTimeout(1).get(url);, std::runtime_error);
}

// File Upload Test
TEST_F(CurlHttpRequestTest, FileUpload) {
    using namespace CurlRequestArgs;
    const std::string url = "http://127.0.0.1:5000/post";
    request.post(
        url, Multipart{File{"testserver.py", CURSOURCEDIR "/testserver.py"}});
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();

    EXPECT_EQ(response["files"]["testserver.py"].get<std::string>(),
              "testserver.py");
}
