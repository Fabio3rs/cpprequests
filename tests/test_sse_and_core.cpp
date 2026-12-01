#include "CppRequests.hpp"
#include "CurlHttpRequest.hpp"
#ifdef CPPREQUESTS_HAS_POCO
#include "PocoHttpRequest.hpp"
#endif
#include "SseParser.hpp"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

TEST(CoreUnit, SseParserSystematicFragmentation) {
    const std::string payload = "\xEF\xBB\xBF: keepalive\r\n"
                                "event: delta\r\n"
                                "id: 42\r\n"
                                "retry: 500\r\n"
                                "data: line1\r"
                                "data: line2\n\r\n"
                                "data: [DONE]\n\n";

    for (std::size_t split = 0; split <= payload.size(); ++split) {
        std::vector<SseEvent> events;
        SseParser parser([&](const SseEvent &ev) {
            events.push_back(ev);
            return StreamControl::Continue;
        });
        ASSERT_EQ(parser.feed(std::string_view(payload).substr(0, split)),
                  StreamControl::Continue);
        ASSERT_EQ(parser.feed(std::string_view(payload).substr(split)),
                  StreamControl::Continue);
        ASSERT_EQ(events.size(), 2U) << "split=" << split;
        EXPECT_EQ(events[0].event, "delta");
        EXPECT_EQ(events[0].id, "42");
        EXPECT_EQ(events[0].data, "line1\nline2");
        EXPECT_EQ(events[0].retryMs, 500);
        EXPECT_EQ(events[1].event, "message");
        EXPECT_EQ(events[1].data, "[DONE]");
    }
}

TEST(CoreUnit, RetryAfterAndResponseHeadersNoJson) {
    EXPECT_EQ(RequestDetail::parseRetryAfter("42"), std::chrono::seconds(42));
    EXPECT_EQ(RequestDetail::parseRetryAfter("Wed, 21 Oct 2015 07:28:00 GMT"),
              std::chrono::seconds(0));
    EXPECT_FALSE(RequestDetail::parseRetryAfter("").has_value());

    HttpResponse resp;
    resp.rawHeaders = {{"Set-Cookie", "a=1"}, {"Set-Cookie", "b=2"}};
    const auto cookies = resp.headerValues("set-cookie");
    ASSERT_EQ(cookies.size(), 2U);
    EXPECT_EQ(cookies[0], "a=1");
    EXPECT_EQ(cookies[1], "b=2");
}

TEST(CoreUnit, RawDataByteConstraintsMemoryAndRedirectPolicy) {
    const std::array<std::uint32_t, 2> ints{0x11223344U, 0x55667788U};
    const CurlRequestArgs::RawData rawBytes{std::as_bytes(std::span{ints}),
                                            "application/octet-stream"};
    EXPECT_EQ(rawBytes.body.size(), 8U);

    const CurlRequestArgs::RawData embeddedNul{"A\0B",
                                               "application/octet-stream"};
    EXPECT_EQ(embeddedNul.body, std::string("A\0B", 3));

    const auto mem =
        RequestBody::Memory::from("doc", std::string_view("x\0y", 3), "doc.bin",
                                  "application/octet-stream");
    EXPECT_EQ(mem.data.size(), 3U);

    const auto redir = CurlDetail::resolveAndInspectRedirect(
        "https://api.example.com/v1/chat?token=1", "models?page=2");
    EXPECT_EQ(redir.nextUrl, "https://api.example.com/v1/models?page=2");
}

TEST(CoreUnit, CurlHeaderFormAndCaseInsensitiveResponseHeaders) {
    CurlHttpRequest req;
    EXPECT_THROW(req.setHeader("X-Bad\r\n", "val"), std::invalid_argument);
    EXPECT_THROW(req.setHeader("X-Bad", "val\ninjected"),
                 std::invalid_argument);

    auto form = CurlRequestArgs::Form::fromFields({
        {"grant_type", "authorization_code"},
        {"q", "A & B"},
        {"city", "São Paulo"},
    });
    EXPECT_NE(form.body.find("q=A%20%26%20B"), std::string::npos);
    EXPECT_NE(form.body.find("city=S%C3%A3o%20Paulo"), std::string::npos);
    EXPECT_NE(form.body.find("grant_type=authorization_code"),
              std::string::npos);

    HttpResponse resp;
    resp.status = 200;
    resp.headers["Content-Type"] = "application/json";
    EXPECT_EQ(resp.header("content-type"), "application/json");
    EXPECT_EQ(resp.header("CONTENT-TYPE"), "application/json");
    EXPECT_FALSE(resp.header("X-Missing").has_value());
}

TEST(CoreUnit, ResponseSinkConflictDetection) {
    const auto outPath = std::filesystem::temp_directory_path() /
                         "cpprequests_sink_conflict_test.txt";
    {
        std::ofstream ofs(outPath, std::ios::binary | std::ios::trunc);
        ofs << "original";
    }

    {
        using namespace CurlRequestArgs;
        CurlHttpRequest req;
        EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/get",
                                 SaveToFile{outPath},
                                 OnData{[](std::string_view) {}}),
                     std::logic_error);
        std::ostringstream oss;
        EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/sse",
                                 OnSse{[](const SseEvent &) {}},
                                 SaveToStream{oss}),
                     std::logic_error);
    }

#ifdef CPPREQUESTS_HAS_POCO
    {
        using namespace PocoRequestArgs;
        PocoHttpRequest req;
        EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/get",
                                 SaveToFile{outPath},
                                 OnData{[](std::string_view) {}}),
                     std::logic_error);
        std::ostringstream oss;
        EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/sse",
                                 OnSse{[](const SseEvent &) {}},
                                 SaveToStream{oss}),
                     std::logic_error);
    }
#endif

    {
        std::ifstream ifs(outPath, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(ifs)),
                            std::istreambuf_iterator<char>());
        EXPECT_EQ(content, "original");
    }
    std::filesystem::remove(outPath);
}

static_assert(HttpStatus::SUCCESS_RANGE.contains(200));
static_assert(HttpStatus::SUCCESS_RANGE.contains(299));
static_assert(!HttpStatus::SUCCESS_RANGE.contains(199));
static_assert(!HttpStatus::SUCCESS_RANGE.contains(300));
static_assert(HttpStatus::SUCCESS_RANGE(HttpStatus::CREATED));
static_assert(HttpStatus::TOO_MANY_REQUESTS == HttpStatus::CLIENT_ERROR_RANGE);
static_assert(HttpStatus::CLIENT_ERROR_RANGE == HttpStatus::TOO_MANY_REQUESTS);
static_assert(HttpStatus::OK != HttpStatus::SERVER_ERROR_RANGE);
static_assert(HttpStatus::SERVER_ERROR_RANGE.contains(503));

TEST(CoreUnit, HttpConstantsAndAuthConvenienceModifiers) {
    HttpResponse rOk;
    rOk.status = HttpStatus::OK;
    EXPECT_TRUE(rOk.ok());
    HttpResponse r429;
    r429.status = HttpStatus::TOO_MANY_REQUESTS;
    EXPECT_TRUE(r429.isClientError());
    EXPECT_TRUE(r429.isError());
    HttpResponse r503;
    r503.status = HttpStatus::SERVICE_UNAVAILABLE;
    EXPECT_TRUE(r503.isServerError());
    EXPECT_TRUE(r503.isError());

    EXPECT_EQ(RequestDetail::base64Encode("user:pass"), "dXNlcjpwYXNz");

    using namespace CurlRequestArgs;
    CurlHttpRequest req;
    const auto resp = req.request(
        HttpMethod::GET, "http://127.0.0.1:5000/get", BearerAuth{"tok-123"},
        Accept{MediaType::JSON}, UserAgent{"CppRequests-Test/1.0"});
    EXPECT_TRUE(resp.ok());
    EXPECT_FALSE(resp.isError());
    EXPECT_NE(resp.text.find("Bearer tok-123"), std::string::npos);
    EXPECT_NE(resp.text.find("CppRequests-Test/1.0"), std::string::npos);
    EXPECT_TRUE(resp.header(HttpHeader::CONTENT_TYPE).has_value());

    const auto basicResp =
        req.request(HttpMethod::GET, "http://127.0.0.1:5000/get",
                    BasicAuth{"alice", "secret"});
    EXPECT_TRUE(basicResp.ok());
    EXPECT_NE(basicResp.text.find("Basic YWxpY2U6c2VjcmV0"), std::string::npos);
}
