#include "CurlHttpRequest.hpp"
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace {
void ensureCurlGlobalInit() {
    static std::once_flag flag;
    static CURLcode initCode = CURLE_OK;
    std::call_once(flag,
                   []() { initCode = curl_global_init(CURL_GLOBAL_DEFAULT); });
    if (initCode != CURLE_OK) {
        throw std::runtime_error("Failed to initialize libcurl globally");
    }
}
} // namespace

CurlHttpRequest::CurlHttpRequest() {
    ensureCurlGlobalInit();
    curl = CurlDetail::curlraii_t{curl_easy_init()};
    if (!curl) {
        throw std::runtime_error("Failed to initialize cURL");
    }
    setVerifySsl(true); // Enable SSL verification by default
    setFollowRedirects(true);
}

CurlHttpRequest::~CurlHttpRequest() = default;

CurlHttpRequest::CurlHttpRequest(CurlHttpRequest &&other) noexcept
    : curl(std::move(other.curl)), responseBody(std::move(other.responseBody)),
      responseHeaders(std::move(other.responseHeaders)),
      responseCode(other.responseCode),
      stoppedByCallback(other.stoppedByCallback),
      defaultHeaders(std::move(other.defaultHeaders)), activeHeaders(nullptr),
      activeTransfer(nullptr), mime(std::move(other.mime)),
      currentUrl(std::move(other.currentUrl)), logger(std::move(other.logger)),
      maxRetries(other.maxRetries), retryDelay(other.retryDelay),
      followRedirects(other.followRedirects), maxRedirects(other.maxRedirects),
      verifySsl(other.verifySsl), defaultTimeout(other.defaultTimeout) {
    other.responseCode = 0;
    other.stoppedByCallback = false;
}

CurlHttpRequest &CurlHttpRequest::operator=(CurlHttpRequest &&other) noexcept {
    if (this != &other) {
        curl = std::move(other.curl);
        responseBody = std::move(other.responseBody);
        responseHeaders = std::move(other.responseHeaders);
        responseCode = other.responseCode;
        stoppedByCallback = other.stoppedByCallback;
        defaultHeaders = std::move(other.defaultHeaders);
        activeHeaders = nullptr;
        activeTransfer = nullptr;
        mime = std::move(other.mime);
        currentUrl = std::move(other.currentUrl);
        logger = std::move(other.logger);
        maxRetries = other.maxRetries;
        retryDelay = other.retryDelay;
        followRedirects = other.followRedirects;
        maxRedirects = other.maxRedirects;
        verifySsl = other.verifySsl;
        defaultTimeout = other.defaultTimeout;

        other.responseCode = 0;
        other.stoppedByCallback = false;
    }
    return *this;
}

std::map<std::string, std::string> CurlHttpRequest::getResponseHeaders() const {
    return responseHeaders;
}

CurlHttpRequest &CurlHttpRequest::setHeader(const std::string &key,
                                            const std::string &value) {
    CurlDetail::validateHeaderPart(key, "header name");
    CurlDetail::validateHeaderPart(value, "header value");
    if (activeHeaders) {
        activeHeaders->setHeader(key, value);
    } else {
        defaultHeaders.emplace_back(key, value);
    }
    return *this;
}

void CurlHttpRequest::applyTimeout(std::chrono::milliseconds timeout) {
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT_MS,
                         CurlDetail::toCurlMillis(timeout, "Timeout")),
        "CURLOPT_TIMEOUT_MS");
}

CurlHttpRequest &CurlHttpRequest::setTimeout(long timeout) {
    return setTimeout(std::chrono::seconds(timeout));
}

CurlHttpRequest &
CurlHttpRequest::setTimeout(std::chrono::milliseconds timeout) {
    (void)CurlDetail::toCurlMillis(timeout, "Timeout");
    if (!activeHeaders) {
        defaultTimeout = timeout;
    }
    applyTimeout(timeout);
    return *this;
}

void CurlHttpRequest::applyFollowRedirects(bool enable, long max) {
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, enable ? 1L : 0L),
        "CURLOPT_FOLLOWLOCATION");
    CurlDetail::checkCurl(curl_easy_setopt(curl.get(), CURLOPT_MAXREDIRS, max),
                          "CURLOPT_MAXREDIRS");
}

CurlHttpRequest &CurlHttpRequest::setFollowRedirects(bool enable, long max) {
    if (!activeHeaders) {
        followRedirects = enable;
        maxRedirects = max;
    }
    applyFollowRedirects(enable, max);
    return *this;
}

void CurlHttpRequest::applyVerifySsl(bool verify) {
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYPEER, verify ? 1L : 0L),
        "CURLOPT_SSL_VERIFYPEER");
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYHOST, verify ? 2L : 0L),
        "CURLOPT_SSL_VERIFYHOST");
}

CurlHttpRequest &CurlHttpRequest::setVerifySsl(bool verify) {
    if (!activeHeaders) {
        verifySsl = verify;
    }
    applyVerifySsl(verify);
    return *this;
}

size_t CurlHttpRequest::writeCallback(char *buffer, size_t size, size_t nmemb,
                                      void *userdata) {
    auto *ctx = static_cast<CurlHttpRequest::TransferContext *>(userdata);
    const size_t total = size * nmemb;
    if (total == 0) {
        return 0;
    }
    try {
        if (!ctx->receivedAnyBytes && ctx->curl && ctx->responseCode &&
            *ctx->responseCode == 0) {
            long status = 0;
            if (curl_easy_getinfo(ctx->curl, CURLINFO_RESPONSE_CODE, &status) ==
                CURLE_OK) {
                *ctx->responseCode = static_cast<int>(status);
            }
        }
        ctx->receivedAnyBytes = true;
        ctx->lastProgressAt = std::chrono::steady_clock::now();
        if (ctx->onData) {
            if (ctx->onData(std::string_view(buffer, total)) ==
                StreamControl::Stop) {
                ctx->stoppedByCallback = true;
                return 0;
            }
            return total;
        }
        ctx->responseBody.append(buffer, total);
        return total;
    } catch (...) {
        ctx->callbackException = std::current_exception();
        return 0;
    }
}

size_t CurlHttpRequest::headerCallback(char *buffer, size_t size, size_t nmemb,
                                       void *userdata) {
    try {
        auto *headers =
            static_cast<std::map<std::string, std::string> *>(userdata);
        const size_t total = size * nmemb;
        std::string line(buffer, total);
        if (line.rfind("HTTP/", 0) == 0) {
            headers->clear();
            return total;
        }
        size_t pos = line.find(':');
        if (pos != std::string::npos) {
            std::string key = line.substr(0, pos);
            std::string value = line.substr(pos + 1);
            const auto trim = [](std::string &s) {
                const auto first = s.find_first_not_of(" \t\r\n");
                if (first == std::string::npos) {
                    s.clear();
                    return;
                }
                const auto last = s.find_last_not_of(" \t\r\n");
                s = s.substr(first, last - first + 1);
            };
            trim(key);
            trim(value);
            if (!key.empty()) {
                (*headers)[key] = value;
            }
        }
        return total;
    } catch (...) {
        return 0;
    }
}

int CurlHttpRequest::xferInfoCallback(void *clientp, curl_off_t /*dltotal*/,
                                      curl_off_t /*dlnow*/,
                                      curl_off_t /*ultotal*/,
                                      curl_off_t /*ulnow*/) {
    auto *ctx = static_cast<CurlHttpRequest::TransferContext *>(clientp);
    if (!ctx) {
        return 0;
    }
    if (ctx->stopToken.stop_requested()) {
        return 1;
    }
    if (ctx->idleTimeout.has_value() && ctx->idleTimeout->count() > 0) {
        const auto elapsed =
            std::chrono::steady_clock::now() - ctx->lastProgressAt;
        if (elapsed >= *ctx->idleTimeout) {
            ctx->idleTimedOut = true;
            return 1;
        }
    }
    return 0;
}

std::string CurlHttpRequest::buildQueryString(
    const std::map<std::string, std::string> &params) const {
    std::ostringstream oss;
    for (auto it = params.begin(); it != params.end(); ++it) {
        if (it != params.begin()) {
            oss << "&";
        }
        oss << RequestDetail::urlEncode(it->first) << "="
            << RequestDetail::urlEncode(it->second);
    }
    return oss.str();
}
