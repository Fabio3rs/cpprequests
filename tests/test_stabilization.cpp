#include "CppRequests.hpp"
#include "CurlHttpRequest.hpp"
#include "PocoHttpRequest.hpp"
#include <Poco/Net/HTMLForm.h>
#include <gtest/gtest.h>
#include <type_traits>

static_assert(!std::is_copy_constructible_v<CurlHttpRequest>);
static_assert(!std::is_copy_assignable_v<CurlHttpRequest>);
static_assert(std::is_move_constructible_v<CurlHttpRequest>);
static_assert(std::is_move_assignable_v<CurlHttpRequest>);

TEST(StabilizationUnit, CurlBuilderAndMove) {
    auto req = CurlHttpRequest::builder()
                   .withHeader("X-Default", "1")
                   .withTimeout(5)
                   .withVerifySsl(true)
                   .build();

    CurlHttpRequest moved(std::move(req));
    moved.get("http://localhost:5000/get");
    EXPECT_EQ(moved.getResponseCode(), 200);
    const auto json = moved.getResponseJson();
    EXPECT_EQ(json["headers"]["X-Default"].get<std::string>(), "1");
}

TEST(StabilizationUnit, CurlHeaderRejectsControlChars) {
    CurlHttpRequest req;
    EXPECT_THROW(req.setHeader("X-Bad\r\n", "val"), std::invalid_argument);
    EXPECT_THROW(req.setHeader("X-Bad", "val\ninjected"),
                 std::invalid_argument);
}

TEST(StabilizationUnit, FormFromFieldsEncodesReservedChars) {
    auto form = CurlRequestArgs::Form::fromFields({
        {"grant_type", "authorization_code"},
        {"q", "A & B"},
        {"city", "São Paulo"},
    });
    EXPECT_NE(form.body.find("q=A%20%26%20B"), std::string::npos);
    EXPECT_NE(form.body.find("city=S%C3%A3o%20Paulo"), std::string::npos);
    EXPECT_NE(form.body.find("grant_type=authorization_code"),
              std::string::npos);
}

TEST(StabilizationUnit, CaseInsensitiveResponseHeaders) {
    HttpResponse resp;
    resp.status = 200;
    resp.headers["Content-Type"] = "application/json";
    EXPECT_EQ(resp.header("content-type"), "application/json");
    EXPECT_EQ(resp.header("CONTENT-TYPE"), "application/json");
    EXPECT_FALSE(resp.header("X-Missing").has_value());
}

TEST(StabilizationHttp, CurlRequestIsolationPostJsonThenGet) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    const auto postResp =
        req.request("POST", "http://localhost:5000/post",
                    Json(nlohmann::json{{"key", "value"}}),
                    Headers{{{"X-Temp-Header", "only-once"}}});
    EXPECT_EQ(postResp.status, 200);
    EXPECT_TRUE(postResp.ok());
    EXPECT_EQ(postResp.header("content-type").value_or(""), "application/json");

    const auto getResp = req.request("GET", "http://localhost:5000/get");
    EXPECT_EQ(getResp.status, 200);
    const auto json = getResp.json();
    EXPECT_EQ(json["method"].get<std::string>(), "GET");
    EXPECT_FALSE(json["headers"].contains("X-Temp-Header"));
    EXPECT_FALSE(json["headers"].contains("Content-Type"));
}

TEST(StabilizationHttp, CurlRequestIsolationMultipartThenGet) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    Files::File file = {"testserver.py", CURSOURCEDIR "/testserver.py"};
    req.post("http://localhost:5000/post", Files{{file}});
    EXPECT_EQ(req.getResponseCode(), 200);

    req.get("http://localhost:5000/get");
    EXPECT_EQ(req.getResponseCode(), 200);
    const auto json = req.getResponseJson();
    EXPECT_EQ(json["method"].get<std::string>(), "GET");
    EXPECT_FALSE(json["headers"].contains("Content-Type"));
}

TEST(StabilizationHttp, CurlParamsUrlEncodingAndFragment) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    const auto resp = req.request(
        "GET", "http://localhost:5000/get?existing=1#section",
        Params{{{"search", "A & B"}, {"city", "São Paulo"}, {"empty", ""}}});
    EXPECT_EQ(resp.status, 200);
    const auto json = resp.json();
    EXPECT_EQ(json["params"]["existing"].get<std::string>(), "1");
    EXPECT_EQ(json["params"]["search"].get<std::string>(), "A & B");
    EXPECT_EQ(json["params"]["city"].get<std::string>(), "São Paulo");
    EXPECT_EQ(json["params"]["empty"].get<std::string>(), "");
}

TEST(StabilizationHttp, PocoRequestIsolationAndArgs) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    const auto postResp = req.request("POST", "http://localhost:5000/post",
                                      Json(nlohmann::json{{"key", "value"}}),
                                      Headers{{{"X-Temp-Header", "only-once"}}},
                                      Timeout{5}, KeepAlive{});
    EXPECT_EQ(postResp.status, 200);

    const auto getResp = req.request("GET", "http://localhost:5000/get");
    EXPECT_EQ(getResp.status, 200);
    const auto json = getResp.json();
    EXPECT_EQ(json["method"].get<std::string>(), "GET");
    EXPECT_FALSE(json["headers"].contains("X-Temp-Header"));
    EXPECT_FALSE(json["headers"].contains("Content-Type"));
}

TEST(StabilizationHttp, PocoTwoArgCallbackWorks) {
    PocoHttpRequest req;
    const auto status =
        req.get([](std::string & /*body*/, int code) { return code; },
                "http://localhost:5000/get");
    EXPECT_EQ(status, 200);
}

TEST(StabilizationHttp, PocoFilesWithFormDoesNotMutateCallerForm) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;
    Files::File file = {"testserver.py", CURSOURCEDIR "/testserver.py"};
    Poco::Net::HTMLForm form;
    form.set("key", "value");

    req.post("http://localhost:5000/post", Files{{file}}, Form{form});
    EXPECT_EQ(req.getResponseCode(), 200);
    // Caller's form should still be usable as a plain URL-encoded form
    EXPECT_EQ(form.getEncoding(), Poco::Net::HTMLForm::ENCODING_URL);
}
