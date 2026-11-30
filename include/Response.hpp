#pragma once
#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
#include <nlohmann/json.hpp>
#endif

struct HttpResponse {
    int status{0};
    std::map<std::string, std::string> headers;
    std::string text;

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
