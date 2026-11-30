#pragma once
#include "RequestBody.hpp"
#include <algorithm>
#include <cctype>
#include <concepts>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

enum class StreamControl { Continue, Stop };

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

inline std::function<StreamControl(std::string_view)>
makeFileWriter(const std::filesystem::path &path) {
    auto file = std::make_shared<std::ofstream>(path, std::ios::binary |
                                                          std::ios::trunc);
    if (!file->is_open()) {
        throw std::runtime_error("Failed to open file for writing: " +
                                 path.string());
    }
    auto inner = makeStreamWriter(*file);
    return [file,
            inner = std::move(inner)](std::string_view chunk) -> StreamControl {
        return inner(chunk);
    };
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
    constexpr std::string_view target = "text/event-stream";
    if (contentType.size() != target.size()) {
        return false;
    }
    return std::equal(contentType.begin(), contentType.end(), target.begin(),
                      [](char a, char b) {
                          return std::tolower(static_cast<unsigned char>(a)) ==
                                 std::tolower(static_cast<unsigned char>(b));
                      });
}
} // namespace RequestDetail

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
#include <nlohmann/json.hpp>
#endif

struct HttpResponse {
    int status{0};
    std::map<std::string, std::string> headers;
    std::string text;
    bool stoppedByCallback{false};

    bool ok() const { return status >= 200 && status < 300; }

    std::optional<std::string> header(const std::string &key) const {
        auto it = headers.find(key);
        if (it != headers.end()) {
            return it->second;
        }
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
