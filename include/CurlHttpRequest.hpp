#pragma once
#ifndef CURLHTTPREQUEST_HPP
#define CURLHTTPREQUEST_HPP

#if __has_include("cpprequests_config.hpp")
#include "cpprequests_config.hpp"
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <concepts>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <stop_token>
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
#include "SseParser.hpp"
#include <curl/curl.h>

inline TransportErrorCategory classifyCurlCode(CURLcode code) noexcept {
    switch (code) {
    case CURLE_OK:
        return TransportErrorCategory::None;
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_RESOLVE_PROXY:
        return TransportErrorCategory::Dns;
    case CURLE_COULDNT_CONNECT:
    case CURLE_INTERFACE_FAILED:
        return TransportErrorCategory::Connection;
    case CURLE_OPERATION_TIMEDOUT:
        return TransportErrorCategory::Timeout;
    case CURLE_ABORTED_BY_CALLBACK:
        return TransportErrorCategory::Cancelled;
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_SSL_CERTPROBLEM:
    case CURLE_SSL_CIPHER:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_SSL_ISSUER_ERROR:
        return TransportErrorCategory::Tls;
    case CURLE_WRITE_ERROR:
    case CURLE_READ_ERROR:
    case CURLE_SEND_ERROR:
    case CURLE_RECV_ERROR:
    case CURLE_PARTIAL_FILE:
        return TransportErrorCategory::ReadWrite;
    case CURLE_TOO_MANY_REDIRECTS:
    case CURLE_UNSUPPORTED_PROTOCOL:
    case CURLE_URL_MALFORMAT:
    case CURLE_HTTP_RETURNED_ERROR:
        return TransportErrorCategory::Protocol;
    default:
        return TransportErrorCategory::Unknown;
    }
}

class CurlError : public std::runtime_error {
  public:
    CurlError(CURLcode code, const std::string &message, int httpStatus = 0,
              std::map<std::string, std::string> headers = {},
              std::string errorBody = {}, bool partialTransfer = false)
        : std::runtime_error(message), code_(code),
          category_(classifyCurlCode(code)), httpStatus_(httpStatus),
          headers_(std::move(headers)), errorBody_(std::move(errorBody)),
          partialTransfer_(partialTransfer) {}

    CURLcode code() const noexcept { return code_; }
    TransportErrorCategory category() const noexcept { return category_; }
    int httpStatus() const noexcept { return httpStatus_; }
    const std::map<std::string, std::string> &headers() const noexcept {
        return headers_;
    }
    const std::string &errorBody() const noexcept { return errorBody_; }
    bool partialTransfer() const noexcept { return partialTransfer_; }

  private:
    CURLcode code_;
    TransportErrorCategory category_;
    int httpStatus_{0};
    std::map<std::string, std::string> headers_;
    std::string errorBody_;
    bool partialTransfer_{false};
};

namespace CurlDetail {
/**
 * @brief RAII curl CURL* deallocator curl_easy_cleanup
 */
struct curlraii {
    void operator()(CURL *curl) const noexcept { curl_easy_cleanup(curl); }
};

/**
 * @brief RAII curl curl_slist deallocator curl_slist_free_all
 */
struct curlslitraii {
    void operator()(curl_slist *curl) const noexcept {
        curl_slist_free_all(curl);
    }
};

struct curlmimeraii {
    void operator()(curl_mime *mime) const noexcept { curl_mime_free(mime); }
};

/**
 * @brief RAII curl typedefs with unique_ptr
 */
typedef std::unique_ptr<CURL, curlraii> curlraii_t;
typedef std::unique_ptr<curl_slist, curlslitraii> curlslitraii_t;
typedef std::unique_ptr<curl_mime, curlmimeraii> curlmimeraii_t;

inline void checkCurl(CURLcode code, const char *op) {
    if (code != CURLE_OK) {
        throw CurlError(code,
                        std::string(op) + ": " + curl_easy_strerror(code));
    }
}

inline void validateHeaderPart(const std::string &value, const char *label) {
    if (value.find_first_of("\r\n\0", 0, 3) != std::string::npos) {
        throw std::invalid_argument(
            std::string("Invalid control character in ") + label);
    }
}

inline long toCurlMillis(std::chrono::milliseconds ms, const char *label) {
    if (ms.count() < 0) {
        throw std::invalid_argument(std::string(label) + " cannot be negative");
    }
    if (ms.count() > std::numeric_limits<long>::max()) {
        throw std::overflow_error(std::string(label) + " exceeds long range");
    }
    return static_cast<long>(ms.count());
}

inline long toCurlSeconds(std::chrono::seconds sec, const char *label) {
    if (sec.count() < 0) {
        throw std::invalid_argument(std::string(label) + " cannot be negative");
    }
    if (sec.count() > std::numeric_limits<long>::max()) {
        throw std::overflow_error(std::string(label) + " exceeds long range");
    }
    return static_cast<long>(sec.count());
}

struct ResolvedRedirect {
    std::string nextUrl;
    RequestDetail::ParsedOrigin fromOrigin;
    RequestDetail::ParsedOrigin toOrigin;
};

ResolvedRedirect resolveAndInspectRedirect(const std::string &baseUrl,
                                           const std::string &location);
} // namespace CurlDetail

// RAII wrapper for curl_slist
class CurlSlist {
  public:
    curl_slist *get() const noexcept { return list.get(); }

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
            this->timeout = std::chrono::seconds(timeout);
            return *this;
        }

        Builder &withTimeout(std::chrono::milliseconds timeout) {
            this->timeout = timeout;
            return *this;
        }

        Builder &withVerifySsl(bool verify) {
            this->verifySsl = verify;
            return *this;
        }

        Builder &withLogging(std::function<void(const std::string &)> logger) {
            this->logger = std::move(logger);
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
            return request;
        }

      private:
        std::map<std::string, std::string> headers;
        std::optional<std::chrono::milliseconds> timeout;
        bool verifySsl = true;
        std::function<void(const std::string &)> logger;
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
    std::optional<std::string> getResponseHeader(std::string_view key) const {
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
        resp.rawHeaders = rawResponseHeaders;
        resp.stoppedByCallback = stoppedByCallback;
        resp.partial = stoppedByCallback;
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
    CurlHttpRequest &setBodyHeader(const std::string &key,
                                   const std::string &value);
    CurlHttpRequest &setTimeout(long timeout); // Timeout in seconds
    CurlHttpRequest &setTimeout(std::chrono::milliseconds timeout);
    CurlHttpRequest &setFollowRedirects(bool enable, long max = 5);

    template <class T> void setCurlOption(CURLoption option, T value) {
        CurlDetail::checkCurl(curl_easy_setopt(curl.get(), option, value),
                              "curl_easy_setopt");
    }

    CurlHttpRequest &setVerifySsl(bool verify);
    CurlHttpRequest &setProxy(std::optional<std::string> proxyUrl);
    CurlHttpRequest &setCaInfo(std::optional<std::filesystem::path> caPath);

    // New methods for logging
    void setLogger(std::function<void(const std::string &)> newLogger) {
        logger = std::move(newLogger);
    }

    // Modified sendRequest to include redirect security and streaming
    template <typename... Args>
    HttpResponse sendRequest(std::string_view method, const std::string &url,
                             Args &&...args) {
        responseBody.clear();
        responseHeaders.clear();
        rawResponseHeaders.clear();
        responseCode = 0;
        stoppedByCallback = false;

        std::string hopMethod(method);
        std::string hopUrl = url;
        bool redirectSuppressBody = false;
        bool redirectStripSensitive = false;
        bool hopIsRedirect = false;
        long redirectsRemaining = maxRedirects;
        bool effectiveFollowRedirects = followRedirects;
        bool allowCrossOriginRedirect = false;
        bool allowRedirectDowngrade = false;
        bool firstHop = true;
        CURLcode res = CURLE_OK;

        while (true) {
            curl_easy_reset(curl.get());

            std::vector<std::pair<std::string, std::string>> headerPairs;
            userFramingHeaders.clear();
            for (const auto &kv : defaultHeaders) {
                if (redirectStripSensitive &&
                    RequestDetail::isSensitiveHeader(kv.first)) {
                    continue;
                }
                if (redirectSuppressBody &&
                    RequestDetail::isFramingHeader(kv.first)) {
                    continue;
                }
                RequestDetail::setHeaderInList(headerPairs, kv.first,
                                               kv.second);
                if (RequestDetail::isFramingHeader(kv.first)) {
                    userFramingHeaders.push_back(kv.first);
                }
            }

            struct ScopeGuard {
                CurlHttpRequest &self;
                ~ScopeGuard() noexcept {
                    if (self.curl) {
                        curl_easy_reset(self.curl.get());
                    }
                    self.activeHeaderPairs = nullptr;
                    self.activeTransfer = nullptr;
                    self.bodyKind = RequestBody::BodyKind::None;
                    self.userFramingHeaders.clear();
                    self.rawDataHasContentType = false;
                    self.suppressBody = false;
                    self.stripSensitiveHeaders = false;
                    self.isRedirectHop = false;
                    self.mime.reset();
                    self.currentUrl.clear();
                    self.currentMethod.clear();
                }
            } guard{*this};

            TransferContext transfer{responseBody,
                                     responseHeaders,
                                     rawResponseHeaders,
                                     {},
                                     {},
                                     {},
                                     false,
                                     false,
                                     false,
                                     false,
                                     {},
                                     std::nullopt,
                                     std::chrono::steady_clock::now(),
                                     false,
                                     0,
                                     0,
                                     0,
                                     curl.get(),
                                     &responseCode,
                                     followRedirects,
                                     maxRedirects,
                                     false,
                                     false};
            activeHeaderPairs = &headerPairs;
            activeTransfer = &transfer;
            currentUrl = hopUrl;
            currentMethod = hopMethod;
            suppressBody = redirectSuppressBody;
            stripSensitiveHeaders = redirectStripSensitive;
            isRedirectHop = hopIsRedirect;

            applyVerifySsl(verifySsl);
            applyFollowRedirects(followRedirects, maxRedirects);
            CurlDetail::checkCurl(
                curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L),
                "CURLOPT_NOSIGNAL");
            if (defaultProxy.has_value()) {
                applyProxy(*defaultProxy);
            }
            if (defaultCaInfo.has_value()) {
                applyCaInfo(*defaultCaInfo);
            }
            if (defaultTimeout.has_value()) {
                applyTimeout(*defaultTimeout);
            }

            CurlDetail::checkCurl(
                curl_easy_setopt(curl.get(), CURLOPT_URL, currentUrl.c_str()),
                "CURLOPT_URL");
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_CUSTOMREQUEST,
                                                   hopMethod.c_str()),
                                  "CURLOPT_CUSTOMREQUEST");
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_WRITEFUNCTION,
                                                   writeCallback),
                                  "CURLOPT_WRITEFUNCTION");
            CurlDetail::checkCurl(
                curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &transfer),
                "CURLOPT_WRITEDATA");
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_HEADERFUNCTION,
                                                   headerCallback),
                                  "CURLOPT_HEADERFUNCTION");
            CurlDetail::checkCurl(
                curl_easy_setopt(curl.get(), CURLOPT_HEADERDATA, &transfer),
                "CURLOPT_HEADERDATA");

            (args(*this), ...);

            RequestDetail::validateFramingHeaders(bodyKind, userFramingHeaders,
                                                  rawDataHasContentType);
            effectiveFollowRedirects = transfer.followRedirects;
            allowCrossOriginRedirect = transfer.allowCrossOriginRedirect;
            allowRedirectDowngrade = transfer.allowRedirectDowngrade;
            if (firstHop) {
                redirectsRemaining = transfer.maxRedirects;
                firstHop = false;
            }

            if (transfer.stopToken.stop_requested()) {
                throw CurlError(CURLE_ABORTED_BY_CALLBACK,
                                "cURL error: Operation aborted by stop_token");
            }

            if (transfer.stopToken.stop_possible() ||
                transfer.idleTimeout.has_value()) {
                CurlDetail::checkCurl(
                    curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L),
                    "CURLOPT_NOPROGRESS");
                CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                       CURLOPT_XFERINFOFUNCTION,
                                                       xferInfoCallback),
                                      "CURLOPT_XFERINFOFUNCTION");
                CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                       CURLOPT_XFERINFODATA,
                                                       &transfer),
                                      "CURLOPT_XFERINFODATA");
            }

            CurlSlist reqHeaders;
            for (const auto &kv : headerPairs) {
                reqHeaders.setHeader(kv.first, kv.second);
            }
            CurlDetail::checkCurl(curl_easy_setopt(curl.get(),
                                                   CURLOPT_HTTPHEADER,
                                                   reqHeaders.get()),
                                  "CURLOPT_HTTPHEADER");

            transfer.lastProgressAt = std::chrono::steady_clock::now();
            res = curl_easy_perform(curl.get());

            if (transfer.callbackException) {
                std::rethrow_exception(transfer.callbackException);
            }

            if (transfer.idleTimedOut) {
                res = CURLE_OPERATION_TIMEDOUT;
            }

            {
                long status = 0;
                if (curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE,
                                      &status) == CURLE_OK &&
                    status > 0) {
                    responseCode = static_cast<int>(status);
                }
            }

            if (logger) {
                std::stringstream ss;
                ss << hopMethod << " " << hopUrl
                   << " - Response Code: " << responseCode;
                if (res != CURLE_OK && !transfer.stoppedByCallback) {
                    ss << " - Error: " << curl_easy_strerror(res);
                }
                logger(ss.str());
            }

            if ((res == CURLE_OK) && effectiveFollowRedirects &&
                RequestDetail::isRedirectStatus(responseCode)) {
                auto locOpt = getResponseHeader("Location");
                if (locOpt.has_value() && !locOpt->empty()) {
                    if (redirectsRemaining-- <= 0) {
                        throw CurlError(
                            CURLE_TOO_MANY_REDIRECTS,
                            "cURL error: Maximum redirect limit exceeded");
                    }
                    const auto redir = CurlDetail::resolveAndInspectRedirect(
                        currentUrl, *locOpt);
                    const bool hadBody =
                        (bodyKind != RequestBody::BodyKind::None);
                    const auto decision = RequestDetail::evaluateRedirectPolicy(
                        responseCode, hopMethod, hadBody, redir.fromOrigin,
                        redir.toOrigin, allowCrossOriginRedirect,
                        allowRedirectDowngrade);
                    hopMethod = decision.nextMethod;
                    redirectSuppressBody =
                        redirectSuppressBody || decision.suppressBody;
                    redirectStripSensitive = redirectStripSensitive ||
                                             decision.stripSensitiveHeaders;
                    hopIsRedirect = true;
                    hopUrl = redir.nextUrl;
                    responseBody.clear();
                    responseHeaders.clear();
                    rawResponseHeaders.clear();
                    responseCode = 0;
                    continue;
                }
            }

            if (res == CURLE_OK || transfer.stoppedByCallback) {
                if (transfer.onHeaders && !transfer.onHeadersFired) {
                    transfer.onHeadersFired = true;
                    transfer.onHeaders(responseCode, responseHeaders);
                }
                if (res == CURLE_OK && !transfer.stoppedByCallback &&
                    transfer.responseSink && !transfer.receivedAnyBytes) {
                    if (transfer.responseSink.onData(std::string_view{}) ==
                        StreamControl::Stop) {
                        transfer.stoppedByCallback = true;
                    }
                }
                if (res == CURLE_OK && !transfer.stoppedByCallback &&
                    transfer.responseSink.onComplete) {
                    transfer.responseSink.onComplete();
                }
                stoppedByCallback = transfer.stoppedByCallback;
                res = CURLE_OK;
                break;
            }

            constexpr std::size_t kMaxErrorBody = 65536;
            std::string boundedErrBody =
                responseBody.size() > kMaxErrorBody
                    ? responseBody.substr(0, kMaxErrorBody)
                    : responseBody;
            curl_off_t ulBytes = 0;
            (void)curl_easy_getinfo(curl.get(), CURLINFO_SIZE_UPLOAD_T,
                                    &ulBytes);
            const bool partial = transfer.receivedAnyBytes ||
                                 transfer.lastUlNow > 0 || ulBytes > 0;
            throw CurlError(
                res, "cURL error: " + std::string(curl_easy_strerror(res)),
                responseCode, responseHeaders, std::move(boundedErrBody),
                partial);
        }

        HttpResponse httpResponse;
        httpResponse.status = responseCode;
        httpResponse.text = responseBody;
        httpResponse.headers = responseHeaders;
        httpResponse.rawHeaders = rawResponseHeaders;
        httpResponse.stoppedByCallback = stoppedByCallback;
        httpResponse.partial = stoppedByCallback;
        return httpResponse;
    }

    template <typename... Args>
    HttpResponse request(std::string_view method, const std::string &url,
                         Args &&...args) {
        return sendRequest(method, url, std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &get(const std::string &url, Args &&...args) {
        sendRequest(HttpMethod::GET, url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &post(const std::string &url, Args &&...args) {
        sendRequest(HttpMethod::POST, url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &put(const std::string &url, Args &&...args) {
        sendRequest(HttpMethod::PUT, url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &patch(const std::string &url, Args &&...args) {
        sendRequest(HttpMethod::PATCH, url, std::forward<Args>(args)...);
        return responseBody;
    }

    template <typename... Args>
    const std::string &delete_(const std::string &url, Args &&...args) {
        sendRequest(HttpMethod::DELETE_, url, std::forward<Args>(args)...);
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
    static int xferInfoCallback(void *clientp, curl_off_t dltotal,
                                curl_off_t dlnow, curl_off_t ultotal,
                                curl_off_t ulnow);
    std::string
    buildQueryString(const std::map<std::string, std::string> &params) const;

    struct TransferContext {
        std::string &responseBody;
        std::map<std::string, std::string> &responseHeaders;
        std::vector<std::pair<std::string, std::string>> &rawResponseHeaders;
        RequestDetail::ResponseSink responseSink;
        std::function<void(int, const std::map<std::string, std::string> &)>
            onHeaders;
        std::exception_ptr callbackException;
        bool onHeadersFired{false};
        bool stoppedByCallback{false};
        bool receivedAnyBytes{false};
        bool hasLocationHeader{false};
        std::stop_token stopToken;
        std::optional<std::chrono::milliseconds> idleTimeout;
        std::chrono::steady_clock::time_point lastProgressAt{
            std::chrono::steady_clock::now()};
        bool idleTimedOut{false};
        curl_off_t lastDlNow{0};
        curl_off_t lastUlNow{0};
        std::size_t maxResponseSize{0};
        CURL *curl{nullptr};
        int *responseCode{nullptr};
        bool followRedirects{false};
        long maxRedirects{5};
        bool allowCrossOriginRedirect{false};
        bool allowRedirectDowngrade{false};
    };

    // cURL Handle and Data
    CurlDetail::curlraii_t curl;
    std::string responseBody;
    std::map<std::string, std::string> responseHeaders;
    std::vector<std::pair<std::string, std::string>> rawResponseHeaders;
    void claimBody(RequestBody::BodyKind kind) {
        if (bodyKind != RequestBody::BodyKind::None) {
            throw std::logic_error("Multiple HTTP body modifiers");
        }
        bodyKind = kind;
    }

    void claimResponseSink(RequestDetail::ResponseSink sink) {
        if (!activeTransfer) {
            return;
        }
        if (activeTransfer->responseSink) {
            throw std::logic_error("Multiple HTTP response sink modifiers");
        }
        activeTransfer->responseSink = std::move(sink);
    }

    int responseCode{0};
    bool stoppedByCallback{false};
    bool suppressBody{false};
    bool stripSensitiveHeaders{false};
    bool isRedirectHop{false};
    bool rawDataHasContentType{false};
    RequestBody::BodyKind bodyKind{RequestBody::BodyKind::None};
    std::vector<std::string> userFramingHeaders;
    std::vector<std::pair<std::string, std::string>> defaultHeaders;
    std::vector<std::pair<std::string, std::string>> *activeHeaderPairs{
        nullptr};
    TransferContext *activeTransfer{nullptr};
    CurlDetail::curlmimeraii_t mime;
    std::string currentUrl;
    std::string currentMethod;

    std::function<void(const std::string &)> logger;
    bool followRedirects{false};
    long maxRedirects{5};
    bool verifySsl{true};
    std::optional<std::chrono::milliseconds> defaultTimeout;
    std::optional<std::string> defaultProxy;
    std::optional<std::filesystem::path> defaultCaInfo;

  private:
    void applyTimeout(std::chrono::milliseconds timeout);
    void applyFollowRedirects(bool enable, long max);
    void applyVerifySsl(bool verify);
    void applyProxy(const std::string &proxyUrl);
    void applyCaInfo(const std::filesystem::path &caPath);
};

namespace CurlRequestArgs {

using RequestBody::Field;
using RequestBody::Fields;
using RequestBody::File;
using RequestBody::Files;
using RequestBody::Memory;
using RequestModifiers::Accept;
using RequestModifiers::BasicAuth;
using RequestModifiers::BearerAuth;
using RequestModifiers::UserAgent;

struct ResponseJson {
#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    auto operator()(const std::string &json, int /*ununse*/) const {
        return nlohmann::json::parse(json);
    }
#endif
};

struct Json {
    void operator()(CurlHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        request.claimBody(RequestBody::BodyKind::Json);
        request.setBodyHeader("Content-Type", "application/json");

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

template <class ContiguousContainer = std::vector<uint8_t>>
    requires std::ranges::contiguous_range<ContiguousContainer> &&
             RequestBody::ByteLike<
                 std::ranges::range_value_t<ContiguousContainer>>
struct RawData : RequestDetail::RawDataBase<ContiguousContainer> {
    using Base = RequestDetail::RawDataBase<ContiguousContainer>;
    using Base::Base;

    void operator()(CurlHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        request.claimBody(RequestBody::BodyKind::RawData);
        const auto byteSize = this->template checkedByteSize<curl_off_t>();
        CurlDetail::checkCurl(
            curl_easy_setopt(request.curl.get(), CURLOPT_POSTFIELDS,
                             this->body.empty() ? static_cast<const void *>("")
                                                : static_cast<const void *>(
                                                      this->body.data())),
            "CURLOPT_POSTFIELDS");
        CurlDetail::checkCurl(curl_easy_setopt(request.curl.get(),
                                               CURLOPT_POSTFIELDSIZE_LARGE,
                                               byteSize),
                              "CURLOPT_POSTFIELDSIZE_LARGE");

        if (!this->contentType.empty()) {
            request.rawDataHasContentType = true;
            request.setBodyHeader("Content-Type", this->contentType);
        }
    }
};

template <class ContiguousContainer>
    requires std::ranges::contiguous_range<ContiguousContainer> &&
             RequestBody::ByteLike<
                 std::ranges::range_value_t<ContiguousContainer>>
RawData(ContiguousContainer, std::string_view = "")
    -> RawData<ContiguousContainer>;

template <std::size_t N>
RawData(const char (&)[N], std::string_view = "") -> RawData<std::string>;

template <RequestBody::ByteLike T, std::size_t N>
RawData(const T (&)[N], std::string_view = "") -> RawData<std::vector<T>>;

template <RequestBody::ByteLike T, std::size_t Extent>
RawData(std::span<T, Extent>, std::string_view = "")
    -> RawData<std::vector<std::remove_cv_t<T>>>;

template <RequestBody::ByteLike T, std::size_t N>
RawData(const std::array<T, N> &, std::string_view = "")
    -> RawData<std::array<T, N>>;

struct Form {
    Form() = default;
    explicit Form(std::string encodedBody) : body(std::move(encodedBody)) {}

    template <class... Parts>
        requires(sizeof...(Parts) > 0 &&
                 (std::invocable<const Parts &,
                                 RequestDetail::UrlEncodedFormSink &> &&
                  ...))
    explicit Form(Parts... parts) {
        RequestDetail::UrlEncodedFormSink sink;
        (parts(sink), ...);
        body = sink.str();
    }

    void operator()(CurlHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        request.claimBody(RequestBody::BodyKind::Form);
        request.setBodyHeader("Content-Type",
                              "application/x-www-form-urlencoded");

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
        std::vector<Field> list;
        list.reserve(fields.size());
        for (const auto &[k, v] : fields) {
            list.push_back(Field{k, v});
        }
        return Form{Fields{std::move(list)}};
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

struct FollowRedirects {
    void operator()(CurlHttpRequest &request) const {
        if (request.activeTransfer) {
            request.activeTransfer->followRedirects = enable;
            request.activeTransfer->maxRedirects = max;
            request.activeTransfer->allowCrossOriginRedirect = allowCrossOrigin;
            request.activeTransfer->allowRedirectDowngrade = allowDowngrade;
        }
    }

    bool enable{true};
    long max{5};
    bool allowCrossOrigin{false};
    bool allowDowngrade{false};
};

struct Timeout {
    void operator()(CurlHttpRequest &request) const {
        request.setTimeout(timeout);
    }

    std::chrono::milliseconds timeout;

    Timeout(std::chrono::milliseconds timeout) : timeout(timeout) {}
    Timeout(long seconds) : timeout(std::chrono::seconds(seconds)) {}
};

struct ConnectTimeout {
    void operator()(CurlHttpRequest &request) const {
        request.setCurlOption(
            CURLOPT_CONNECTTIMEOUT_MS,
            CurlDetail::toCurlMillis(timeout, "ConnectTimeout"));
    }

    std::chrono::milliseconds timeout;
};

struct LowSpeedTimeout {
    void operator()(CurlHttpRequest &request) const {
        if (bytesPerSecond < 0) {
            throw std::invalid_argument(
                "LowSpeedTimeout bytesPerSecond cannot be negative");
        }
        request.setCurlOption(CURLOPT_LOW_SPEED_LIMIT, bytesPerSecond);
        request.setCurlOption(
            CURLOPT_LOW_SPEED_TIME,
            CurlDetail::toCurlSeconds(duration, "LowSpeedTimeout duration"));
    }

    long bytesPerSecond;
    std::chrono::seconds duration;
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

struct CurlMimeSink {
    curl_mime *mime;

    void addField(const std::string &name, const std::string &value) {
        RequestDetail::validateMultipartMetadata(name, "multipart field name");
        curl_mimepart *part = curl_mime_addpart(mime);
        if (!part) {
            throw std::runtime_error("curl_mime_addpart failed");
        }
        CurlDetail::checkCurl(curl_mime_name(part, name.c_str()),
                              "curl_mime_name");
        CurlDetail::checkCurl(curl_mime_data(part, value.data(), value.size()),
                              "curl_mime_data");
    }

    void addFile(const File &file) {
        RequestDetail::validateMultipartMetadata(file.name,
                                                 "multipart field name");
        RequestDetail::validateMultipartMetadata(file.filename,
                                                 "multipart filename", true);
        RequestDetail::validateMultipartMetadata(
            file.contentType, "multipart content type", true);
        const std::string effectiveFilename =
            file.filename.empty() ? file.path.filename().string()
                                  : file.filename;
        RequestDetail::validateMultipartMetadata(effectiveFilename,
                                                 "multipart filename");

        curl_mimepart *part = curl_mime_addpart(mime);
        if (!part) {
            throw std::runtime_error("curl_mime_addpart failed");
        }
        CurlDetail::checkCurl(curl_mime_name(part, file.name.c_str()),
                              "curl_mime_name");
        const std::string pathStr = file.path.string();
        CurlDetail::checkCurl(curl_mime_filedata(part, pathStr.c_str()),
                              "curl_mime_filedata");
        if (!file.filename.empty()) {
            CurlDetail::checkCurl(
                curl_mime_filename(part, file.filename.c_str()),
                "curl_mime_filename");
        }
        if (!file.contentType.empty()) {
            CurlDetail::checkCurl(
                curl_mime_type(part, file.contentType.c_str()),
                "curl_mime_type");
        }
    }

    void addMemory(const Memory &mem) {
        RequestDetail::validateMultipartMetadata(mem.name,
                                                 "multipart field name");
        RequestDetail::validateMultipartMetadata(mem.filename,
                                                 "multipart filename", true);
        RequestDetail::validateMultipartMetadata(
            mem.contentType, "multipart content type", true);

        curl_mimepart *part = curl_mime_addpart(mime);
        if (!part) {
            throw std::runtime_error("curl_mime_addpart failed");
        }
        CurlDetail::checkCurl(curl_mime_name(part, mem.name.c_str()),
                              "curl_mime_name");
        const char *ptr = mem.data.empty()
                              ? ""
                              : reinterpret_cast<const char *>(mem.data.data());
        CurlDetail::checkCurl(curl_mime_data(part, ptr, mem.data.size()),
                              "curl_mime_data");
        if (!mem.filename.empty()) {
            CurlDetail::checkCurl(
                curl_mime_filename(part, mem.filename.c_str()),
                "curl_mime_filename");
        }
        if (!mem.contentType.empty()) {
            CurlDetail::checkCurl(curl_mime_type(part, mem.contentType.c_str()),
                                  "curl_mime_type");
        }
    }
};

template <class... Parts>
struct Multipart : RequestDetail::MultipartBase<Parts...> {
    // Same signature as the base constructor. Declaring it here (instead of
    // inheriting it) also yields an implicit deduction guide, which compilers
    // that cannot see the explicit guide through a module import (GCC 14)
    // still use for `Multipart{Field{...}, ...}`.
    explicit Multipart(Parts... parts)
        : RequestDetail::MultipartBase<Parts...>(std::move(parts)...) {}

    void operator()(CurlHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        RequestDetail::validateMultipartMethod(request.currentMethod);
        request.claimBody(RequestBody::BodyKind::Multipart);

        request.mime.reset(curl_mime_init(request.curl.get()));
        if (!request.mime) {
            throw std::bad_alloc{};
        }

        CurlMimeSink sink{request.mime.get()};
        this->applyToSink(sink);

        CurlDetail::checkCurl(curl_easy_setopt(request.curl.get(),
                                               CURLOPT_MIMEPOST,
                                               request.mime.get()),
                              "CURLOPT_MIMEPOST");
    }
};

template <class... Parts>
Multipart(Parts...) -> Multipart<std::decay_t<Parts>...>;

struct OnData {
    template <class Fn>
        requires std::invocable<Fn &, std::string_view>
    explicit OnData(Fn fn)
        : callback(RequestDetail::makeDataCallback(std::move(fn))) {}

    void operator()(CurlHttpRequest &request) const {
        request.claimResponseSink(RequestDetail::ResponseSink{callback, {}});
    }

    std::function<StreamControl(std::string_view)> callback;
};

struct StopToken {
    void operator()(CurlHttpRequest &request) const {
        if (request.activeTransfer) {
            request.activeTransfer->stopToken = token;
        }
    }

    std::stop_token token;
};

struct IdleTimeout {
    void operator()(CurlHttpRequest &request) const {
        if (timeout.count() < 0) {
            throw std::invalid_argument("IdleTimeout cannot be negative");
        }
        if (request.activeTransfer) {
            request.activeTransfer->idleTimeout = timeout;
        }
    }

    std::chrono::milliseconds timeout;
};

struct OnSse {
    template <class Fn>
        requires std::invocable<Fn &, const SseEvent &>
    explicit OnSse(
        Fn fn, std::size_t maxBufferBytes = SseParser::defaultMaxBufferBytes)
        : maxBytes(maxBufferBytes) {
        using Ret = std::invoke_result_t<Fn &, const SseEvent &>;
        if constexpr (std::is_same_v<Ret, StreamControl>) {
            callback = std::move(fn);
        } else {
            static_assert(std::is_void_v<Ret>,
                          "OnSse callback must return void or StreamControl");
            callback = [f = std::move(fn)](const SseEvent &ev) mutable {
                f(ev);
                return StreamControl::Continue;
            };
        }
    }

    void operator()(CurlHttpRequest &request) const {
        auto p = std::make_shared<SseParser>(callback, maxBytes);
        auto *req = &request;
        request.claimResponseSink(RequestDetail::ResponseSink{
            [p, req](std::string_view chunk) -> StreamControl {
                const int status = req->getResponseCode();
                const auto contentType = req->getResponseHeader("Content-Type");
                const bool isSse =
                    HttpStatus::SUCCESS_RANGE.contains(status) &&
                    (!contentType.has_value() ||
                     RequestDetail::isEventStreamContentType(*contentType));
                if (!isSse) {
                    const std::size_t maxResp =
                        req->activeTransfer
                            ? req->activeTransfer->maxResponseSize
                            : 0;
                    RequestDetail::appendResponseChunk(req->responseBody, chunk,
                                                       maxResp);
                    return StreamControl::Continue;
                }
                return p->feed(chunk);
            },
            {}});
    }

    SseParser::EventCallback callback;
    std::size_t maxBytes;
};

struct SaveToStream {
    explicit SaveToStream(std::ostream &out) : stream(&out) {}

    void operator()(CurlHttpRequest &request) const {
        request.claimResponseSink(RequestDetail::ResponseSink{
            RequestDetail::makeStreamWriter(*stream), {}});
    }

    std::ostream *stream;
};

struct SaveToFile {
    explicit SaveToFile(std::filesystem::path filePath)
        : path(std::move(filePath)) {}

    void operator()(CurlHttpRequest &request) const {
        request.claimResponseSink(RequestDetail::makeFileWriter(path));
    }

    std::filesystem::path path;
};

struct Cert {
    Cert() = default;
    explicit Cert(std::filesystem::path cert) : cert(std::move(cert)) {}
    Cert(const Cert &) = default;
    Cert(Cert &&) = default;
    Cert &operator=(const Cert &) = default;
    Cert &operator=(Cert &&) = default;
    void operator()(CurlHttpRequest &request) const {
        if (request.stripSensitiveHeaders) {
            return;
        }
        if (cert.empty()) {
            throw std::invalid_argument("Cert path cannot be empty");
        }
        const std::string s = cert.string();
        CurlDetail::checkCurl(
            curl_easy_setopt(request.curl.get(), CURLOPT_SSLCERT, s.c_str()),
            "CURLOPT_SSLCERT");
    }

    std::filesystem::path cert;
};

struct Key {
    Key() = default;
    explicit Key(std::filesystem::path key) : key(std::move(key)) {}
    void operator()(CurlHttpRequest &request) const {
        if (request.stripSensitiveHeaders) {
            return;
        }
        if (key.empty()) {
            throw std::invalid_argument("Key path cannot be empty");
        }
        const std::string s = key.string();
        CurlDetail::checkCurl(
            curl_easy_setopt(request.curl.get(), CURLOPT_SSLKEY, s.c_str()),
            "CURLOPT_SSLKEY");
    }

    std::filesystem::path key;
};

struct CaInfo {
    CaInfo() = default;
    explicit CaInfo(std::filesystem::path path) : path(std::move(path)) {}
    void operator()(CurlHttpRequest &request) const { request.setCaInfo(path); }

    std::filesystem::path path;
};

struct Proxy {
    Proxy() = default;
    explicit Proxy(std::string url) : url(std::move(url)) {}
    void operator()(CurlHttpRequest &request) const { request.setProxy(url); }

    std::string url;
};

template <class Fn>
    requires std::invocable<Fn &, CURL *>
struct WithCurl {
    explicit WithCurl(Fn fn) : callback(std::move(fn)) {}
    void operator()(CurlHttpRequest &request) const {
        callback(request.curl.get());
    }

    Fn callback;
};

template <class Fn> WithCurl(Fn) -> WithCurl<std::decay_t<Fn>>;

struct MaxResponseSize {
    explicit MaxResponseSize(std::size_t bytes) : maxBytes(bytes) {}
    void operator()(CurlHttpRequest &request) const {
        if (request.activeTransfer) {
            request.activeTransfer->maxResponseSize = maxBytes;
        }
    }

    std::size_t maxBytes{0};
};

struct OnHeaders {
    template <class Fn>
        requires std::invocable<Fn &, int,
                                const std::map<std::string, std::string> &>
    explicit OnHeaders(Fn fn) : callback(std::move(fn)) {}
    void operator()(CurlHttpRequest &request) const {
        if (request.activeTransfer) {
            request.activeTransfer->onHeaders = callback;
        }
    }

    std::function<void(int, const std::map<std::string, std::string> &)>
        callback;
};

struct Params {
    void operator()(CurlHttpRequest &request) const {
        if (request.isRedirectHop || params.empty()) {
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
