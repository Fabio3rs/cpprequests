#pragma once
#ifndef CURLHTTPREQUEST_HPP
#define CURLHTTPREQUEST_HPP

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#if __cplusplus >= 201703L
#include <chrono>
#endif

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
#include <nlohmann/json.hpp> // For JSON support
#endif

#include <curl/curl.h>

class CurlHttpRequest {
  public:
    // Constructor and Destructor
    CurlHttpRequest();
    ~CurlHttpRequest();

    int getResponseCode() const { return responseCode; }
    std::map<std::string, std::string> getResponseHeaders() const;
#if __cplusplus >= 201703L
    std::optional<std::string> getResponseHeader(const std::string &key) const {
        auto it = responseHeaders.find(key);
        if (it != responseHeaders.end()) {
            return it->second;
        }
        return std::nullopt;
    }
#else
    std::string getResponseHeader(const std::string &key) const {
        auto it = responseHeaders.find(key);
        if (it != responseHeaders.end()) {
            return it->second;
        }
        return "";
    }
#endif

    template <class Fun> auto getResponseAs(Fun decodeFun) {
        return decodeFun(responseBody);
    }

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    nlohmann::json getResponseJson() const {
        return nlohmann::json::parse(responseBody);
    }
#endif

    // Configuration
    CurlHttpRequest &
    setHeaders(const std::map<std::string, std::string> &headers) {
        for (const auto &header : headers) {
            setHeader(header.first, header.second);
        }
        return *this;
    }

    CurlHttpRequest &setHeader(const std::string &key,
                               const std::string &value);
    CurlHttpRequest &setTimeout(long timeout); // Timeout in seconds

#if __cplusplus >= 201703L
    CurlHttpRequest &setTimeout(std::chrono::seconds timeout) {
        setTimeout(timeout.count());

        return *this;
    }
#endif

    void setCurlOption(CURLoption option, long value) {
        curl_easy_setopt(curl, option, value);
    }

    CurlHttpRequest &setVerifySsl(bool verify);
    const std::string &sendCustomRequest(const std::string &method,
                                         const std::string &url,
                                         const std::string &body = "",
                                         const std::string &contentType = "");

    template <typename... Args>
    const std::string &sendRequest(const std::string &method,
                                   const std::string &url, Args &&...args) {
        responseBody.clear();
        responseHeaders.clear();
        responseCode = 0;

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBody);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, headerCallback);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &responseHeaders);

        (args(*this), ...);

        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, this->headers);

        CURLcode res = curl_easy_perform(curl);
        if (res != CURLE_OK) {
            throw std::runtime_error("cURL error: " +
                                     std::string(curl_easy_strerror(res)));
        }

        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &responseCode);
        return responseBody;
    }

    template <typename... Args>
    const std::string &get(const std::string &url, Args &&...args) {
        return sendRequest("GET", url, std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &post(const std::string &url, Args &&...args) {
        return sendRequest("POST", url, std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &put(const std::string &url, Args &&...args) {
        return sendRequest("PUT", url, std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &patch(const std::string &url, Args &&...args) {
        return sendRequest("PATCH", url, std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &delete_(const std::string &url, Args &&...args) {
        return sendRequest("DELETE", url, std::forward<Args>(args)...);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto get(Fun convertRet, const std::string &url, Args &&...args) {
        auto &res = sendRequest("GET", url, std::forward<Args>(args)...);

        return convertRet(res, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto post(Fun convertRet, const std::string &url, Args &&...args) {
        auto &res = sendRequest("POST", url, std::forward<Args>(args)...);

        return convertRet(res, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto put(Fun convertRet, const std::string &url, Args &&...args) {
        auto &res = sendRequest("PUT", url, std::forward<Args>(args)...);

        return convertRet(res, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto patch(Fun convertRet, const std::string &url, Args &&...args) {
        auto &res = sendRequest("PATCH", url, std::forward<Args>(args)...);

        return convertRet(res, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto delete_(Fun convertRet, const std::string &url, Args &&...args) {
        auto &res = sendRequest("DELETE", url, std::forward<Args>(args)...);

        return convertRet(res, responseCode);
    }

    // Helper Methods
    static size_t writeCallback(char *buffer, size_t size, size_t nmemb,
                                void *userdata);
    static size_t headerCallback(char *buffer, size_t size, size_t nmemb,
                                 void *userdata);
    std::string
    buildQueryString(const std::map<std::string, std::string> &params) const;

    // cURL Handle and Data
    CURL *curl;
    std::string responseBody;
    std::map<std::string, std::string> responseHeaders;
    int responseCode = 0;
    curl_slist *headers = nullptr;
    curl_mime *mime = nullptr;
};

namespace RequestArgs {

struct ResponseJson {
#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    auto operator()(const std::string &json, int /*ununse*/) const {
        return nlohmann::json::parse(json);
    }
#endif
};

struct Json {
    void operator()(CurlHttpRequest &request) const {
        request.setHeader("Content-Type", "application/json");

        curl_easy_setopt(request.curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(request.curl, CURLOPT_POSTFIELDSIZE, body.size());
    }

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    Json(const nlohmann::json &json) : body(json.dump()) {}
#endif

    Json(std::string json) : body(std::move(json)) {}
    Json() = default;

    std::string body;
};

template <class ContiguousContainer = std::vector<uint8_t>> struct RawData {
    RawData() = default;
    RawData(const ContiguousContainer &body,
            const std::string &contentType = "")
        : body(body), contentType(contentType) {}
    RawData(ContiguousContainer &&body, std::string contentType = "")
        : body(std::move(body)), contentType(std::move(contentType)) {}

    RawData(const RawData &) = default;
    RawData(RawData &&) = default;
    RawData &operator=(const RawData &) = default;
    RawData &operator=(RawData &&) = default;

    void operator()(CurlHttpRequest &request) const {
        curl_easy_setopt(request.curl, CURLOPT_POSTFIELDS, body.data());
        curl_easy_setopt(request.curl, CURLOPT_POSTFIELDSIZE, body.size());

        if (!contentType.empty()) {
            request.setHeader("Content-Type", contentType);
        }
    }

    ContiguousContainer body;
    std::string contentType;
};

struct Form {
    void operator()(CurlHttpRequest &request) const {
        request.setHeader("Content-Type", "application/x-www-form-urlencoded");

        curl_easy_setopt(request.curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(request.curl, CURLOPT_POSTFIELDSIZE, body.size());
    }

    std::string body;
};

struct Headers {
    void operator()(CurlHttpRequest &request) const {
        for (const auto &header : headers) {
            request.setHeader(header.first, header.second);
        }
    }

    std::map<std::string, std::string> headers;
};

struct Timeout {
    void operator()(CurlHttpRequest &request) const {
        request.setTimeout(timeout);
    }

    long timeout;

#if __cplusplus >= 201703L
    Timeout(std::chrono::seconds timeout) : timeout(timeout.count()) {}
#endif

    Timeout(long timeout) : timeout(timeout) {}
};

struct KeepAlive {
    void operator()(CurlHttpRequest &request) const {
        request.setHeader("Connection", "keep-alive");
        request.setCurlOption(CURLOPT_FRESH_CONNECT, 0L);
        request.setCurlOption(CURLOPT_FORBID_REUSE, 0L);
        request.setCurlOption(CURLOPT_TCP_KEEPALIVE, 1L);
        request.setCurlOption(
            CURLOPT_TCP_KEEPIDLE,
            keepIdle); // Time before sending keep-alive probes
        request.setCurlOption(
            CURLOPT_TCP_KEEPINTVL,
            keepInterval); // Interval between keep-alive probes
    }

    long keepIdle{120L};    // Default value in seconds
    long keepInterval{60L}; // Default value in seconds

    KeepAlive() = default;

    KeepAlive(long idle, long interval)
        : keepIdle(idle), keepInterval(interval) {}

#if __cplusplus >= 201703L
    KeepAlive(std::chrono::seconds idle, std::chrono::seconds interval)
        : keepIdle(idle.count()), keepInterval(interval.count()) {}
#endif
};

struct VerifySsl {
    void operator()(CurlHttpRequest &request) const {
        request.setVerifySsl(verify);
    }

    bool verify{true};
};

struct Cookies {
    void operator()(CurlHttpRequest &request) const {
        request.setHeader("Cookie", cookies);
    }

    std::string cookies;
};

struct Files {
    void operator()(CurlHttpRequest &request) const {
        if (files.empty()) {
            return;
        }

        if (!request.mime) {
            request.mime = curl_mime_init(request.curl);
        }

        for (const auto &file : files) {
            request.setHeader("Content-Type", "multipart/form-data");

            curl_mimepart *part = curl_mime_addpart(request.mime);
            curl_mime_name(part, file.name.c_str());
            curl_mime_filedata(part, file.filename.c_str());
        }

        curl_easy_setopt(request.curl, CURLOPT_MIMEPOST, request.mime);
    }

    struct File {
        std::string name;
        std::string filename;
    };

    std::vector<File> files;
};

struct Cert {
    Cert(const Cert &) = default;
    Cert(Cert &&) = default;
    Cert &operator=(const Cert &) = default;
    Cert &operator=(Cert &&) = default;
    void operator()(CurlHttpRequest &request) const {
        curl_easy_setopt(request.curl, CURLOPT_SSLCERT, cert.c_str());
    }

    std::string cert;
};

struct Params {
    void operator()(CurlHttpRequest &request) const {
        if (params.empty()) {
            return;
        }

        const char *url = nullptr;
        curl_easy_getinfo(request.curl, CURLINFO_EFFECTIVE_URL, &url);

        std::string fullUrl = url;

        if (fullUrl.find_first_of('?') != std::string::npos) {
            fullUrl += "&";
        } else {
            fullUrl += "?";
        }

        fullUrl += request.buildQueryString(params);

        curl_easy_setopt(request.curl, CURLOPT_URL, fullUrl.c_str());
    }

    std::map<std::string, std::string> params;
};

} // namespace RequestArgs

#endif // CURLHTTPREQUEST_HPP
