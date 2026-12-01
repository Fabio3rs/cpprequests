#include "CppRequests.hpp"
#include "CurlHttpRequest.hpp"
#ifdef CPPREQUESTS_HAS_POCO
#include "PocoHttpRequest.hpp"
#endif
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#if !defined(_WIN32)
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <span>
#include <sstream>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <vector>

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
    moved.get("http://127.0.0.1:5000/get");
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
        req.request("POST", "http://127.0.0.1:5000/post",
                    Json(nlohmann::json{{"key", "value"}}),
                    Headers{{{"X-Temp-Header", "only-once"}}});
    EXPECT_EQ(postResp.status, 200);
    EXPECT_TRUE(postResp.ok());
    EXPECT_EQ(postResp.header("content-type").value_or(""), "application/json");

    const auto getResp = req.request("GET", "http://127.0.0.1:5000/get");
    EXPECT_EQ(getResp.status, 200);
    const auto json = getResp.json();
    EXPECT_EQ(json["method"].get<std::string>(), "GET");
    EXPECT_FALSE(json["headers"].contains("X-Temp-Header"));
    EXPECT_FALSE(json["headers"].contains("Content-Type"));
}

TEST(StabilizationHttp, CurlRequestIsolationMultipartThenGet) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    req.post("http://127.0.0.1:5000/post",
             Multipart{File{"testserver.py", CURSOURCEDIR "/testserver.py"}});
    EXPECT_EQ(req.getResponseCode(), 200);

    req.get("http://127.0.0.1:5000/get");
    EXPECT_EQ(req.getResponseCode(), 200);
    const auto json = req.getResponseJson();
    EXPECT_EQ(json["method"].get<std::string>(), "GET");
    EXPECT_FALSE(json["headers"].contains("Content-Type"));
}

TEST(StabilizationHttp, CurlParamsUrlEncodingAndFragment) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    const auto resp = req.request(
        "GET", "http://127.0.0.1:5000/get?existing=1#section",
        Params{{{"search", "A & B"}, {"city", "São Paulo"}, {"empty", ""}}});
    EXPECT_EQ(resp.status, 200);
    const auto json = resp.json();
    EXPECT_EQ(json["params"]["existing"].get<std::string>(), "1");
    EXPECT_EQ(json["params"]["search"].get<std::string>(), "A & B");
    EXPECT_EQ(json["params"]["city"].get<std::string>(), "São Paulo");
    EXPECT_EQ(json["params"]["empty"].get<std::string>(), "");
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, PocoRequestIsolationAndArgs) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    const auto postResp = req.request("POST", "http://127.0.0.1:5000/post",
                                      Json(nlohmann::json{{"key", "value"}}),
                                      Headers{{{"X-Temp-Header", "only-once"}}},
                                      Timeout{5}, KeepAlive{});
    EXPECT_EQ(postResp.status, 200);

    const auto getResp = req.request("GET", "http://127.0.0.1:5000/get");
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
                "http://127.0.0.1:5000/get");
    EXPECT_EQ(status, 200);
}

TEST(StabilizationHttp, PocoMultipartWithFieldsAndFiles) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    const auto resp = req.request(
        "POST", "http://127.0.0.1:5000/post",
        Multipart{Field{"key", "value"}, Fields{{{"a", "1"}, {"b", "2"}}},
                  Files{{{"testserver.py", CURSOURCEDIR "/testserver.py"}}}});
    EXPECT_EQ(resp.status, 200);
    const auto json = resp.json();
    EXPECT_EQ(json["files"]["testserver.py"].get<std::string>(),
              "testserver.py");
    EXPECT_EQ(json["data"]["key"].get<std::string>(), "value");
    EXPECT_EQ(json["data"]["a"].get<std::string>(), "1");
    EXPECT_EQ(json["data"]["b"].get<std::string>(), "2");
}
#endif

TEST(StabilizationUnit, CurlTimeoutValidation) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    EXPECT_THROW(req.setTimeout(std::chrono::milliseconds(-1)),
                 std::invalid_argument);
    EXPECT_THROW(ConnectTimeout{std::chrono::milliseconds(-5)}(req),
                 std::invalid_argument);
    EXPECT_THROW((LowSpeedTimeout{-1, std::chrono::seconds(5)}(req)),
                 std::invalid_argument);
    EXPECT_THROW((LowSpeedTimeout{10, std::chrono::seconds(-1)}(req)),
                 std::invalid_argument);
}

TEST(StabilizationHttp, CurlTimeoutMillisecondsAndIsolation) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    try {
        req.get("http://127.0.0.1:5000/timeout_test",
                Timeout{std::chrono::milliseconds(300)});
        FAIL() << "Expected CurlError on timeout";
    } catch (const CurlError &ex) {
        EXPECT_EQ(ex.code(), CURLE_OPERATION_TIMEDOUT);
    }

    const auto resp =
        req.request("GET", "http://127.0.0.1:5000/get",
                    ConnectTimeout{std::chrono::milliseconds(500)},
                    LowSpeedTimeout{1, std::chrono::seconds(5)});
    EXPECT_EQ(resp.status, 200);
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, PocoTimeoutMillisecondsAndConnectTimeout) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    EXPECT_THROW(req.get("http://127.0.0.1:5000/timeout_test",
                         Timeout{std::chrono::milliseconds(300)}),
                 std::runtime_error);

    PocoHttpRequest okReq;
    const auto resp =
        okReq.request("GET", "http://127.0.0.1:5000/get",
                      ConnectTimeout{std::chrono::milliseconds(500)},
                      Timeout{std::chrono::milliseconds(2000)});
    EXPECT_EQ(resp.status, 200);
}
#endif

TEST(StabilizationHttp, CurlOnDataStreamsWithoutAccumulationAndIsolates) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    std::string collected;
    const auto streamResp = req.request(
        "GET", "http://127.0.0.1:5000/stream",
        OnData{[&](std::string_view chunk) { collected.append(chunk); }});

    EXPECT_EQ(streamResp.status, 200);
    EXPECT_TRUE(streamResp.text.empty());
    EXPECT_EQ(collected, "chunk-0\nchunk-1\nchunk-2\nchunk-3\nchunk-4\n");

    const auto normalResp = req.request("GET", "http://127.0.0.1:5000/get");
    EXPECT_EQ(normalResp.status, 200);
    EXPECT_FALSE(normalResp.text.empty());
}

TEST(StabilizationHttp, CurlOnDataStopAndExceptionSafety) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    std::string partial;
    const auto stoppedResp = req.request("GET", "http://127.0.0.1:5000/stream",
                                         OnData{[&](std::string_view chunk) {
                                             partial.append(chunk);
                                             return StreamControl::Stop;
                                         }});
    EXPECT_EQ(stoppedResp.status, 200);
    EXPECT_FALSE(partial.empty());
    EXPECT_LT(
        partial.size(),
        std::string("chunk-0\nchunk-1\nchunk-2\nchunk-3\nchunk-4\n").size());

    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/stream",
                             OnData{[](std::string_view) {
                                 throw std::runtime_error("boom-in-callback");
                             }}),
                 std::runtime_error);

    const auto recovered = req.request("GET", "http://127.0.0.1:5000/get");
    EXPECT_EQ(recovered.status, 200);
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, PocoOnDataStreamsAndStopsCleanly) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    std::string collected;
    const auto streamResp = req.request(
        "GET", "http://127.0.0.1:5000/stream",
        OnData{[&](std::string_view chunk) { collected.append(chunk); }});
    EXPECT_EQ(streamResp.status, 200);
    EXPECT_TRUE(streamResp.text.empty());
    EXPECT_EQ(collected, "chunk-0\nchunk-1\nchunk-2\nchunk-3\nchunk-4\n");

    const auto normalResp = req.request("GET", "http://127.0.0.1:5000/get");
    EXPECT_EQ(normalResp.status, 200);
    EXPECT_FALSE(normalResp.text.empty());
}
#endif

TEST(StabilizationUnit, CurlStopTokenAlreadyRequestedAndIdleValidation) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    std::stop_source stopSource;
    stopSource.request_stop();

    try {
        req.request("GET", "http://127.0.0.1:5000/get",
                    StopToken{stopSource.get_token()});
        FAIL() << "Expected CurlError when stop_token is already requested";
    } catch (const CurlError &ex) {
        EXPECT_EQ(ex.code(), CURLE_ABORTED_BY_CALLBACK);
    }

    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/get",
                             IdleTimeout{std::chrono::milliseconds(-10)}),
                 std::invalid_argument);
}

TEST(StabilizationHttp, CurlStopTokenCancelsWhileIdle) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;
    std::stop_source stopSource;

    std::jthread canceller([&](std::stop_token) {
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        stopSource.request_stop();
    });

    const auto start = std::chrono::steady_clock::now();
    try {
        req.request("GET", "http://127.0.0.1:5000/timeout_test",
                    StopToken{stopSource.get_token()});
        FAIL() << "Expected CurlError when stop_token cancels request";
    } catch (const CurlError &ex) {
        EXPECT_EQ(ex.code(), CURLE_ABORTED_BY_CALLBACK);
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_LT(elapsed, std::chrono::seconds(3));
}

TEST(StabilizationHttp, CurlIdleTimeoutExpiresAndResetsOnData) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    std::string partial;
    try {
        req.request(
            "GET", "http://127.0.0.1:5000/idle_stream?chunks=2&delay=2.0",
            IdleTimeout{std::chrono::milliseconds(300)},
            OnData{[&](std::string_view chunk) { partial.append(chunk); }});
        FAIL() << "Expected CurlError on idle timeout";
    } catch (const CurlError &ex) {
        EXPECT_EQ(ex.code(), CURLE_OPERATION_TIMEDOUT);
    }
    EXPECT_EQ(partial, "chunk-0\n");

    std::string full;
    const auto okResp = req.request(
        "GET", "http://127.0.0.1:5000/idle_stream?chunks=4&delay=0.15",
        IdleTimeout{std::chrono::milliseconds(500)},
        OnData{[&](std::string_view chunk) { full.append(chunk); }});
    EXPECT_EQ(okResp.status, 200);
    EXPECT_EQ(full, "chunk-0\nchunk-1\nchunk-2\nchunk-3\n");
}

TEST(StabilizationUnit, SseParserMixedEndingsEmptyDataAndFields) {
    std::vector<SseEvent> events;
    SseParser parser([&](const SseEvent &ev) { events.push_back(ev); });

    parser.feed("data: A\n\ndata: B\r\n\r\n");
    ASSERT_EQ(events.size(), 2u);
    EXPECT_EQ(events[0].data, "A");
    EXPECT_EQ(events[1].data, "B");

    events.clear();
    parser.feed("data:\ndata: x\n\n");
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].data, "\nx");

    events.clear();
    parser.feed("data:\n\n");
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].data, "");

    events.clear();
    parser.feed("data: incomplete");
    EXPECT_TRUE(events.empty());
}

TEST(StabilizationUnit, SseParserOneByteAtATimeBomAndBufferLimit) {
    std::vector<SseEvent> events;
    SseParser parser([&](const SseEvent &ev) { events.push_back(ev); });

    const std::string payload =
        "\xEF\xBB\xBF: keepalive\r\nevent: delta\nid: 42\nretry: 2500\r\ndata: "
        "part1\r\ndata: part2\r\n\r\n";
    for (char ch : payload) {
        EXPECT_EQ(parser.feed(std::string_view(&ch, 1)),
                  StreamControl::Continue);
    }

    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].event, "delta");
    EXPECT_EQ(events[0].id, "42");
    ASSERT_TRUE(events[0].retryMs.has_value());
    EXPECT_EQ(*events[0].retryMs, 2500);
    EXPECT_EQ(events[0].data, "part1\npart2");

    SseParser limited([](const SseEvent &) {}, 16);
    EXPECT_THROW(limited.feed("data: 0123456789abcdef"), std::runtime_error);
}

TEST(StabilizationHttp, CurlOnSseStreamsAndSkipsHttpErrors) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    std::vector<SseEvent> events;
    const auto okResp =
        req.request("GET", "http://127.0.0.1:5000/sse",
                    OnSse{[&](const SseEvent &ev) { events.push_back(ev); }});
    EXPECT_EQ(okResp.status, 200);
    ASSERT_EQ(events.size(), 3u);
    EXPECT_EQ(events[0].event, "start");
    EXPECT_EQ(events[0].id, "1");
    ASSERT_TRUE(events[0].retryMs.has_value());
    EXPECT_EQ(*events[0].retryMs, 1500);
    EXPECT_EQ(events[0].data, "hello");
    EXPECT_EQ(events[1].data, "line1\nline2");
    EXPECT_EQ(events[2].data, "[DONE]");

    events.clear();
    const auto errResp =
        req.request("GET", "http://127.0.0.1:5000/sse_error",
                    OnSse{[&](const SseEvent &ev) { events.push_back(ev); }});
    EXPECT_EQ(errResp.status, 400);
    EXPECT_TRUE(events.empty());
    EXPECT_EQ(errResp.json()["error"].get<std::string>(), "bad request");
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, PocoOnSseStreamsAndSkipsHttpErrors) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    std::vector<SseEvent> events;
    const auto okResp =
        req.request("GET", "http://127.0.0.1:5000/sse",
                    OnSse{[&](const SseEvent &ev) { events.push_back(ev); }});
    EXPECT_EQ(okResp.status, 200);
    ASSERT_EQ(events.size(), 3u);
    EXPECT_EQ(events[0].event, "start");
    EXPECT_EQ(events[1].data, "line1\nline2");
    EXPECT_EQ(events[2].data, "[DONE]");

    events.clear();
    const auto errResp =
        req.request("GET", "http://127.0.0.1:5000/sse_error",
                    OnSse{[&](const SseEvent &ev) { events.push_back(ev); }});
    EXPECT_EQ(errResp.status, 400);
    EXPECT_TRUE(events.empty());
    EXPECT_EQ(errResp.json()["error"].get<std::string>(), "bad request");
}
#endif

TEST(StabilizationHttp, CurlSaveToStreamAndSaveToFile) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    std::ostringstream oss;
    const auto streamResp =
        req.request("GET", "http://127.0.0.1:5000/stream", SaveToStream{oss});
    EXPECT_EQ(streamResp.status, 200);
    EXPECT_TRUE(streamResp.text.empty());
    EXPECT_EQ(oss.str(), "chunk-0\nchunk-1\nchunk-2\nchunk-3\nchunk-4\n");

    const auto outPath = std::filesystem::temp_directory_path() /
                         "cpprequests_curl_save_to_file_test.txt";
    std::filesystem::remove(outPath);

    const auto fileResp =
        req.request("GET", "http://127.0.0.1:5000/stream", SaveToFile{outPath});
    EXPECT_EQ(fileResp.status, 200);
    EXPECT_TRUE(fileResp.text.empty());

    std::ifstream ifs(outPath, std::ios::binary);
    std::string contents((std::istreambuf_iterator<char>(ifs)),
                         std::istreambuf_iterator<char>());
    std::filesystem::remove(outPath);
    EXPECT_EQ(contents, "chunk-0\nchunk-1\nchunk-2\nchunk-3\nchunk-4\n");

    EXPECT_THROW(
        req.request("GET", "http://127.0.0.1:5000/stream",
                    SaveToFile{"/nonexistent_dir_cpprequests/out.txt"}),
        std::runtime_error);
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, PocoSaveToStreamAndSaveToFile) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    std::ostringstream oss;
    const auto streamResp =
        req.request("GET", "http://127.0.0.1:5000/stream", SaveToStream{oss});
    EXPECT_EQ(streamResp.status, 200);
    EXPECT_TRUE(streamResp.text.empty());
    EXPECT_EQ(oss.str(), "chunk-0\nchunk-1\nchunk-2\nchunk-3\nchunk-4\n");

    const auto outPath = std::filesystem::temp_directory_path() /
                         "cpprequests_poco_save_to_file_test.txt";
    std::filesystem::remove(outPath);

    const auto fileResp =
        req.request("GET", "http://127.0.0.1:5000/stream", SaveToFile{outPath});
    EXPECT_EQ(fileResp.status, 200);
    EXPECT_TRUE(fileResp.text.empty());

    std::ifstream ifs(outPath, std::ios::binary);
    std::string contents((std::istreambuf_iterator<char>(ifs)),
                         std::istreambuf_iterator<char>());
    std::filesystem::remove(outPath);
    EXPECT_EQ(contents, "chunk-0\nchunk-1\nchunk-2\nchunk-3\nchunk-4\n");

    EXPECT_THROW(
        req.request("GET", "http://127.0.0.1:5000/stream",
                    SaveToFile{"/nonexistent_dir_cpprequests/out.txt"}),
        std::runtime_error);
}
#endif

TEST(StabilizationUnit, SseParserEdgeCasesAndDefaults) {
    std::vector<SseEvent> events;
    SseParser parser([&](const SseEvent &ev) { events.push_back(ev); });

    // Empty chunk after fragmented CR must not read out-of-bounds
    EXPECT_EQ(parser.feed("data: first\r"), StreamControl::Continue);
    EXPECT_EQ(parser.feed(""), StreamControl::Continue);
    EXPECT_EQ(parser.feed("\n\n"), StreamControl::Continue);
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].event, "message");
    EXPECT_EQ(events[0].data, "first");

    // Leading empty line before BOM check completes
    events.clear();
    SseParser leadingNl([&](const SseEvent &ev) { events.push_back(ev); });
    leadingNl.feed("\ndata: after-leading-nl\n\n");
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].data, "after-leading-nl");

    // retry: without data: still updates parser retryMs()
    events.clear();
    parser.feed("retry: 3000\n\n");
    EXPECT_TRUE(events.empty());
    ASSERT_TRUE(parser.retryMs().has_value());
    EXPECT_EQ(*parser.retryMs(), 3000);

    // Content-Type media-type matching must be exact (not substring)
    EXPECT_TRUE(RequestDetail::isEventStreamContentType("text/event-stream"));
    EXPECT_TRUE(RequestDetail::isEventStreamContentType(
        " Text/Event-Stream ; charset=utf-8"));
    EXPECT_FALSE(
        RequestDetail::isEventStreamContentType("text/event-stream-invalid"));
    EXPECT_FALSE(RequestDetail::isEventStreamContentType(
        "application/json; note=text/event-stream"));
}

TEST(StabilizationHttp, CurlStoppedByCallbackIdleZeroAndSseContentType) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    req.get("http://127.0.0.1:5000/stream",
            OnData{[](std::string_view) { return StreamControl::Stop; }});
    const auto legacyStoppedResp = req.getResponse();
    EXPECT_EQ(legacyStoppedResp.status, 200);
    EXPECT_TRUE(legacyStoppedResp.stoppedByCallback);

    const auto stoppedResp = req.request(
        "GET", "http://127.0.0.1:5000/stream",
        OnData{[](std::string_view) { return StreamControl::Stop; }});
    EXPECT_EQ(stoppedResp.status, 200);
    EXPECT_TRUE(stoppedResp.stoppedByCallback);

    // IdleTimeout{0ms} disables idle timeout instead of timing out immediately
    std::string collected;
    const auto idleZeroResp = req.request(
        "GET", "http://127.0.0.1:5000/idle_stream?chunks=2&delay=0.1",
        IdleTimeout{std::chrono::milliseconds(0)},
        OnData{[&](std::string_view chunk) { collected.append(chunk); }});
    EXPECT_EQ(idleZeroResp.status, 200);
    EXPECT_FALSE(idleZeroResp.stoppedByCallback);
    EXPECT_EQ(collected, "chunk-0\nchunk-1\n");

    // 200 application/json should not be fed into OnSse
    std::vector<SseEvent> events;
    const auto jsonResp =
        req.request("GET", "http://127.0.0.1:5000/get",
                    Timeout{std::chrono::milliseconds(1500)},
                    OnSse{[&](const SseEvent &ev) { events.push_back(ev); }});
    EXPECT_EQ(jsonResp.status, 200);
    EXPECT_TRUE(events.empty());
    EXPECT_EQ(jsonResp.json()["method"].get<std::string>(), "GET");
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, PocoStreamingLatencyTimeoutIsolationAndSseContentType) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    // First chunk must arrive promptly without waiting for 8 KiB buffer fill
    const auto start = std::chrono::steady_clock::now();
    std::chrono::steady_clock::duration firstChunkLatency{};
    bool sawFirst = false;
    std::string streamed;
    const auto streamResp = req.request(
        "GET", "http://127.0.0.1:5000/idle_stream?chunks=2&delay=0.4",
        OnData{[&](std::string_view chunk) {
            if (!sawFirst) {
                sawFirst = true;
                firstChunkLatency = std::chrono::steady_clock::now() - start;
            }
            streamed.append(chunk);
        }});
    EXPECT_EQ(streamResp.status, 200);
    EXPECT_TRUE(sawFirst);
    EXPECT_LT(firstChunkLatency, std::chrono::milliseconds(250));
    EXPECT_EQ(streamed, "chunk-0\nchunk-1\n");

    // Temporary short timeout must not leak into subsequent request
    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/timeout_test",
                             Timeout{std::chrono::milliseconds(200)}),
                 std::runtime_error);

    // Slow stream (> 200ms) must succeed without temporary timeout leaking
    std::string afterTimeout;
    const auto slowOkResp = req.request(
        "GET", "http://127.0.0.1:5000/idle_stream?chunks=2&delay=0.4",
        OnData{[&](std::string_view chunk) { afterTimeout.append(chunk); }});
    EXPECT_EQ(slowOkResp.status, 200);
    EXPECT_EQ(afterTimeout, "chunk-0\nchunk-1\n");

    // Order of ConnectTimeout and Timeout must not clobber each other
    const auto orderedResp1 =
        req.request("GET", "http://127.0.0.1:5000/get",
                    ConnectTimeout{std::chrono::milliseconds(500)},
                    Timeout{std::chrono::milliseconds(2000)});
    EXPECT_EQ(orderedResp1.status, 200);

    const auto orderedResp2 =
        req.request("GET", "http://127.0.0.1:5000/get",
                    Timeout{std::chrono::milliseconds(2000)},
                    ConnectTimeout{std::chrono::milliseconds(500)});
    EXPECT_EQ(orderedResp2.status, 200);

    // Persistent setConnectTimeout survives across requests
    req.setConnectTimeout(std::chrono::milliseconds(500));
    EXPECT_EQ(req.request("GET", "http://127.0.0.1:5000/get").status, 200);

    // Session reuse after StreamControl::Stop and callback throw
    const auto stoppedPocoResp = req.request(
        "GET", "http://127.0.0.1:5000/stream",
        Timeout{std::chrono::milliseconds(1500)},
        OnData{[](std::string_view) { return StreamControl::Stop; }});
    EXPECT_EQ(stoppedPocoResp.status, 200);
    EXPECT_TRUE(stoppedPocoResp.stoppedByCallback);
    EXPECT_EQ(req.request("GET", "http://127.0.0.1:5000/get",
                          Timeout{std::chrono::milliseconds(1500)})
                  .status,
              200);

    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/stream",
                             Timeout{std::chrono::milliseconds(1500)},
                             OnData{[](std::string_view) {
                                 throw std::runtime_error("poco-cb-throw");
                             }}),
                 std::runtime_error);
    EXPECT_EQ(req.request("GET", "http://127.0.0.1:5000/get",
                          Timeout{std::chrono::milliseconds(1500)})
                  .status,
              200);

    // 200 application/json should not be fed into OnSse
    std::vector<SseEvent> events;
    const auto jsonResp =
        req.request("GET", "http://127.0.0.1:5000/get",
                    Timeout{std::chrono::milliseconds(1500)},
                    OnSse{[&](const SseEvent &ev) { events.push_back(ev); }});
    EXPECT_EQ(jsonResp.status, 200);
    EXPECT_TRUE(events.empty());
    EXPECT_EQ(jsonResp.json()["method"].get<std::string>(), "GET");
}
#endif

TEST(StabilizationUnit, UnifiedFormAndBodyConflictDetection) {
    {
        using namespace CurlRequestArgs;
        const Form f{Field{"grant_type", "authorization_code"},
                     Fields{{{"code", "a+b"}, {"verifier", "x y"}}}};
        EXPECT_EQ(f.body,
                  "grant_type=authorization_code&code=a%2Bb&verifier=x%20y");

        CurlHttpRequest req;
        EXPECT_THROW(req.post("http://127.0.0.1:5000/post",
                              Json(std::string("{}")), Json(std::string("{}"))),
                     std::logic_error);
        EXPECT_THROW(req.post("http://127.0.0.1:5000/post",
                              Json(std::string("{}")), Form{Field{"a", "1"}}),
                     std::logic_error);
        EXPECT_THROW(req.post("http://127.0.0.1:5000/post",
                              RawData{"abc", "text/plain"},
                              Multipart{Field{"a", "1"}}),
                     std::logic_error);
    }
#ifdef CPPREQUESTS_HAS_POCO
    {
        using namespace PocoRequestArgs;
        const Form f{Field{"grant_type", "authorization_code"},
                     Fields{{{"code", "a+b"}, {"verifier", "x y"}}}};
        EXPECT_EQ(f.body,
                  "grant_type=authorization_code&code=a%2Bb&verifier=x%20y");

        PocoHttpRequest req;
        EXPECT_THROW(req.post("http://127.0.0.1:5000/post",
                              Json(std::string("{}")), Json(std::string("{}"))),
                     std::logic_error);
        EXPECT_THROW(req.post("http://127.0.0.1:5000/post",
                              Json(std::string("{}")), Form{Field{"a", "1"}}),
                     std::logic_error);
    }
#endif
}

TEST(StabilizationHttp, CurlMultipartAndBinaryRawDataIntegrity) {
    using namespace CurlRequestArgs;
    CurlHttpRequest req;

    const auto mpResp = req.request(
        "POST", "http://127.0.0.1:5000/post",
        Multipart{Field{"purpose", "user_data"},
                  Fields{{{"a", "1"}, {"b", "2"}}},
                  Files{{{"testserver.py", CURSOURCEDIR "/testserver.py"}}}});
    EXPECT_EQ(mpResp.status, 200);
    const auto mpJson = mpResp.json();
    EXPECT_EQ(mpJson["files"]["testserver.py"].get<std::string>(),
              "testserver.py");
    EXPECT_EQ(mpJson["data"]["purpose"].get<std::string>(), "user_data");
    EXPECT_EQ(mpJson["data"]["a"].get<std::string>(), "1");
    EXPECT_EQ(mpJson["data"]["b"].get<std::string>(), "2");

    const std::vector<uint8_t> binaryPayload{'A', '\0', 'B', '\0', 'C'};
    const auto rawResp =
        req.request("PUT", "http://127.0.0.1:5000/put",
                    RawData{binaryPayload, "application/octet-stream"});
    EXPECT_EQ(rawResp.status, 200);
    EXPECT_EQ(rawResp.json()["raw_data"].get<std::string>(),
              std::string("A\0B\0C", 5));
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, PocoBinaryRawDataIntegrity) {
    using namespace PocoRequestArgs;
    PocoHttpRequest req;

    const std::vector<uint8_t> binaryPayload{'A', '\0', 'B', '\0', 'C'};
    const auto rawResp =
        req.request("PUT", "http://127.0.0.1:5000/put",
                    RawData{binaryPayload, "application/octet-stream"});
    EXPECT_EQ(rawResp.status, 200);
    EXPECT_EQ(rawResp.json()["raw_data"].get<std::string>(),
              std::string("A\0B\0C", 5));
}
#endif

TEST(StabilizationUnit, FieldsMultiplicityMetadataValidationAndRawDataSpan) {
    const RequestBody::Fields repeated{
        {{"tag", "cpp"}, {"tag", "http"}, {"tag", "network"}}};
    RequestDetail::UrlEncodedFormSink sink;
    repeated(sink);
    EXPECT_EQ(sink.str(), "tag=cpp&tag=http&tag=network");

    EXPECT_THROW(RequestDetail::validateMultipartMetadata("", "name"),
                 std::invalid_argument);
    EXPECT_THROW(RequestDetail::validateMultipartMetadata("a\r\nb", "name"),
                 std::invalid_argument);
    EXPECT_THROW(RequestDetail::validateMultipartMetadata(
                     std::string("a\0b", 3), "name"),
                 std::invalid_argument);
    EXPECT_THROW(RequestDetail::validateMultipartMetadata("a\"b", "name"),
                 std::invalid_argument);
    EXPECT_THROW(RequestDetail::validateMultipartMetadata("a\\b", "name"),
                 std::invalid_argument);
    EXPECT_NO_THROW(RequestDetail::validateMultipartMetadata(
        "", "filename", /*allowEmpty=*/true));

    const std::vector<uint8_t> bytes{'X', '\0', 'Y'};
    const CurlRequestArgs::RawData curlSpanRaw{std::span<const uint8_t>{bytes},
                                               "application/octet-stream"};
    EXPECT_EQ(curlSpanRaw.body, bytes);
#ifdef CPPREQUESTS_HAS_POCO
    const PocoRequestArgs::RawData pocoSpanRaw{std::span<const uint8_t>{bytes},
                                               "application/octet-stream"};
    EXPECT_EQ(pocoSpanRaw.body, bytes);
#endif
}

namespace {
template <class RequestT, class ArgsTag> void runSharedMultipartSuite() {
    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "cpprequests_mp_test";
    std::filesystem::create_directories(tmpDir);
    const std::filesystem::path binPath = tmpDir / "payload.bin";
    const std::filesystem::path txtPath = tmpDir / "note.txt";

    // Write binary payload with NULs and non-ASCII bytes; known SHA-256:
    // python3 -c "import hashlib;
    // print(hashlib.sha256(b'\x00\x01\xff\x00hello\x80\xfe').hexdigest())"
    const std::string binBytes("\x00\x01\xff\x00hello\x80\xfe", 11);
    {
        std::ofstream ofs(binPath, std::ios::binary | std::ios::trunc);
        ofs.write(binBytes.data(),
                  static_cast<std::streamsize>(binBytes.size()));
    }
    {
        std::ofstream ofs(txtPath, std::ios::binary | std::ios::trunc);
        ofs << "alpha\nbeta";
    }
    const std::string expectedBinSha =
        "ae0604edeb6b09d6f456539b8f9f5da9c10bef69f1de82eb9cc29fffea55950c";
    const std::string expectedTxtSha =
        "bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9";

    {
        RequestT req;
        // Part order, repeated fields, repeated files, custom filename & type
        const typename ArgsTag::Multipart mp{
            typename ArgsTag::Field{"first", "one\ntwo"},
            typename ArgsTag::File{"upload", binPath, "remote.bin",
                                   "application/x-custom-bin"},
            typename ArgsTag::Fields{{{"tag", "cpp"}, {"tag", "http"}}},
            typename ArgsTag::Files{
                {{"upload", txtPath, "renamed.txt", "text/markdown"},
                 {"upload", binPath}}},
            typename ArgsTag::Field{"last", "final"},
        };

        // Reuse the same const Multipart across two requests
        for (int attempt = 0; attempt < 2; ++attempt) {
            const auto resp = req.request(
                "POST", "http://127.0.0.1:5000/multipart_inspect", mp);
            ASSERT_EQ(resp.status, 200);
            const auto j = resp.json();
            const auto &parts = j["parts"];
            ASSERT_EQ(parts.size(), 7U);

            EXPECT_EQ(parts[0]["name"], "first");
            EXPECT_EQ(parts[0]["value"], "one\ntwo");

            EXPECT_EQ(parts[1]["name"], "upload");
            EXPECT_EQ(parts[1]["filename"], "remote.bin");
            EXPECT_EQ(parts[1]["content_type"], "application/x-custom-bin");
            EXPECT_EQ(parts[1]["size"], 11);
            EXPECT_EQ(parts[1]["sha256"], expectedBinSha);

            EXPECT_EQ(parts[2]["name"], "tag");
            EXPECT_EQ(parts[2]["value"], "cpp");
            EXPECT_EQ(parts[3]["name"], "tag");
            EXPECT_EQ(parts[3]["value"], "http");

            EXPECT_EQ(parts[4]["name"], "upload");
            EXPECT_EQ(parts[4]["filename"], "renamed.txt");
            EXPECT_EQ(parts[4]["content_type"], "text/markdown");
            EXPECT_EQ(parts[4]["size"], 10);
            EXPECT_EQ(parts[4]["sha256"], expectedTxtSha);

            EXPECT_EQ(parts[5]["name"], "upload");
            EXPECT_EQ(parts[5]["filename"], "payload.bin");
            EXPECT_EQ(parts[5]["size"], 11);
            EXPECT_EQ(parts[5]["sha256"], expectedBinSha);

            EXPECT_EQ(parts[6]["name"], "last");
            EXPECT_EQ(parts[6]["value"], "final");
        }

        // Framing header conflicts (via Headers{} in both orders and
        // persistent)
        EXPECT_THROW(req.request("POST",
                                 "http://127.0.0.1:5000/multipart_inspect", mp,
                                 typename ArgsTag::Headers{
                                     {{"Content-Type", "application/json"}}}),
                     std::logic_error);
        EXPECT_THROW(
            req.request("POST", "http://127.0.0.1:5000/multipart_inspect",
                        typename ArgsTag::Headers{{{"Content-Length", "123"}}},
                        mp),
            std::logic_error);
        EXPECT_THROW(
            req.request(
                "POST", "http://127.0.0.1:5000/multipart_inspect", mp,
                typename ArgsTag::Headers{{{"transfer-encoding", "chunked"}}}),
            std::logic_error);

        // Missing file throws, and request remains reusable afterwards
        EXPECT_THROW(
            req.request("POST", "http://127.0.0.1:5000/multipart_inspect",
                        typename ArgsTag::Multipart{
                            typename ArgsTag::Field{"ok", "1"},
                            typename ArgsTag::File{
                                "missing", tmpDir / "does_not_exist.bin"}}),
            std::exception);

        // Metadata injection rejected, and request remains reusable afterwards
        EXPECT_THROW(
            req.request("POST", "http://127.0.0.1:5000/multipart_inspect",
                        typename ArgsTag::Multipart{
                            typename ArgsTag::File{"bad\"name", binPath}}),
            std::invalid_argument);

        // Multipart combined with OnSse
        std::vector<SseEvent> events;
        const auto sseResp =
            req.request("POST", "http://127.0.0.1:5000/sse", mp,
                        typename ArgsTag::OnSse{[&](const SseEvent &ev) {
                            events.push_back(ev);
                            return StreamControl::Continue;
                        }});
        EXPECT_EQ(sseResp.status, 200);
        ASSERT_FALSE(events.empty());
        EXPECT_EQ(events.front().event, "start");
    }

    // Persistent default header conflict
    {
        RequestT req;
        req.setHeader("Content-Type", "application/json");
        EXPECT_THROW(
            req.request(
                "POST", "http://127.0.0.1:5000/multipart_inspect",
                typename ArgsTag::Multipart{typename ArgsTag::Field{"k", "v"}}),
            std::logic_error);
    }

    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
}

struct CurlTag {
    template <class... P> using Multipart = CurlRequestArgs::Multipart<P...>;
    using Field = CurlRequestArgs::Field;
    using Fields = CurlRequestArgs::Fields;
    using File = CurlRequestArgs::File;
    using Files = CurlRequestArgs::Files;
    using Memory = CurlRequestArgs::Memory;
    using Headers = CurlRequestArgs::Headers;
    using OnSse = CurlRequestArgs::OnSse;
    using Json = CurlRequestArgs::Json;
    using FollowRedirects = CurlRequestArgs::FollowRedirects;
    using MaxResponseSize = CurlRequestArgs::MaxResponseSize;
    using OnHeaders = CurlRequestArgs::OnHeaders;
};

#ifdef CPPREQUESTS_HAS_POCO
struct PocoTag {
    template <class... P> using Multipart = PocoRequestArgs::Multipart<P...>;
    using Field = PocoRequestArgs::Field;
    using Fields = PocoRequestArgs::Fields;
    using File = PocoRequestArgs::File;
    using Files = PocoRequestArgs::Files;
    using Memory = PocoRequestArgs::Memory;
    using Headers = PocoRequestArgs::Headers;
    using OnSse = PocoRequestArgs::OnSse;
    using Json = PocoRequestArgs::Json;
    using FollowRedirects = PocoRequestArgs::FollowRedirects;
    using MaxResponseSize = PocoRequestArgs::MaxResponseSize;
    using OnHeaders = PocoRequestArgs::OnHeaders;
};
#endif
} // namespace

TEST(StabilizationHttp, SharedMultipartIntegrityAndEdgeCasesCurl) {
    runSharedMultipartSuite<CurlHttpRequest, CurlTag>();
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, SharedMultipartIntegrityAndEdgeCasesPoco) {
    runSharedMultipartSuite<PocoHttpRequest, PocoTag>();
}
#endif

TEST(StabilizationUnit, HeaderValidationCustomModifierAndRedirectHelpers) {
    CurlHttpRequest curlReq;
    EXPECT_THROW(curlReq.setHeader("", "1"), std::invalid_argument);
    EXPECT_THROW(curlReq.setHeader("Bad Name", "1"), std::invalid_argument);
    EXPECT_THROW(curlReq.setHeader("Bad:Name", "1"), std::invalid_argument);
    EXPECT_THROW(curlReq.setHeader("X-Ok", "val\x01"), std::invalid_argument);

    auto customContentType = [](auto &req) {
        req.setHeader("Content-Type", "application/json");
    };
    EXPECT_THROW(curlReq.request("POST", "http://127.0.0.1:5000/post",
                                 CurlRequestArgs::Multipart{
                                     CurlRequestArgs::Field{"a", "1"}},
                                 customContentType),
                 std::logic_error);

#ifdef CPPREQUESTS_HAS_POCO
    PocoHttpRequest pocoReq;
    EXPECT_THROW(pocoReq.setHeader("", "1"), std::invalid_argument);
    EXPECT_THROW(pocoReq.setHeader("Bad Name", "1"), std::invalid_argument);
    EXPECT_THROW(pocoReq.setHeader("X-Ok", "val\r\n"), std::invalid_argument);

    EXPECT_THROW(pocoReq.request("POST", "http://127.0.0.1:5000/post",
                                 PocoRequestArgs::Multipart{
                                     PocoRequestArgs::Field{"a", "1"}},
                                 customContentType),
                 std::logic_error);
#endif

    // Native CURLU relative & origin resolution
    const auto rQuery = CurlDetail::resolveAndInspectRedirect(
        "https://API.Example.com/api/items?page=1", "?page=2");
    EXPECT_EQ(rQuery.nextUrl, "https://API.Example.com/api/items?page=2");
    EXPECT_EQ(rQuery.fromOrigin,
              (RequestDetail::ParsedOrigin{"https", "api.example.com", 443}));
    EXPECT_EQ(rQuery.toOrigin, rQuery.fromOrigin);

    const auto rDotDot = CurlDetail::resolveAndInspectRedirect(
        "http://127.0.0.1:5000/api/v1/items", "../users");
    EXPECT_EQ(rDotDot.nextUrl, "http://127.0.0.1:5000/api/users");

    // Redirect policy: cross-origin blocked by default, PUT/PATCH body blocked
    // on 301/302 cross-origin too
    const RequestDetail::ParsedOrigin o1{"http", "127.0.0.1", 5000};
    const RequestDetail::ParsedOrigin o2{"http", "127.0.0.1", 5001};
    EXPECT_THROW(RequestDetail::evaluateRedirectPolicy(302, "GET", false, o1,
                                                       o2, false, false),
                 std::runtime_error);
    EXPECT_THROW(RequestDetail::evaluateRedirectPolicy(301, "PUT", true, o1, o2,
                                                       true, false),
                 std::runtime_error);
    EXPECT_THROW(RequestDetail::evaluateRedirectPolicy(302, "PATCH", true, o1,
                                                       o2, true, false),
                 std::runtime_error);

    EXPECT_TRUE(RequestDetail::isSensitiveHeader("Authorization"));
    EXPECT_TRUE(RequestDetail::isSensitiveHeader("X-Api-Key"));
    EXPECT_TRUE(RequestDetail::isSensitiveHeader("Cookie"));
    EXPECT_FALSE(RequestDetail::isSensitiveHeader("Accept"));
}

#if !defined(_WIN32)
namespace {
struct SocketGuard {
    int fd{-1};
    SocketGuard() = default;
    explicit SocketGuard(int f) : fd(f) {}
    ~SocketGuard() noexcept {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    SocketGuard(const SocketGuard &) = delete;
    SocketGuard &operator=(const SocketGuard &) = delete;
};

class LoopbackSocketServer {
  public:
    template <class Handler> explicit LoopbackSocketServer(Handler handler) {
        listenFd_.fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listenFd_.fd < 0) {
            throw std::runtime_error("socket() failed");
        }
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(listenFd_.fd, reinterpret_cast<sockaddr *>(&addr),
                   sizeof(addr)) != 0 ||
            ::listen(listenFd_.fd, 4) != 0) {
            throw std::runtime_error("bind/listen failed");
        }
        socklen_t len = sizeof(addr);
        if (::getsockname(listenFd_.fd, reinterpret_cast<sockaddr *>(&addr),
                          &len) != 0) {
            throw std::runtime_error("getsockname failed");
        }
        port_ = ntohs(addr.sin_port);
        worker_ = std::jthread([this, h = std::move(handler)](
                                   std::stop_token stop) mutable {
            while (!stop.stop_requested()) {
                fd_set rfds;
                FD_ZERO(&rfds);
                FD_SET(listenFd_.fd, &rfds);
                timeval tv{0, 50000};
                if (::select(listenFd_.fd + 1, &rfds, nullptr, nullptr, &tv) <=
                    0) {
                    continue;
                }
                SocketGuard client(::accept(listenFd_.fd, nullptr, nullptr));
                if (client.fd < 0) {
                    continue;
                }
                timeval rcvTimeout{2, 0};
                (void)::setsockopt(client.fd, SOL_SOCKET, SO_RCVTIMEO,
                                   &rcvTimeout, sizeof(rcvTimeout));
                std::array<char, 4096> buf{};
                const ssize_t n = ::recv(client.fd, buf.data(), buf.size(), 0);
                if (n > 0) {
                    const std::string resp =
                        h(std::string_view(buf.data(), static_cast<size_t>(n)));
                    if (!resp.empty()) {
                        (void)::send(client.fd, resp.data(), resp.size(), 0);
                    }
                }
            }
        });
    }

    int port() const noexcept { return port_; }

  private:
    SocketGuard listenFd_;
    int port_{0};
    std::jthread worker_;
};

template <class RequestT, class ArgsTag>
void runSharedHeaderAndRedirectSuite() {
    RequestT req;

    // Repeated Set-Cookie headers preserved
    const auto cookieResp =
        req.request("GET", "http://127.0.0.1:5000/multi_cookie");
    EXPECT_EQ(cookieResp.status, 200);
    const auto cookies = cookieResp.headerValues("set-cookie");
    ASSERT_EQ(cookies.size(), 2U);
    EXPECT_EQ(cookies[0], "a=1; Path=/");
    EXPECT_EQ(cookies[1], "b=2; HttpOnly");

    // Redirects disabled by default
    const auto noRedirResp = req.request(
        "GET", "http://127.0.0.1:5000/redirect_to?code=302&target=/get");
    EXPECT_EQ(noRedirResp.status, 302);

    // Same-origin 302 POST -> GET drops body when FollowRedirects enabled
    const auto redir302 = req.request(
        "POST",
        "http://127.0.0.1:5000/redirect_to?code=302&target=/echo_headers",
        typename ArgsTag::FollowRedirects{true, 5},
        typename ArgsTag::Json(std::string("{\"x\":1}")));
    EXPECT_EQ(redir302.status, 200);
    EXPECT_EQ(redir302.json()["method"], "GET");
    EXPECT_EQ(redir302.json()["body"], "");

    // Same-origin 307 POST preserves method & body
    const auto redir307 = req.request(
        "POST",
        "http://127.0.0.1:5000/redirect_to?code=307&target=/echo_headers",
        typename ArgsTag::FollowRedirects{true, 5},
        typename ArgsTag::Json(std::string("{\"x\":1}")));
    EXPECT_EQ(redir307.status, 200);
    EXPECT_EQ(redir307.json()["method"], "POST");
    EXPECT_EQ(redir307.json()["body"], "{\"x\":1}");

    // Second loopback origin on 127.0.0.1:<portB> (avoids localhost ::1 issues)
    LoopbackSocketServer srvB([](std::string_view raw) -> std::string {
        const bool hasAuth =
            raw.find("Authorization:") != std::string_view::npos;
        const bool hasCookie = raw.find("Cookie:") != std::string_view::npos;
        const bool hasApiKey = raw.find("X-Api-Key:") != std::string_view::npos;
        const bool hasSafe =
            raw.find("X-Custom-Safe: hello") != std::string_view::npos;
        const std::string body =
            std::string("{\"auth\":") + (hasAuth ? "true" : "false") +
            ",\"cookie\":" + (hasCookie ? "true" : "false") +
            ",\"api_key\":" + (hasApiKey ? "true" : "false") +
            ",\"safe\":" + (hasSafe ? "true" : "false") + "}";
        return "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
               "Content-Length: " +
               std::to_string(body.size()) + "\r\n\r\n" + body;
    });

    const std::string targetOriginB =
        "http://127.0.0.1:" + std::to_string(srvB.port()) + "/echo";

    // Cross-origin redirect blocked by default when allowCrossOrigin == false
    EXPECT_THROW(
        req.request("GET",
                    "http://127.0.0.1:5000/redirect_to?code=302&target=" +
                        targetOriginB,
                    typename ArgsTag::FollowRedirects{true, 5, false}),
        std::runtime_error);

    // Cross-origin redirect with allowCrossOrigin == true strips credentials
    const auto crossRedir = req.request(
        "GET",
        "http://127.0.0.1:5000/redirect_to?code=302&target=" + targetOriginB,
        typename ArgsTag::FollowRedirects{true, 5, true},
        typename ArgsTag::Headers{{
            {"Authorization", "Bearer secret-token"},
            {"Cookie", "session=xyz"},
            {"X-Api-Key", "sk-secret"},
            {"X-Custom-Safe", "hello"},
        }});
    EXPECT_EQ(crossRedir.status, 200);
    const nlohmann::json crossJson = crossRedir.json();
    EXPECT_FALSE(crossJson["auth"].get<bool>());
    EXPECT_FALSE(crossJson["cookie"].get<bool>());
    EXPECT_FALSE(crossJson["api_key"].get<bool>());
    EXPECT_TRUE(crossJson["safe"].get<bool>());

    // Cross-origin 302 PUT with body and 307 POST with body are both blocked
    EXPECT_THROW(
        req.request("PUT",
                    "http://127.0.0.1:5000/redirect_to?code=302&target=" +
                        targetOriginB,
                    typename ArgsTag::FollowRedirects{true, 5, true},
                    typename ArgsTag::Json(std::string("{\"secret\":1}"))),
        std::runtime_error);
    EXPECT_THROW(
        req.request("POST",
                    "http://127.0.0.1:5000/redirect_to?code=307&target=" +
                        targetOriginB,
                    typename ArgsTag::FollowRedirects{true, 5, true},
                    typename ArgsTag::Json(std::string("{\"secret\":1}"))),
        std::runtime_error);
}
} // namespace

TEST(StabilizationHttp, SharedHeadersAndRedirectSecurityCurl) {
    runSharedHeaderAndRedirectSuite<CurlHttpRequest, CurlTag>();

    // Params must NOT be reapplied onto redirect target URL
    CurlHttpRequest req;
    const auto resp = req.request(
        "GET", "http://127.0.0.1:5000/redirect_to?code=302&target=/get",
        CurlRequestArgs::Params{{{"access_token", "top-secret"}}},
        CurlRequestArgs::FollowRedirects{true, 5});
    EXPECT_EQ(resp.status, 200);
    EXPECT_FALSE(resp.json()["params"].contains("access_token"));

    // 302 without Location header must preserve body in Curl
    LoopbackSocketServer noLocSrv([](std::string_view) {
        return std::string(
            "HTTP/1.1 302 Found\r\nContent-Length: 9\r\n\r\nkept-body");
    });
    const auto noLocResp = req.request(
        "GET", "http://127.0.0.1:" + std::to_string(noLocSrv.port()) + "/",
        CurlRequestArgs::FollowRedirects{true, 5});
    EXPECT_EQ(noLocResp.status, 302);
    EXPECT_EQ(noLocResp.text, "kept-body");
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, SharedHeadersAndRedirectSecurityPoco) {
    runSharedHeaderAndRedirectSuite<PocoHttpRequest, PocoTag>();
}
#endif
#endif

TEST(StabilizationUnit, RawDataByteConstraintsAndMemoryHelpers) {
    // ByteLike concept prevents silent narrowing of larger integer types
    static_assert(RequestBody::ByteLike<uint8_t>);
    static_assert(RequestBody::ByteLike<std::byte>);
    static_assert(RequestBody::ByteLike<char>);
    static_assert(!RequestBody::ByteLike<int>);
    static_assert(!RequestBody::ByteLike<uint32_t>);

    const std::array<uint32_t, 2> ints{0x11223344U, 0x55667788U};
    const auto asBytes = std::as_bytes(std::span{ints});
    const CurlRequestArgs::RawData rawBytes{asBytes,
                                            "application/octet-stream"};
    EXPECT_EQ(rawBytes.body.size(), 8U);

    // String literal with embedded NUL strips only the single trailing '\0'
    const CurlRequestArgs::RawData embeddedNul{"A\0B",
                                               "application/octet-stream"};
    EXPECT_EQ(embeddedNul.body, std::string("A\0B", 3));

    // Empty buffer
    const CurlRequestArgs::RawData emptyRaw{std::vector<uint8_t>{}};
    EXPECT_TRUE(emptyRaw.body.empty());

    // RawData with own contentType conflicts with Headers{Content-Type}
    CurlHttpRequest curlReq;
    EXPECT_THROW(
        curlReq.request(
            "PUT", "http://127.0.0.1:5000/put",
            CurlRequestArgs::RawData{std::string("hi"), "text/plain"},
            CurlRequestArgs::Headers{{{"Content-Type", "application/json"}}}),
        std::logic_error);

    // RawData without own contentType allows Headers{Content-Type}
    // (validated as non-conflicting at framing check)
    const auto memFromStr =
        RequestBody::Memory::from("doc", std::string_view("hello\0world", 11),
                                  "doc.bin", "application/octet-stream");
    EXPECT_EQ(memFromStr.name, "doc");
    EXPECT_EQ(memFromStr.data.size(), 11U);
    EXPECT_EQ(memFromStr.filename, "doc.bin");
}

namespace {
template <class RequestT, class ArgsTag> void runSharedMemoryAndMethodsSuite() {
    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "cpprequests_mem_test";
    std::filesystem::create_directories(tmpDir);
    const std::filesystem::path emptyFile = tmpDir / "empty.bin";
    const std::filesystem::path unicodeFile = tmpDir / "arquivo_ação.txt";
    {
        std::ofstream ofs(emptyFile, std::ios::binary | std::ios::trunc);
    }
    {
        std::ofstream ofs(unicodeFile, std::ios::binary | std::ios::trunc);
        ofs << "unicode-ok";
    }

    RequestT req;

    // Multipart rejected on GET/DELETE before transfer
    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/multipart_inspect",
                             typename ArgsTag::Multipart{
                                 typename ArgsTag::Field{"k", "v"}}),
                 std::logic_error);
    EXPECT_THROW(
        req.request(
            "DELETE", "http://127.0.0.1:5000/multipart_inspect",
            typename ArgsTag::Multipart{typename ArgsTag::Field{"k", "v"}}),
        std::logic_error);

    // Memory part (designated initializers) + empty field + empty file +
    // unicode path
    const std::vector<uint8_t> memBytes{'\x00', '\x01', 'M', 'E', 'M', '\x00'};
    const std::string expectedMemSha =
        "3a406bce8ca677128aab05fd1106b509645dff94c08940f9fd64b7cd390b596a";

    for (const std::string method : {"POST", "PUT", "PATCH"}) {
        const auto resp = req.request(
            method, "http://127.0.0.1:5000/multipart_inspect",
            typename ArgsTag::Multipart{
                typename ArgsTag::Field{"empty_field", ""},
                typename ArgsTag::Memory{
                    .name = "mem_file",
                    .data = memBytes,
                    .filename = "image.png",
                    .contentType = "image/png",
                },
                typename ArgsTag::File{.name = "empty_file", .path = emptyFile},
                typename ArgsTag::File{.name = "uni_file", .path = unicodeFile},
            });
        ASSERT_EQ(resp.status, 200) << "Method: " << method;
        const auto respJson = resp.json();
        const auto &parts = respJson["parts"];
        ASSERT_EQ(parts.size(), 4U);
        EXPECT_EQ(parts[0]["name"], "empty_field");
        EXPECT_EQ(parts[0]["value"], "");
        EXPECT_EQ(parts[1]["name"], "mem_file");
        EXPECT_EQ(parts[1]["filename"], "image.png");
        EXPECT_EQ(parts[1]["content_type"], "image/png");
        EXPECT_EQ(parts[1]["size"], 6);
        EXPECT_EQ(parts[1]["sha256"], expectedMemSha);
        EXPECT_EQ(parts[2]["name"], "empty_file");
        EXPECT_EQ(parts[2]["size"], 0);
        EXPECT_EQ(parts[3]["name"], "uni_file");
        EXPECT_EQ(parts[3]["size"], 10);
    }

    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
}
} // namespace

TEST(StabilizationHttp, SharedMemoryAndMultipartMethodsCurl) {
    runSharedMemoryAndMethodsSuite<CurlHttpRequest, CurlTag>();
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, SharedMemoryAndMultipartMethodsPoco) {
    runSharedMemoryAndMethodsSuite<PocoHttpRequest, PocoTag>();
}
#endif

#if !defined(_WIN32)
TEST(StabilizationHttp, CurlProxyWithCurlMultithreadAndTlsIsolation) {
    using namespace CurlRequestArgs;

    // 1. Ephemeral loopback HTTP proxy server (responds directly with request
    // target)
    std::string capturedFirstLine;
    {
        LoopbackSocketServer proxySrv([&](std::string_view reqStr) {
            const auto eol = reqStr.find("\r\n");
            capturedFirstLine = std::string(reqStr.substr(0, eol));
            const std::string body = "{\"proxied\":true}";
            return "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                   "Content-Length: " +
                   std::to_string(body.size()) + "\r\n\r\n" + body;
        });

        CurlHttpRequest req;
        const auto resp = req.request(
            "GET", "http://example.invalid/test",
            Proxy{"http://127.0.0.1:" + std::to_string(proxySrv.port())},
            WithCurl{[](CURL *handle) {
                curl_easy_setopt(handle, CURLOPT_USERAGENT, "CppReqTest/1.0");
            }});
        EXPECT_EQ(resp.status, 200);
        EXPECT_TRUE(resp.json()["proxied"].get<bool>());
        EXPECT_NE(capturedFirstLine.find("http://example.invalid/test"),
                  std::string::npos);

        // Next request on same client must NOT retain Proxy or WithCurl
        const auto directResp = req.request("GET", "http://127.0.0.1:5000/get");
        EXPECT_EQ(directResp.status, 200);
        EXPECT_FALSE(directResp.json()["headers"].contains("User-Agent") &&
                     directResp.json()["headers"]["User-Agent"] ==
                         "CppReqTest/1.0");

        // Explicit Proxy{""} disables any proxy
        const auto noProxyResp =
            req.request("GET", "http://127.0.0.1:5000/get", Proxy{""});
        EXPECT_EQ(noProxyResp.status, 200);
    }

    // 2. TLS CaInfo + VerifySsl isolation against local self-signed HTTPS
    // server
    const std::filesystem::path tlsDir =
        std::filesystem::temp_directory_path() / "cpprequests_tls_test";
    std::filesystem::create_directories(tlsDir);
    const std::filesystem::path certFile = tlsDir / "cert.pem";
    const std::filesystem::path keyFile = tlsDir / "key.pem";
    const std::filesystem::path portFile = tlsDir / "port.txt";

    const std::string genCmd =
        "openssl req -x509 -newkey rsa:2048 -nodes -keyout \"" +
        keyFile.string() + "\" -out \"" + certFile.string() +
        "\" -days 1 -subj \"/CN=127.0.0.1\" "
        "-addext \"subjectAltName=IP:127.0.0.1\" >/dev/null 2>&1";
    ASSERT_EQ(std::system(genCmd.c_str()), 0);

    const std::filesystem::path pyScript = tlsDir / "tls_server.py";
    {
        std::ofstream ofs(pyScript);
        ofs << "import http.server, ssl, sys\n"
            << "class H(http.server.BaseHTTPRequestHandler):\n"
            << "    def do_GET(self):\n"
            << "        self.send_response(200)\n"
            << "        self.send_header('Content-Length', '2')\n"
            << "        self.end_headers()\n"
            << "        self.wfile.write(b'ok')\n"
            << "    def log_message(self, *args): pass\n"
            << "srv = http.server.HTTPServer(('127.0.0.1', 0), H)\n"
            << "ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)\n"
            << "ctx.load_cert_chain(sys.argv[1], sys.argv[2])\n"
            << "srv.socket = ctx.wrap_socket(srv.socket, server_side=True)\n"
            << "with open(sys.argv[3], 'w') as f: "
               "f.write(str(srv.server_address[1]))\n"
            << "srv.serve_forever()\n";
    }
    const std::string srvCmd =
        "python3 \"" + pyScript.string() + "\" \"" + certFile.string() +
        "\" \"" + keyFile.string() + "\" \"" + portFile.string() +
        "\" & echo $! > \"" + (tlsDir / "pid.txt").string() + "\"";
    ASSERT_EQ(std::system(srvCmd.c_str()), 0);

    int tlsPort = 0;
    for (int i = 0; i < 50; ++i) {
        if (std::filesystem::exists(portFile)) {
            std::ifstream ifs(portFile);
            if (ifs >> tlsPort && tlsPort > 0) {
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    ASSERT_GT(tlsPort, 0);
    const std::string tlsUrl =
        "https://127.0.0.1:" + std::to_string(tlsPort) + "/";

    {
        CurlHttpRequest tlsReq;
        // Default VerifySsl(true) without CaInfo rejects self-signed cert
        EXPECT_THROW(tlsReq.request("GET", tlsUrl), CurlError);

        // CaInfo succeeds
        const auto okResp = tlsReq.request("GET", tlsUrl, CaInfo{certFile});
        EXPECT_EQ(okResp.status, 200);
        EXPECT_EQ(okResp.text, "ok");

        // VerifySsl{false} succeeds for that request only
        const auto insecureResp =
            tlsReq.request("GET", tlsUrl, VerifySsl{false});
        EXPECT_EQ(insecureResp.status, 200);

        // Next request on same client restores VerifySsl(true) and rejects
        EXPECT_THROW(tlsReq.request("GET", tlsUrl), CurlError);
    }

    // 3. Independent CurlHttpRequest instances in concurrent threads
    {
        std::atomic<int> okCount{0};
        std::jthread t1([&]() {
            CurlHttpRequest r1;
            if (r1.request("GET", "http://127.0.0.1:5000/get").status == 200) {
                okCount.fetch_add(1);
            }
        });
        std::jthread t2([&]() {
            CurlHttpRequest r2;
            if (r2.request("GET", "http://127.0.0.1:5000/get").status == 200) {
                okCount.fetch_add(1);
            }
        });
        t1.join();
        t2.join();
        EXPECT_EQ(okCount.load(), 2);
    }

    if (std::filesystem::exists(tlsDir / "pid.txt")) {
        std::ifstream pfs(tlsDir / "pid.txt");
        long pid = 0;
        if (pfs >> pid && pid > 0) {
            const std::string killCmd =
                "kill " + std::to_string(pid) + " 2>/dev/null || true";
            (void)std::system(killCmd.c_str());
        }
    }
    std::error_code ec;
    std::filesystem::remove_all(tlsDir, ec);
}
#endif

TEST(StabilizationUnit, RetryAfterParsingAndSystematicSseFragmentation) {
    EXPECT_EQ(RequestDetail::parseRetryAfter("120"), std::chrono::seconds(120));
    EXPECT_EQ(RequestDetail::parseRetryAfter("  0  "), std::chrono::seconds(0));
    EXPECT_EQ(RequestDetail::parseRetryAfter("Wed, 21 Oct 2015 07:28:00 GMT"),
              std::chrono::seconds(0));
    EXPECT_FALSE(RequestDetail::parseRetryAfter("").has_value());
    EXPECT_FALSE(RequestDetail::parseRetryAfter("not-a-date").has_value());

    const std::string payload = "\xEF\xBB\xBF: keepalive\r\n"
                                "event: delta\r\n"
                                "id: 42\r\n"
                                "retry: 500\r\n"
                                "data: line1\r"
                                "data: line2\n\r\n"
                                "data: [DONE]\n\n";

    // Systematic split at every possible byte boundary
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

namespace {
template <class RequestT, class ArgsTag> void runSharedErrorsAndLimitsSuite() {
    RequestT req;

    // 429 with Retry-After
    const auto rateResp =
        req.request("GET", "http://127.0.0.1:5000/rate_limit");
    EXPECT_EQ(rateResp.status, 429);
    EXPECT_FALSE(rateResp.ok());
    ASSERT_TRUE(rateResp.retryAfter().has_value());
    EXPECT_EQ(*rateResp.retryAfter(), std::chrono::seconds(5));

    // MaxResponseSize rejects oversized response and keeps client reusable
    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/get",
                             typename ArgsTag::MaxResponseSize{10}),
                 std::runtime_error);
    EXPECT_EQ(req.request("GET", "http://127.0.0.1:5000/get").status, 200);

    // MaxResponseSize also enforced on OnSse non-SSE fallback (/sse_error)
    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/sse_error",
                             typename ArgsTag::MaxResponseSize{5},
                             typename ArgsTag::OnSse{[](const SseEvent &) {}}),
                 std::runtime_error);
    EXPECT_EQ(req.request("GET", "http://127.0.0.1:5000/get").status, 200);

    // OnHeaders receives status and headers
    int hdrStatus = 0;
    std::string hdrCtype;
    const auto hdrResp = req.request(
        "GET", "http://127.0.0.1:5000/get",
        typename ArgsTag::OnHeaders{
            [&](int status, const std::map<std::string, std::string> &headers) {
                hdrStatus = status;
                for (const auto &[k, v] : headers) {
                    if (RequestDetail::equalsIgnoreCase(k, "Content-Type")) {
                        hdrCtype = v;
                    }
                }
            }});
    EXPECT_EQ(hdrResp.status, 200);
    EXPECT_EQ(hdrStatus, 200);
    EXPECT_NE(hdrCtype.find("application/json"), std::string::npos);
}
} // namespace

TEST(StabilizationHttp, SharedErrorsRetryAfterAndLimitsCurl) {
    runSharedErrorsAndLimitsSuite<CurlHttpRequest, CurlTag>();

    // Verify structured CurlError categories (Connection & Cancelled)
    CurlHttpRequest req;
    try {
        req.request("GET", "http://127.0.0.1:1/");
        FAIL() << "Expected CurlError";
    } catch (const CurlError &ex) {
        EXPECT_EQ(ex.category(), TransportErrorCategory::Connection);
    }

    std::stop_source stop;
    stop.request_stop();
    try {
        req.request("GET", "http://127.0.0.1:5000/get",
                    CurlRequestArgs::StopToken{stop.get_token()});
        FAIL() << "Expected CurlError";
    } catch (const CurlError &ex) {
        EXPECT_EQ(ex.category(), TransportErrorCategory::Cancelled);
    }

    // SaveToFile with pre-cancelled StopToken must NOT truncate existing file
    const auto keepPath = std::filesystem::temp_directory_path() /
                          "cpprequests_no_truncate_test.txt";
    {
        std::ofstream ofs(keepPath, std::ios::binary | std::ios::trunc);
        ofs << "preserve-me";
    }
    EXPECT_THROW(req.request("GET", "http://127.0.0.1:5000/stream",
                             CurlRequestArgs::StopToken{stop.get_token()},
                             CurlRequestArgs::SaveToFile{keepPath}),
                 CurlError);
    {
        std::ifstream ifs(keepPath, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(ifs)),
                            std::istreambuf_iterator<char>());
        EXPECT_EQ(content, "preserve-me");
    }
    std::filesystem::remove(keepPath);
}

#ifdef CPPREQUESTS_HAS_POCO
TEST(StabilizationHttp, SharedErrorsRetryAfterAndLimitsPoco) {
    runSharedErrorsAndLimitsSuite<PocoHttpRequest, PocoTag>();
}
#endif

TEST(StabilizationHttp, OpenAiTransportExperimentalIntegration) {
    using namespace RequestArgs;
    using namespace std::chrono_literals;

    HttpRequest client;
    const std::map<std::string, std::string> authHeaders{
        {"Authorization", "Bearer sk-test-key"},
    };

    // 1. Embeddings JSON request
    const auto embResp = client.request(
        "POST", "http://127.0.0.1:5000/v1/embeddings", Headers{authHeaders},
        Json(nlohmann::json{{"model", "text-embedding-3-small"},
                            {"input", "hello"}}),
        ConnectTimeout{5s}, Timeout{10s});
    EXPECT_EQ(embResp.status, 200);
    EXPECT_EQ(embResp.json()["model"], "text-embedding-3-small");

    // 2. Chat Completions SSE streaming with StopToken + IdleTimeout
    std::stop_source stop;
    std::string assembled;
    bool sawDone = false;
    const auto sseResp = client.request(
        "POST", "http://127.0.0.1:5000/v1/chat/completions",
        Headers{{{"Authorization", "Bearer sk-test-key"},
                 {"Accept", "text/event-stream"}}},
        Json(nlohmann::json{{"model", "gpt-4o-mini"}, {"stream", true}}),
        ConnectTimeout{5s}, IdleTimeout{10s}, Timeout{0s},
        StopToken{stop.get_token()}, OnSse{[&](const SseEvent &ev) {
            if (ev.data == "[DONE]") {
                sawDone = true;
                return StreamControl::Continue;
            }
            const auto chunk = nlohmann::json::parse(ev.data);
            assembled +=
                chunk["choices"][0]["delta"]["content"].get<std::string>();
            return StreamControl::Continue;
        }});
    EXPECT_EQ(sseResp.status, 200);
    EXPECT_TRUE(sawDone);
    EXPECT_EQ(assembled, "Olá mundo");

    // 3. Multipart upload from Memory + incremental SSE response
    const auto audioBytes = Memory::from("file", std::string("fake-wav-bytes"),
                                         "audio.wav", "audio/wav");
    std::vector<std::string> uploadEvents;
    const auto mpSseResp = client.request(
        "POST", "http://127.0.0.1:5000/v1/files?stream=1", Headers{authHeaders},
        Multipart{Field{"purpose", "assistants"}, audioBytes},
        OnSse{[&](const SseEvent &ev) {
            uploadEvents.push_back(ev.data);
            return StreamControl::Continue;
        }});
    EXPECT_EQ(mpSseResp.status, 200);
    ASSERT_EQ(uploadEvents.size(), 2U);
    EXPECT_EQ(nlohmann::json::parse(uploadEvents[0])["bytes"], 14);
    EXPECT_EQ(uploadEvents[1], "[DONE]");
}
