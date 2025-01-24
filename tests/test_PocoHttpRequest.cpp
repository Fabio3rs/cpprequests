#include "PocoHttpRequest.hpp"
#include <Poco/Net/HTMLForm.h>
#include <gtest/gtest.h>

// Define a test fixture if needed
class PocoHttpRequestTest : public ::testing::Test {
  protected:
    PocoHttpRequest request;
};

// GET Request Test
TEST_F(PocoHttpRequestTest, GetRequest) {
    const std::string url = "http://localhost:5000/get";
    request.get(url);
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "GET");
}

// POST Request with JSON Data
TEST_F(PocoHttpRequestTest, PostRequestJson) {
    using namespace PocoRequestArgs;
    const std::string url = "http://localhost:5000/post";
    nlohmann::json jsonData = {{"key", "value"}};
    request.post(url, Json(jsonData));
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "POST");
    EXPECT_EQ(response["data"]["key"].get<std::string>(), "value");
}

// PUT Request with Raw Data
TEST_F(PocoHttpRequestTest, PutRequestRawData) {
    using namespace PocoRequestArgs;
    const std::string url = "http://localhost:5000/put";
    std::string raw_data = "This is raw data";
    request.put(url, RawData{raw_data, "text/plain"});
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "PUT");
    EXPECT_EQ(response["raw_data"].get<std::string>(), raw_data);
}

// PATCH Request with Form Data
TEST_F(PocoHttpRequestTest, PatchRequestFormData) {
    const std::string url = "http://localhost:5000/patch";
    Poco::Net::HTMLForm form;
    form.set("key", "value");
    request.patch(url, PocoRequestArgs::Form(form));
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();
    EXPECT_EQ(response["method"].get<std::string>(), "PATCH");
    EXPECT_EQ(response["form_data"]["key"].get<std::string>(), "value");
}

// DELETE Request Test
TEST_F(PocoHttpRequestTest, DeleteRequest) {
    const std::string url = "http://localhost:5000/delete";
    using namespace PocoRequestArgs;
    const auto response = request.delete_(ResponseJson(), url);
    EXPECT_EQ(request.getResponseCode(), 200);
    EXPECT_EQ(response["method"].get<std::string>(), "DELETE");
}

// Header Test
TEST_F(PocoHttpRequestTest, CustomHeaders) {
    using namespace PocoRequestArgs;
    const std::string url = "http://localhost:5000/get";
    const auto response = request.get(
        ResponseJson(), url, Headers{{{"X-Test-Header", "TestValue"}}});
    EXPECT_EQ(request.getResponseCode(), 200);
    EXPECT_EQ(response["headers"]["X-Test-Header"].get<std::string>(),
              "TestValue");
}

// Timeout Test
TEST_F(PocoHttpRequestTest, TimeoutSetting) {
    // This test requires a server that delays response
    const std::string url = "http://localhost:5000/timeout_test";
    EXPECT_THROW(request.setTimeout(1).get(url);, std::runtime_error);
}

// File Upload Test
TEST_F(PocoHttpRequestTest, FileUpload) {
    using namespace PocoRequestArgs;
    const std::string url = "http://localhost:5000/post";
    Files::File file = {"testserver.py", CURSOURCEDIR "/testserver.py"};
    try {
        request.post(url, Files{{file}});
    } catch (const Poco::Exception &e) {
        ASSERT_TRUE(false) << e.displayText() << " " << e.what() << std::endl;
    } catch (const std::exception &e) {
        ASSERT_TRUE(false) << e.what() << std::endl;
    }
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();

    EXPECT_EQ(response["files"]["testserver.py"].get<std::string>(),
              "testserver.py");
}

// File Upload Test
TEST_F(PocoHttpRequestTest, FileUploadWithFormFields) {
    using namespace PocoRequestArgs;
    const std::string url = "http://localhost:5000/post";
    Files::File file = {"testserver.py", CURSOURCEDIR "/testserver.py"};
    Poco::Net::HTMLForm form;
    form.set("key", "value");
    try {
        request.post(url, Files{{file}}, Form{form});
    } catch (const Poco::Exception &e) {
        ASSERT_TRUE(false) << e.displayText() << " " << e.what() << std::endl;
    } catch (const std::exception &e) {
        ASSERT_TRUE(false) << e.what() << std::endl;
    }
    EXPECT_EQ(request.getResponseCode(), 200);
    const auto response = request.getResponseJson();

    EXPECT_EQ(response["files"]["testserver.py"].get<std::string>(),
              "testserver.py");
    EXPECT_EQ(response["data"]["key"].get<std::string>(), "value");
}
