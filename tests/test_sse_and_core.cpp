#include "CppRequests.hpp"
#include "CurlHttpRequest.hpp"
#include "SseParser.hpp"
#include <array>
#include <chrono>
#include <gtest/gtest.h>
#include <span>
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
