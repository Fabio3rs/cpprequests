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

namespace CurlDetail {
namespace {
struct CurlUrlGuard {
    CURLU *u{curl_url()};
    CurlUrlGuard() {
        if (!u) {
            throw std::bad_alloc{};
        }
    }
    ~CurlUrlGuard() noexcept { curl_url_cleanup(u); }
    CurlUrlGuard(const CurlUrlGuard &) = delete;
    CurlUrlGuard &operator=(const CurlUrlGuard &) = delete;
};

struct CurlStrGuard {
    char *ptr{nullptr};
    ~CurlStrGuard() noexcept { curl_free(ptr); }
};

std::string getUrlPart(CURLU *u, CURLUPart part, unsigned int flags = 0) {
    CurlStrGuard s;
    const CURLUcode rc = curl_url_get(u, part, &s.ptr, flags);
    if (rc != CURLUE_OK || !s.ptr) {
        throw std::invalid_argument("Failed to parse URL component");
    }
    return std::string(s.ptr);
}

RequestDetail::ParsedOrigin extractOrigin(CURLU *u) {
    std::string scheme =
        RequestDetail::toLowerAscii(getUrlPart(u, CURLUPART_SCHEME));
    if (scheme != "http" && scheme != "https") {
        throw std::invalid_argument("Unsupported URI scheme: " + scheme);
    }
    std::string host =
        RequestDetail::toLowerAscii(getUrlPart(u, CURLUPART_HOST));
    const int port =
        std::stoi(getUrlPart(u, CURLUPART_PORT, CURLU_DEFAULT_PORT));
    return RequestDetail::ParsedOrigin{std::move(scheme), std::move(host),
                                       port};
}
} // namespace

ResolvedRedirect resolveAndInspectRedirect(const std::string &baseUrl,
                                           const std::string &location) {
    CurlUrlGuard url;
    if (curl_url_set(url.u, CURLUPART_URL, baseUrl.c_str(), 0) != CURLUE_OK) {
        throw std::invalid_argument("Invalid base URL: " + baseUrl);
    }
    const auto fromOrigin = extractOrigin(url.u);
    if (curl_url_set(url.u, CURLUPART_URL, location.c_str(), 0) != CURLUE_OK) {
        throw std::invalid_argument("Invalid redirect Location: " + location);
    }
    const auto toOrigin = extractOrigin(url.u);
    std::string nextUrl = getUrlPart(url.u, CURLUPART_URL);
    return ResolvedRedirect{std::move(nextUrl), fromOrigin, toOrigin};
}
} // namespace CurlDetail

CurlHttpRequest::CurlHttpRequest() {
    ensureCurlGlobalInit();
    curl = CurlDetail::curlraii_t{curl_easy_init()};
    if (!curl) {
        throw std::runtime_error("Failed to initialize cURL");
    }
    setVerifySsl(true); // Enable SSL verification by default
    setFollowRedirects(false);
    CurlDetail::checkCurl(curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L),
                          "CURLOPT_NOSIGNAL");
}

CurlHttpRequest::~CurlHttpRequest() = default;

CurlHttpRequest::CurlHttpRequest(CurlHttpRequest &&other) noexcept
    : curl(std::move(other.curl)), responseBody(std::move(other.responseBody)),
      responseHeaders(std::move(other.responseHeaders)),
      rawResponseHeaders(std::move(other.rawResponseHeaders)),
      responseCode(other.responseCode),
      stoppedByCallback(other.stoppedByCallback),
      defaultHeaders(std::move(other.defaultHeaders)),
      activeHeaderPairs(nullptr), activeTransfer(nullptr),
      mime(std::move(other.mime)), currentUrl(std::move(other.currentUrl)),
      logger(std::move(other.logger)), followRedirects(other.followRedirects),
      maxRedirects(other.maxRedirects), verifySsl(other.verifySsl),
      defaultTimeout(other.defaultTimeout),
      defaultProxy(std::move(other.defaultProxy)),
      defaultCaInfo(std::move(other.defaultCaInfo)) {
    other.responseCode = 0;
    other.stoppedByCallback = false;
}

CurlHttpRequest &CurlHttpRequest::operator=(CurlHttpRequest &&other) noexcept {
    if (this != &other) {
        curl = std::move(other.curl);
        responseBody = std::move(other.responseBody);
        responseHeaders = std::move(other.responseHeaders);
        rawResponseHeaders = std::move(other.rawResponseHeaders);
        responseCode = other.responseCode;
        stoppedByCallback = other.stoppedByCallback;
        defaultHeaders = std::move(other.defaultHeaders);
        activeHeaderPairs = nullptr;
        activeTransfer = nullptr;
        mime = std::move(other.mime);
        currentUrl = std::move(other.currentUrl);
        logger = std::move(other.logger);
        followRedirects = other.followRedirects;
        maxRedirects = other.maxRedirects;
        verifySsl = other.verifySsl;
        defaultTimeout = other.defaultTimeout;
        defaultProxy = std::move(other.defaultProxy);
        defaultCaInfo = std::move(other.defaultCaInfo);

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
    RequestDetail::validateHeaderName(key);
    RequestDetail::validateHeaderValue(value);
    if (activeHeaderPairs) {
        if (stripSensitiveHeaders && RequestDetail::isSensitiveHeader(key)) {
            return *this;
        }
        if (RequestDetail::isFramingHeader(key)) {
            userFramingHeaders.push_back(key);
        }
        RequestDetail::setHeaderInList(*activeHeaderPairs, key, value);
    } else {
        RequestDetail::setHeaderInList(defaultHeaders, key, value);
    }
    return *this;
}

CurlHttpRequest &CurlHttpRequest::setBodyHeader(const std::string &key,
                                                const std::string &value) {
    RequestDetail::validateHeaderName(key);
    RequestDetail::validateHeaderValue(value);
    if (activeHeaderPairs) {
        RequestDetail::setHeaderInList(*activeHeaderPairs, key, value);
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
    if (!activeHeaderPairs) {
        defaultTimeout = timeout;
    }
    applyTimeout(timeout);
    return *this;
}

void CurlHttpRequest::applyFollowRedirects(bool /*enable*/, long /*max*/) {
    // Redirects are handled explicitly in sendRequest() so cross-origin
    // credential stripping, HTTPS->HTTP downgrade protection, and 301/302/303
    // vs 307/308 method/body semantics are enforced uniformly.
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 0L),
        "CURLOPT_FOLLOWLOCATION");
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "http,https"),
        "CURLOPT_PROTOCOLS_STR");
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "http,https"),
        "CURLOPT_REDIR_PROTOCOLS_STR");
}

CurlHttpRequest &CurlHttpRequest::setFollowRedirects(bool enable, long max) {
    if (!activeHeaderPairs) {
        followRedirects = enable;
        maxRedirects = max;
    }
    if (activeTransfer) {
        activeTransfer->followRedirects = enable;
        activeTransfer->maxRedirects = max;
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
    if (!activeHeaderPairs) {
        verifySsl = verify;
    }
    applyVerifySsl(verify);
    return *this;
}

void CurlHttpRequest::applyProxy(const std::string &proxyUrl) {
    RequestDetail::validateHeaderValue(proxyUrl);
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_PROXY, proxyUrl.c_str()),
        "CURLOPT_PROXY");
}

CurlHttpRequest &
CurlHttpRequest::setProxy(std::optional<std::string> proxyUrl) {
    if (proxyUrl.has_value()) {
        RequestDetail::validateHeaderValue(*proxyUrl);
    }
    if (!activeHeaderPairs) {
        defaultProxy = proxyUrl;
    }
    if (proxyUrl.has_value()) {
        applyProxy(*proxyUrl);
    }
    return *this;
}

void CurlHttpRequest::applyCaInfo(const std::filesystem::path &caPath) {
    if (caPath.empty()) {
        throw std::invalid_argument("CaInfo path cannot be empty");
    }
    const std::string s = caPath.string();
    CurlDetail::checkCurl(
        curl_easy_setopt(curl.get(), CURLOPT_CAINFO, s.c_str()),
        "CURLOPT_CAINFO");
}

CurlHttpRequest &
CurlHttpRequest::setCaInfo(std::optional<std::filesystem::path> caPath) {
    if (caPath.has_value() && caPath->empty()) {
        throw std::invalid_argument("CaInfo path cannot be empty");
    }
    if (!activeHeaderPairs) {
        defaultCaInfo = caPath;
    }
    if (caPath.has_value()) {
        applyCaInfo(*caPath);
    }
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
        if (ctx->followRedirects && ctx->responseCode &&
            RequestDetail::isRedirectStatus(*ctx->responseCode) &&
            ctx->hasLocationHeader) {
            return total;
        }
        if (ctx->onHeaders && !ctx->onHeadersFired) {
            ctx->onHeadersFired = true;
            const int status = ctx->responseCode ? *ctx->responseCode : 0;
            ctx->onHeaders(status, ctx->responseHeaders);
        }
        ctx->receivedAnyBytes = true;
        ctx->lastProgressAt = std::chrono::steady_clock::now();
        if (ctx->responseSink) {
            if (ctx->responseSink.onData(std::string_view(buffer, total)) ==
                StreamControl::Stop) {
                ctx->stoppedByCallback = true;
                return 0;
            }
            return total;
        }
        RequestDetail::appendResponseChunk(ctx->responseBody,
                                           std::string_view(buffer, total),
                                           ctx->maxResponseSize);
        return total;
    } catch (...) {
        ctx->callbackException = std::current_exception();
        return 0;
    }
}

size_t CurlHttpRequest::headerCallback(char *buffer, size_t size, size_t nmemb,
                                       void *userdata) {
    try {
        auto *ctx = static_cast<CurlHttpRequest::TransferContext *>(userdata);
        const size_t total = size * nmemb;
        std::string line(buffer, total);
        if (line.rfind("HTTP/", 0) == 0) {
            ctx->responseHeaders.clear();
            ctx->rawResponseHeaders.clear();
            ctx->hasLocationHeader = false;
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
                if (RequestDetail::equalsIgnoreCase(key, "Location") &&
                    !value.empty()) {
                    ctx->hasLocationHeader = true;
                }
                ctx->responseHeaders[key] = value;
                ctx->rawResponseHeaders.emplace_back(std::move(key),
                                                     std::move(value));
            }
        }
        return total;
    } catch (...) {
        return 0;
    }
}

int CurlHttpRequest::xferInfoCallback(void *clientp, curl_off_t /*dltotal*/,
                                      curl_off_t dlnow, curl_off_t /*ultotal*/,
                                      curl_off_t ulnow) {
    auto *ctx = static_cast<CurlHttpRequest::TransferContext *>(clientp);
    if (!ctx) {
        return 0;
    }
    if (ctx->stopToken.stop_requested()) {
        return 1;
    }
    if (dlnow != ctx->lastDlNow || ulnow != ctx->lastUlNow) {
        ctx->lastDlNow = dlnow;
        ctx->lastUlNow = ulnow;
        ctx->lastProgressAt = std::chrono::steady_clock::now();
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
