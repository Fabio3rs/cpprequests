#pragma once
#include "RequestBody.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <concepts>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

enum class StreamControl { Continue, Stop };

enum class TransportErrorCategory {
    None,
    Dns,
    Connection,
    Timeout,
    Cancelled,
    Tls,
    ReadWrite,
    Protocol,
    Callback,
    Unknown,
};

namespace RequestDetail {
template <class Fn>
    requires std::invocable<Fn &, std::string_view>
inline std::function<StreamControl(std::string_view)> makeDataCallback(Fn fn) {
    using Ret = std::invoke_result_t<Fn &, std::string_view>;
    if constexpr (std::is_same_v<Ret, StreamControl>) {
        return std::function<StreamControl(std::string_view)>(std::move(fn));
    } else {
        static_assert(std::is_void_v<Ret>,
                      "OnData callback must return void or StreamControl");
        return [f = std::move(fn)](std::string_view chunk) mutable {
            f(chunk);
            return StreamControl::Continue;
        };
    }
}

inline void appendResponseChunk(std::string &buffer, std::string_view chunk,
                                std::size_t maxResponseSize) {
    if (maxResponseSize > 0 &&
        chunk.size() >
            maxResponseSize - std::min(buffer.size(), maxResponseSize)) {
        throw std::runtime_error(
            "Response body exceeded MaxResponseSize limit");
    }
    buffer.append(chunk);
}

inline std::function<StreamControl(std::string_view)>
makeStreamWriter(std::ostream &out) {
    return [&out](std::string_view chunk) -> StreamControl {
        if (!chunk.empty()) {
            out.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
            if (!out) {
                throw std::runtime_error(
                    "Failed to write streamed data to output stream");
            }
        }
        return StreamControl::Continue;
    };
}

struct ResponseSink {
    std::function<StreamControl(std::string_view)> onData;
    std::function<void()> onComplete;

    explicit operator bool() const noexcept {
        return static_cast<bool>(onData);
    }
};

inline ResponseSink makeFileWriter(const std::filesystem::path &path) {
    struct State {
        std::filesystem::path filePath;
        std::ofstream file;
        bool opened{false};

        void ensureOpen() {
            if (!opened) {
                file.open(filePath, std::ios::binary | std::ios::trunc);
                if (!file.is_open()) {
                    throw std::runtime_error(
                        "Failed to open file for writing: " +
                        filePath.string());
                }
                opened = true;
            }
        }

        void finalize() {
            ensureOpen();
            file.flush();
            file.close();
            if (!file) {
                throw std::runtime_error("Failed to flush/close output file: " +
                                         filePath.string());
            }
        }
    };
    auto state = std::make_shared<State>(State{path, {}, false});
    ResponseSink sink;
    sink.onData = [state](std::string_view chunk) -> StreamControl {
        state->ensureOpen();
        if (!chunk.empty()) {
            state->file.write(chunk.data(),
                              static_cast<std::streamsize>(chunk.size()));
            if (!state->file) {
                throw std::runtime_error(
                    "Failed to write streamed data to file: " +
                    state->filePath.string());
            }
        }
        return StreamControl::Continue;
    };
    sink.onComplete = [state]() { state->finalize(); };
    return sink;
}

inline bool isEventStreamContentType(std::string_view contentType) {
    const std::size_t semi = contentType.find(';');
    if (semi != std::string_view::npos) {
        contentType = contentType.substr(0, semi);
    }
    while (!contentType.empty() &&
           std::isspace(static_cast<unsigned char>(contentType.front()))) {
        contentType.remove_prefix(1);
    }
    while (!contentType.empty() &&
           std::isspace(static_cast<unsigned char>(contentType.back()))) {
        contentType.remove_suffix(1);
    }
    constexpr std::string_view target = MediaType::SSE;
    if (contentType.size() != target.size()) {
        return false;
    }
    return std::equal(contentType.begin(), contentType.end(), target.begin(),
                      [](char a, char b) {
                          return std::tolower(static_cast<unsigned char>(a)) ==
                                 std::tolower(static_cast<unsigned char>(b));
                      });
}

inline std::optional<std::chrono::seconds>
parseRetryAfter(std::string_view value) {
    while (!value.empty() &&
           std::isspace(static_cast<unsigned char>(value.front()))) {
        value.remove_prefix(1);
    }
    while (!value.empty() &&
           std::isspace(static_cast<unsigned char>(value.back()))) {
        value.remove_suffix(1);
    }
    if (value.empty()) {
        return std::nullopt;
    }

    bool allDigits = true;
    for (char ch : value) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) {
            allDigits = false;
            break;
        }
    }
    if (allDigits) {
        try {
            const long long secs = std::stoll(std::string(value));
            if (secs < 0) {
                return std::nullopt;
            }
            return std::chrono::seconds(secs);
        } catch (...) {
            return std::nullopt;
        }
    }

    // IMF-fixdate / RFC 1123: "Wed, 21 Oct 2015 07:28:00 GMT"
    std::tm tm{};
    std::istringstream iss{std::string(value)};
    iss.imbue(std::locale::classic());
    iss >> std::get_time(&tm, "%a, %d %b %Y %H:%M:%S GMT");
    if (iss.fail()) {
        return std::nullopt;
    }
#if defined(_WIN32)
    const std::time_t targetTime = _mkgmtime(&tm);
#else
    const std::time_t targetTime = ::timegm(&tm);
#endif
    if (targetTime == static_cast<std::time_t>(-1)) {
        return std::nullopt;
    }
    const auto targetTp = std::chrono::system_clock::from_time_t(targetTime);
    const auto nowTp = std::chrono::system_clock::now();
    if (targetTp <= nowTp) {
        return std::chrono::seconds(0);
    }
    return std::chrono::duration_cast<std::chrono::seconds>(targetTp - nowTp);
}
} // namespace RequestDetail

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
#include <nlohmann/json.hpp>
#endif

struct HttpResponse {
    int status{0};
    std::map<std::string, std::string> headers;
    std::vector<std::pair<std::string, std::string>> rawHeaders;
    std::string text;
    bool stoppedByCallback{false};
    bool partial{false};

    [[nodiscard]] constexpr bool isInformational() const noexcept {
        return HttpStatus::INFORMATIONAL_RANGE.contains(status);
    }
    [[nodiscard]] constexpr bool ok() const noexcept {
        return HttpStatus::SUCCESS_RANGE.contains(status);
    }
    [[nodiscard]] constexpr bool isRedirect() const noexcept {
        return HttpStatus::REDIRECT_RANGE.contains(status);
    }
    [[nodiscard]] constexpr bool isClientError() const noexcept {
        return HttpStatus::CLIENT_ERROR_RANGE.contains(status);
    }
    [[nodiscard]] constexpr bool isServerError() const noexcept {
        return HttpStatus::SERVER_ERROR_RANGE.contains(status);
    }
    [[nodiscard]] constexpr bool isError() const noexcept {
        return isClientError() || isServerError();
    }

    std::optional<std::chrono::seconds> retryAfter() const {
        if (auto h = header(HttpHeader::RETRY_AFTER)) {
            return RequestDetail::parseRetryAfter(*h);
        }
        return std::nullopt;
    }

    std::vector<std::string> headerValues(std::string_view key) const {
        std::vector<std::string> values;
        for (const auto &kv : rawHeaders) {
            if (RequestDetail::equalsIgnoreCase(kv.first, key)) {
                values.push_back(kv.second);
            }
        }
        if (values.empty()) {
            if (auto single = header(key)) {
                values.push_back(*single);
            }
        }
        return values;
    }

    std::optional<std::string> header(std::string_view key) const {
        auto ieq = [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        };
        for (const auto &kv : headers) {
            if (kv.first.size() == key.size() &&
                std::equal(kv.first.begin(), kv.first.end(), key.begin(),
                           ieq)) {
                return kv.second;
            }
        }
        return std::nullopt;
    }

    void raiseForStatus() const {
        if (!ok()) {
            throw std::runtime_error("HTTP error: status " +
                                     std::to_string(status));
        }
    }

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    nlohmann::json json() const { return nlohmann::json::parse(text); }
#endif
};
