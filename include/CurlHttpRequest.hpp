#pragma once
#ifndef CURLHTTPREQUEST_HPP
#define CURLHTTPREQUEST_HPP

#include <algorithm>
#include <array>
#include <cctype>
#include <concepts>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if __cplusplus >= 201703L
#include <chrono>
#endif

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
#include <nlohmann/json.hpp> // For JSON support
#endif

#include "Response.hpp"
#include <curl/curl.h>

namespace CurlDetail {
/**
 * @brief RAII curl CURL* deallocator curl_easy_cleanup
 */
class curlraii {
  public:
    void operator()(CURL *curl) { curl_easy_cleanup(curl); }
};

/**
 * @brief RAII curl curl_slist deallocator curl_slist_free_all
 */
class curlslitraii {
  public:
    void operator()(curl_slist *curl) { curl_slist_free_all(curl); }
};

class curlmimeraii {
  public:
    void operator()(curl_mime *mime) { curl_mime_free(mime); }
};

/**
 * @brief RAII curl typedefs with unique_ptr
 */
typedef std::unique_ptr<CURL, curlraii> curlraii_t;
typedef std::unique_ptr<curl_slist, curlslitraii> curlslitraii_t;
typedef std::unique_ptr<curl_mime, curlmimeraii> curlmimeraii_t;

inline void checkCurl(CURLcode code, const char *op) {
    if (code != CURLE_OK) {
        throw std::runtime_error(std::string(op) + ": " +
                                 curl_easy_strerror(code));
    }
}

inline void validateHeaderPart(const std::string &value, const char *label) {
    if (value.find_first_of("\r\n\0", 0, 3) != std::string::npos) {
        throw std::invalid_argument(
            std::string("Invalid control character in ") + label);
    }
}

inline std::string urlEncode(const std::string &value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size());
    for (char ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0x0F]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}
} // namespace CurlDetail

// RAII wrapper for curl_slist
class CurlSlist {
  public:
    CurlSlist() = default;
    ~CurlSlist() = default;

    curl_slist *get() { return list.get(); }
    CurlDetail::curlslitraii_t &get_ptr() { return list; }

    // Delete copy operations
    CurlSlist(const CurlSlist &) = delete;
    CurlSlist &operator=(const CurlSlist &) = delete;

    CurlSlist &setHeader(const std::string &key, const std::string &value) {
        CurlDetail::validateHeaderPart(key, "header name");
        CurlDetail::validateHeaderPart(value, "header value");
        return append(key + ": " + value);
    }

    CurlSlist &append(const std::string &header) {
        CurlDetail::validateHeaderPart(header, "header");
        curl_slist *updated =
            curl_slist_append(this->list.get(), header.c_str());
        if (!updated) {
            throw std::bad_alloc{};
        }

        if (this->list.get() != updated) {
            this->list.reset(updated);
        }

        return *this;
    }

    // Allow move
    CurlSlist(CurlSlist &&other) noexcept : list(std::move(other.list)) {
        other.list = nullptr;
    }

    CurlSlist &operator=(CurlSlist &&other) noexcept {
        if (this != &other) {
            list = std::move(other.list);
        }
        return *this;
    }

  private:
    CurlDetail::curlslitraii_t list;
};

class CurlHttpRequest {
  public:
    // Builder class for request configuration
    class Builder {
      public:
        Builder() = default;

        Builder &withHeader(const std::string &key, const std::string &value) {
            headers[key] = value;
            return *this;
        }

        Builder &
        withHeaders(const std::map<std::string, std::string> &newHeaders) {
            headers.insert(newHeaders.begin(), newHeaders.end());
            return *this;
        }

        Builder &withTimeout(long timeout) {
            this->timeout = timeout;
            return *this;
        }

#if __cplusplus >= 201703L
        Builder &withTimeout(std::chrono::seconds timeout) {
            this->timeout = timeout.count();
            return *this;
        }
#endif

        Builder &withVerifySsl(bool verify) {
            this->verifySsl = verify;
            return *this;
        }

        Builder &withLogging(std::function<void(const std::string &)> logger) {
            this->logger = std::move(logger);
            return *this;
        }

        Builder &withRetries(int maxRetries, long retryDelay) {
            this->maxRetries = maxRetries;
            this->retryDelay = retryDelay;
            return *this;
        }

        CurlHttpRequest build() {
            CurlHttpRequest request;
            request.setHeaders(headers);
            if (timeout)
                request.setTimeout(*timeout);
            request.setVerifySsl(verifySsl);
            if (logger)
                request.setLogger(std::move(logger));
            if (maxRetries) {
                request.setMaxRetries(*maxRetries);
                request.setRetryDelay(*retryDelay);
            }
            return request;
        }

      private:
        std::map<std::string, std::string> headers;
        std::optional<long> timeout;
        bool verifySsl = true;
        std::function<void(const std::string &)> logger;
        std::optional<int> maxRetries;
        std::optional<long> retryDelay;
    };

    // Static builder creation method
    static Builder builder() { return Builder(); }

    // Constructor and Destructor
    CurlHttpRequest();
    ~CurlHttpRequest();

    // Move semantics
    CurlHttpRequest(CurlHttpRequest &&other) noexcept;
    CurlHttpRequest &operator=(CurlHttpRequest &&other) noexcept;

    // Delete copy operations
    CurlHttpRequest(const CurlHttpRequest &) = delete;
    CurlHttpRequest &operator=(const CurlHttpRequest &) = delete;

    int getResponseCode() const { return responseCode; }
    std::map<std::string, std::string> getResponseHeaders() const;
#if __cplusplus >= 201703L
    std::optional<std::string> getResponseHeader(const std::string &key) const {
        auto it = responseHeaders.find(key);
        if (it != responseHeaders.end()) {
            return it->second;
        }
        auto ieq = [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        };
        for (const auto &kv : responseHeaders) {
            if (kv.first.size() == key.size() &&
                std::equal(kv.first.begin(), kv.first.end(), key.begin(),
                           ieq)) {
                return kv.second;
            }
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

    HttpResponse getResponse() const {
        HttpResponse resp;
        resp.status = responseCode;
        resp.text = responseBody;
        resp.headers = responseHeaders;
        return resp;
    }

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
    CurlHttpRequest &setFollowRedirects(bool enable, long max = 5);

#if __cplusplus >= 201703L
    CurlHttpRequest &setTimeout(std::chrono::seconds timeout) {
        setTimeout(timeout.count());

        return *this;
    }
#endif

    void setCurlOption(CURLoption option, long value) {
        CurlDetail::checkCurl(curl_easy_setopt(curl.get(), option, value),
                              "curl_easy_setopt");
    }

    CurlHttpRequest &setVerifySsl(bool verify);

    // New methods for logging and retries
    void setLogger(std::function<void(const std::string &)> newLogger) {
        logger = std::move(newLogger);
    }

    void setMaxRetries(int retries) { maxRetries = retries; }

    void setRetryDelay(long delay) { retryDelay = delay; }

    // Modified sendRequest to include logging and retries
    template <typename... Args>
    HttpResponse sendRequest(const std::string &method, const std::string &url,
                             Args &&...args) {
        responseBody.clear();
        responseHeaders.clear();
        responseCode = 0;

        int attempts = 0;
        CURLcode res = CURLE_OK;

        do {
            if (attempts > 0 && logger) {
                std::stringstream ss;
                ss << "Retrying request to " << url << " (attempt "
                   << attempts + 1 << "/" << maxRetries + 1 << ")";
                logger(ss.str());
            }

            curl_easy_reset(curl.get());

            CurlSlist reqHeaders;
            for (const auto &kv : defaultHeaders) {
                reqHeaders.setHeader(kv.first, kv.second);
            }

            struct ScopeGuard {
                CurlHttpRequest &self;
                ~ScopeGuard() {
                    self.activeHeaders = nullptr;
                    self.mime.reset();
                    self.currentUrl.clear();
                }
            } guard{*this};

            activeHeaders = &reqHeaders;
            currentUrl = url;

            applyVerifySsl(verifySsl);
            applyFollowRedirects(followRedirects, maxRedirects);
            if (defaultTimeout.has_value()) {
                applyTimeout(*defaultTimeout);
            }

            CurlDetail::checkCurl(
                curl_easy_setopt(curl.get(), CURLOPT_URL, currentUrl.c_str()),
                "CURLOPT_URL");
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_CUSTOMREQUEST,
                                                   method.c_str()),
                                  "CURLOPT_CUSTOMREQUEST");
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_WRITEFUNCTION,
                                                   writeCallback),
                                  "CURLOPT_WRITEFUNCTION");
            CurlDetail::checkCurl(
                curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &responseBody),
                "CURLOPT_WRITEDATA");
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_HEADERFUNCTION,
                                                   headerCallback),
                                  "CURLOPT_HEADERFUNCTION");
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_HEADERDATA,
                                                   &responseHeaders),
                                  "CURLOPT_HEADERDATA");

            (args(*this), ...);

            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_HTTPHEADER,
                                                   reqHeaders.get()),
                                  "CURLOPT_HTTPHEADER");

            res = curl_easy_perform(curl.get());

            if (res == CURLE_OK) {
                long status = 0;
                CurlDetail::checkCurl(curl_easy_getinfo(curl.get(),
                                                        CURLINFO_RESPONSE_CODE,
                                                        &status),
                                      "CURLINFO_RESPONSE_CODE");
                responseCode = static_cast<int>(status);
            }

            if (logger) {
                std::stringstream ss;
                ss << method << " " << url
                   << " - Response Code: " << responseCode;
                if (res != CURLE_OK) {
                    ss << " - Error: " << curl_easy_strerror(res);
                }
                logger(ss.str());
            }

            if (res == CURLE_OK) {
                break;
            }

            responseBody.clear();
            responseHeaders.clear();
            responseCode = 0;

            attempts++;
            if (attempts <= maxRetries) {
                std::this_thread::sleep_for(
                    std::chrono::milliseconds(retryDelay));
            }
        } while (attempts <= maxRetries);

        if (res != CURLE_OK) {
            throw std::runtime_error("cURL error: " +
                                     std::string(curl_easy_strerror(res)));
        }

        HttpResponse httpResponse;
        httpResponse.status = responseCode;
        httpResponse.text = responseBody;
        httpResponse.headers = responseHeaders;
        return httpResponse;
    }

    template <typename... Args>
    HttpResponse request(const std::string &method, const std::string &url,
                         Args &&...args) {
        return sendRequest(method, url, std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &get(const std::string &url, Args &&...args) {
        sendRequest("GET", url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &post(const std::string &url, Args &&...args) {
        sendRequest("POST", url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &put(const std::string &url, Args &&...args) {
        sendRequest("PUT", url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &patch(const std::string &url, Args &&...args) {
        sendRequest("PATCH", url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &delete_(const std::string &url, Args &&...args) {
        sendRequest("DELETE", url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto get(Fun convertRet, const std::string &url, Args &&...args) {
        sendRequest("GET", url, std::forward<Args>(args)...);

        return convertRet(responseBody, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto post(Fun convertRet, const std::string &url, Args &&...args) {
        sendRequest("POST", url, std::forward<Args>(args)...);

        return convertRet(responseBody, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto put(Fun convertRet, const std::string &url, Args &&...args) {
        sendRequest("PUT", url, std::forward<Args>(args)...);

        return convertRet(responseBody, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto patch(Fun convertRet, const std::string &url, Args &&...args) {
        sendRequest("PATCH", url, std::forward<Args>(args)...);

        return convertRet(responseBody, responseCode);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto delete_(Fun convertRet, const std::string &url, Args &&...args) {
        sendRequest("DELETE", url, std::forward<Args>(args)...);

        return convertRet(responseBody, responseCode);
    }

    // Helper Methods
    static size_t writeCallback(char *buffer, size_t size, size_t nmemb,
                                void *userdata);
    static size_t headerCallback(char *buffer, size_t size, size_t nmemb,
                                 void *userdata);
    std::string
    buildQueryString(const std::map<std::string, std::string> &params) const;

    // cURL Handle and Data
    CurlDetail::curlraii_t curl;
    std::string responseBody;
    std::map<std::string, std::string> responseHeaders;
    int responseCode{0};
    std::vector<std::pair<std::string, std::string>> defaultHeaders;
    CurlSlist *activeHeaders{nullptr};
    CurlDetail::curlmimeraii_t mime;
    std::string currentUrl;

    std::function<void(const std::string &)> logger;
    int maxRetries{0};
    long retryDelay{1000}; // Default 1 second
    bool followRedirects{true};
    long maxRedirects{5};
    bool verifySsl{true};
    std::optional<long> defaultTimeout;

  private:
    void applyTimeout(long timeout);
    void applyFollowRedirects(bool enable, long max);
    void applyVerifySsl(bool verify);
};

namespace CurlRequestArgs {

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

        CurlDetail::checkCurl(curl_easy_setopt(request.curl.get(),
                                               CURLOPT_POSTFIELDS,
                                               body.c_str()),
                              "CURLOPT_POSTFIELDS");
        CurlDetail::checkCurl(
            curl_easy_setopt(request.curl.get(), CURLOPT_POSTFIELDSIZE_LARGE,
                             static_cast<curl_off_t>(body.size())),
            "CURLOPT_POSTFIELDSIZE_LARGE");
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

    template <class T, std::size_t N>
        requires(!std::convertible_to<const T (&)[N], ContiguousContainer>)
    RawData(const T (&arr)[N], std::string contentType = "")
        // Exclude the trailing null terminator '\0' from C string literals so
        // it is not sent as part of the HTTP request body.
        : body(std::begin(arr),
               std::end(arr) - (std::is_same_v<std::remove_cv_t<T>, char> &&
                                        N > 0 && arr[N - 1] == '\0'
                                    ? 1
                                    : 0)),
          contentType(std::move(contentType)) {}

    template <class T, std::size_t Extent>
        requires(!std::convertible_to<std::span<T, Extent>,
                                      ContiguousContainer>)
    RawData(std::span<T, Extent> span, std::string contentType = "")
        : body(std::begin(span), std::end(span)),
          contentType(std::move(contentType)) {}

    template <class T, std::size_t N>
        requires(!std::convertible_to<const std::array<T, N> &,
                                      ContiguousContainer>)
    RawData(const std::array<T, N> &arr, std::string contentType = "")
        : body(std::begin(arr), std::end(arr)),
          contentType(std::move(contentType)) {}

    RawData(const RawData &) = default;
    RawData(RawData &&) = default;
    RawData &operator=(const RawData &) = default;
    RawData &operator=(RawData &&) = default;

    void operator()(CurlHttpRequest &request) const {
        const auto byteSize =
            body.size() * sizeof(typename ContiguousContainer::value_type);
        CurlDetail::checkCurl(curl_easy_setopt(request.curl.get(),
                                               CURLOPT_POSTFIELDS, body.data()),
                              "CURLOPT_POSTFIELDS");
        CurlDetail::checkCurl(
            curl_easy_setopt(request.curl.get(), CURLOPT_POSTFIELDSIZE_LARGE,
                             static_cast<curl_off_t>(byteSize)),
            "CURLOPT_POSTFIELDSIZE_LARGE");

        if (!contentType.empty()) {
            request.setHeader("Content-Type", contentType);
        }
    }

    ContiguousContainer body;
    std::string contentType;
};

template <std::size_t N>
RawData(const char (&)[N], std::string = "") -> RawData<std::string>;

template <class T, std::size_t N>
RawData(const T (&)[N], std::string = "") -> RawData<std::vector<T>>;

struct Form {
    void operator()(CurlHttpRequest &request) const {
        request.setHeader("Content-Type", "application/x-www-form-urlencoded");

        CurlDetail::checkCurl(curl_easy_setopt(request.curl.get(),
                                               CURLOPT_POSTFIELDS,
                                               body.c_str()),
                              "CURLOPT_POSTFIELDS");
        CurlDetail::checkCurl(
            curl_easy_setopt(request.curl.get(), CURLOPT_POSTFIELDSIZE_LARGE,
                             static_cast<curl_off_t>(body.size())),
            "CURLOPT_POSTFIELDSIZE_LARGE");
    }

    static Form fromFields(const std::map<std::string, std::string> &fields) {
        std::ostringstream oss;
        for (auto it = fields.begin(); it != fields.end(); ++it) {
            if (it != fields.begin()) {
                oss << '&';
            }
            oss << CurlDetail::urlEncode(it->first) << '='
                << CurlDetail::urlEncode(it->second);
        }
        return Form{oss.str()};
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
            request.mime =
                CurlDetail::curlmimeraii_t(curl_mime_init(request.curl.get()));
        }

        for (const auto &file : files) {
            curl_mimepart *part = curl_mime_addpart(request.mime.get());
            if (!part) {
                throw std::runtime_error("curl_mime_addpart failed");
            }
            CurlDetail::checkCurl(curl_mime_name(part, file.name.c_str()),
                                  "curl_mime_name");
            CurlDetail::checkCurl(
                curl_mime_filedata(part, file.filename.c_str()),
                "curl_mime_filedata");
        }

        CurlDetail::checkCurl(curl_easy_setopt(request.curl.get(),
                                               CURLOPT_MIMEPOST,
                                               request.mime.get()),
                              "CURLOPT_MIMEPOST");
    }

    struct File {
        std::string name;
        std::string filename;
    };

    std::vector<File> files;
};

struct Cert {
    Cert() = default;
    explicit Cert(std::string cert) : cert(std::move(cert)) {}
    Cert(const Cert &) = default;
    Cert(Cert &&) = default;
    Cert &operator=(const Cert &) = default;
    Cert &operator=(Cert &&) = default;
    void operator()(CurlHttpRequest &request) const {
        CurlDetail::checkCurl(
            curl_easy_setopt(request.curl.get(), CURLOPT_SSLCERT, cert.c_str()),
            "CURLOPT_SSLCERT");
    }

    std::string cert;
};

struct Params {
    void operator()(CurlHttpRequest &request) const {
        if (params.empty()) {
            return;
        }

        const std::string query = request.buildQueryString(params);
        const auto fragPos = request.currentUrl.find('#');
        const std::string base = request.currentUrl.substr(0, fragPos);
        const std::string frag = fragPos == std::string::npos
                                     ? std::string{}
                                     : request.currentUrl.substr(fragPos);

        const char sep = base.find('?') != std::string::npos ? '&' : '?';
        request.currentUrl = base + sep + query + frag;

        CurlDetail::checkCurl(curl_easy_setopt(request.curl.get(), CURLOPT_URL,
                                               request.currentUrl.c_str()),
                              "CURLOPT_URL");
    }

    std::map<std::string, std::string> params;
};

} // namespace CurlRequestArgs

#endif // CURLHTTPREQUEST_HPP
