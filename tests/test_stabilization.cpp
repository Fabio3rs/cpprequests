#include "CppRequests.hpp"
#include "CurlHttpRequest.hpp"
#include "PocoHttpRequest.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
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
    const PocoRequestArgs::RawData pocoSpanRaw{std::span<const uint8_t>{bytes},
                                             "application/octet-stream"};
    EXPECT_EQ(pocoSpanRaw.body, bytes);
}

namespace {
template <class RequestT, class ArgsTag> void runSharedMultipartSuite() {
    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "cpprequests_mp_test";
    std::filesystem::create_directories(tmpDir);
    const std::filesystem::path binPath = tmpDir / "payload.bin";
    const std::filesystem::path txtPath = tmpDir / "note.txt";

    // Write binary payload with NULs and non-ASCII bytes; known SHA-256:
    // python3 -c "import hashlib; print(hashlib.sha256(b'\x00\x01\xff\x00hello\x80\xfe').hexdigest())"
    const std::string binBytes("\x00\x01\xff\x00hello\x80\xfe", 11);
    {
        std::ofstream ofs(binPath, std::ios::binary | std::ios::trunc);
        ofs.write(binBytes.data(), static_cast<std::streamsize>(binBytes.size()));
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

        // Framing header conflicts (via Headers{} in both orders and persistent)
        EXPECT_THROW(
            req.request("POST", "http://127.0.0.1:5000/multipart_inspect", mp,
                        typename ArgsTag::Headers{
                            {{"Content-Type", "application/json"}}}),
            std::logic_error);
        EXPECT_THROW(
            req.request("POST", "http://127.0.0.1:5000/multipart_inspect",
                        typename ArgsTag::Headers{
                            {{"Content-Length", "123"}}},
                        mp),
            std::logic_error);
        EXPECT_THROW(
            req.request("POST", "http://127.0.0.1:5000/multipart_inspect", mp,
                        typename ArgsTag::Headers{
                            {{"transfer-encoding", "chunked"}}}),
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
                        typename ArgsTag::Multipart{typename ArgsTag::File{
                            "bad\"name", binPath}}),
            std::invalid_argument);

        // Multipart combined with OnSse
        std::vector<SseEvent> events;
        const auto sseResp = req.request(
            "POST", "http://127.0.0.1:5000/sse", mp,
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
            req.request("POST", "http://127.0.0.1:5000/multipart_inspect",
                        typename ArgsTag::Multipart{
                            typename ArgsTag::Field{"k", "v"}}),
            std::logic_error);
    }

    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
}

struct CurlTag {
    template <class... P>
    using Multipart = CurlRequestArgs::Multipart<P...>;
    using Field = CurlRequestArgs::Field;
    using Fields = CurlRequestArgs::Fields;
    using File = CurlRequestArgs::File;
    using Files = CurlRequestArgs::Files;
    using Headers = CurlRequestArgs::Headers;
    using OnSse = CurlRequestArgs::OnSse;
};

struct PocoTag {
    template <class... P>
    using Multipart = PocoRequestArgs::Multipart<P...>;
    using Field = PocoRequestArgs::Field;
    using Fields = PocoRequestArgs::Fields;
    using File = PocoRequestArgs::File;
    using Files = PocoRequestArgs::Files;
    using Headers = PocoRequestArgs::Headers;
    using OnSse = PocoRequestArgs::OnSse;
};
} // namespace

TEST(StabilizationHttp, SharedMultipartIntegrityAndEdgeCasesCurl) {
    runSharedMultipartSuite<CurlHttpRequest, CurlTag>();
}

TEST(StabilizationHttp, SharedMultipartIntegrityAndEdgeCasesPoco) {
    runSharedMultipartSuite<PocoHttpRequest, PocoTag>();
}
