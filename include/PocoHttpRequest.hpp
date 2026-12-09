#pragma once
#include <Poco/Timespan.h>
#include <memory>
#include <tuple>
#include <type_traits>
#include <variant>
#ifndef POCOHTTPREQUEST_HPP
#define POCOHTTPREQUEST_HPP

#include <Poco/Exception.h>
#include <Poco/JSON/Array.h>
#include <Poco/JSON/Object.h>
#include <Poco/JSON/Parser.h>
#include <Poco/JSON/Stringifier.h>
#include <Poco/Net/FilePartSource.h>
#include <Poco/Net/HTMLForm.h>
#include <Poco/Net/HTTPClientSession.h>
#include <Poco/Net/HTTPRequest.h>
#include <Poco/Net/HTTPResponse.h>
#include <Poco/Net/HTTPSClientSession.h>
#include <Poco/Net/PartHandler.h>
#include <Poco/Net/PartSource.h>
#include <Poco/Net/StringPartSource.h>
#include <Poco/StreamCopier.h>
#include <Poco/URI.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <concepts>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Response.hpp"
#include "SseParser.hpp"

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
#include <nlohmann/json.hpp> // For JSON support
#endif

#if __cplusplus >= 201703L
#include <chrono>
#endif

class PocoHttpRequest {
  public:
    PocoHttpRequest() = default;
    ~PocoHttpRequest() = default;

    int getResponseCode() const { return responseCode; }
    auto getResponseHeaders() const { return response; }

    std::optional<std::string> getResponseHeader(std::string_view key) const {
        for (const auto &kv : response) {
            if (RequestDetail::equalsIgnoreCase(kv.first, key)) {
                return kv.second;
            }
        }
        return std::nullopt;
    }

    Poco::JSON::Object::Ptr getResponsePocoJson() const {
        Poco::JSON::Parser parser;
        auto result = parser.parse(responseBody);
        return result.extract<Poco::JSON::Object::Ptr>();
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
        resp.stoppedByCallback = stoppedByCallback;
        resp.partial = stoppedByCallback;
        for (const auto &header : response) {
            resp.headers[header.first] = header.second;
            resp.rawHeaders.emplace_back(header.first, header.second);
        }
        return resp;
    }

    PocoHttpRequest &
    setHeaders(const std::multimap<std::string, std::string> &headers) {
        for (const auto &header : headers) {
            setHeader(header.first, header.second);
        }
        return *this;
    }

    PocoHttpRequest &setHeader(const std::string &key,
                               const std::string &value) {
        RequestDetail::validateHeaderName(key);
        RequestDetail::validateHeaderValue(value);
        if (!inRequest) {
            RequestDetail::setHeaderInList(defaultHeaders, key, value);
        } else {
            if (stripSensitiveHeaders &&
                RequestDetail::isSensitiveHeader(key)) {
                return *this;
            }
            if (RequestDetail::isFramingHeader(key)) {
                userFramingHeaders.push_back(key);
            }
        }
        httpRequest.set(key, value);
        return *this;
    }

    PocoHttpRequest &setBodyHeader(const std::string &key,
                                   const std::string &value) {
        RequestDetail::validateHeaderName(key);
        RequestDetail::validateHeaderValue(value);
        httpRequest.set(key, value);
        return *this;
    }

    PocoHttpRequest &setTimeout(long seconds) {
        return setTimeout(std::chrono::seconds(seconds));
    }

    PocoHttpRequest &setTimeout(std::chrono::milliseconds ms) {
        if (ms.count() < 0) {
            throw std::invalid_argument("Timeout cannot be negative");
        }
        Poco::Timespan ts(static_cast<Poco::Timespan::TimeDiff>(ms.count()) *
                          Poco::Timespan::MILLISECONDS);
        if (!inRequest) {
            defaultTimeout = ts;
            hasDefaultTimeout = true;
        }
        requestTimeout = ts;
        timeout = ts;
        return *this;
    }

    PocoHttpRequest &setConnectTimeout(std::chrono::milliseconds ms) {
        if (ms.count() < 0) {
            throw std::invalid_argument("ConnectTimeout cannot be negative");
        }
        Poco::Timespan ts(static_cast<Poco::Timespan::TimeDiff>(ms.count()) *
                          Poco::Timespan::MILLISECONDS);
        if (!inRequest) {
            defaultConnectTimeout = ts;
        } else {
            requestConnectTimeout = ts;
        }
        return *this;
    }

    PocoHttpRequest &setFollowRedirects(bool enable, int max = 5) {
        if (!inRequest) {
            followRedirects = enable;
            maxRedirects = max;
        }
        requestFollowRedirects = enable;
        requestMaxRedirects = max;
        return *this;
    }

    template <class Fun, typename... Args>
    decltype(auto) sendRequest(Fun convertRet, std::string_view method,
                               const std::string &url, Args &&...args) {
        std::string currentUrl = url;
        std::string currentMethod(method);
        int redirectsRemaining = maxRedirects;
        bool redirectSuppressBody = false;
        bool redirectStripSensitive = false;
        bool allowCrossOriginRedirect = false;
        bool allowRedirectDowngrade = false;
        bool effectiveFollowRedirects = followRedirects;
        bool firstHop = true;
        responseCode = 0;

        while (true) {
            responseBody.clear();
            response.clear();
            responseCode = 0;
            httpRequest = Poco::Net::HTTPRequest{};
            userFramingHeaders.clear();
            for (const auto &header : defaultHeaders) {
                if (redirectStripSensitive &&
                    RequestDetail::isSensitiveHeader(header.first)) {
                    continue;
                }
                if (redirectSuppressBody &&
                    RequestDetail::isFramingHeader(header.first)) {
                    continue;
                }
                httpRequest.set(header.first, header.second);
                if (RequestDetail::isFramingHeader(header.first)) {
                    userFramingHeaders.push_back(header.first);
                }
            }

            Poco::URI uri(currentUrl);
            const std::string scheme = uri.getScheme();
            if (scheme != "http" && scheme != "https") {
                throw std::invalid_argument("Unsupported URI scheme: " +
                                            scheme);
            }

            if (!session || scheme != sessionScheme ||
                uri.getHost() != session->getHost() ||
                uri.getPort() != session->getPort()) {
                if (scheme == "https") {
                    session = std::make_unique<Poco::Net::HTTPSClientSession>();
                } else {
                    session = std::make_unique<Poco::Net::HTTPClientSession>();
                }
                sessionScheme = scheme;
                session->setHost(uri.getHost());
                session->setPort(uri.getPort());
            }

            if (hasDefaultTimeout) {
                timeout = defaultTimeout;
            } else {
                timeout = Poco::Timespan{60, 0};
            }

            httpRequest.setURI(uri.getPathAndQuery());
            httpRequest.setMethod(currentMethod);

            struct RequestScope {
                PocoHttpRequest &self;
                explicit RequestScope(PocoHttpRequest &s) : self(s) {
                    self.inRequest = true;
                    self.activeResponseSink = {};
                    self.activeOnHeaders = nullptr;
                    self.activeMaxResponseSize = 0;
                    self.activeMultipart.reset();
                    self.bodyKind = RequestBody::BodyKind::None;
                    self.requestTimeout.reset();
                    self.requestConnectTimeout.reset();
                    self.requestFollowRedirects.reset();
                    self.requestMaxRedirects.reset();
                    self.requestAllowCrossOrigin.reset();
                    self.requestAllowDowngrade.reset();
                    self.requestProxy.reset();
                }
                ~RequestScope() {
                    self.inRequest = false;
                    self.activeResponseSink = {};
                    self.activeOnHeaders = nullptr;
                    self.activeMaxResponseSize = 0;
                    self.activeMultipart.reset();
                    self.bodyKind = RequestBody::BodyKind::None;
                    self.userFramingHeaders.clear();
                    self.rawDataHasContentType = false;
                    self.suppressBody = false;
                    self.stripSensitiveHeaders = false;
                    self.requestTimeout.reset();
                    self.requestConnectTimeout.reset();
                    self.requestFollowRedirects.reset();
                    self.requestMaxRedirects.reset();
                    self.requestAllowCrossOrigin.reset();
                    self.requestAllowDowngrade.reset();
                    self.requestProxy.reset();
                }
            } scope{*this};

            stoppedByCallback = false;
            suppressBody = redirectSuppressBody;
            stripSensitiveHeaders = redirectStripSensitive;

            (args(*this), ...);

            RequestDetail::validateFramingHeaders(bodyKind, userFramingHeaders,
                                                  rawDataHasContentType);
            effectiveFollowRedirects =
                requestFollowRedirects.value_or(followRedirects);
            allowCrossOriginRedirect = requestAllowCrossOrigin.value_or(false);
            allowRedirectDowngrade = requestAllowDowngrade.value_or(false);
            if (firstHop) {
                redirectsRemaining = requestMaxRedirects.value_or(maxRedirects);
                firstHop = false;
            }

            if (activeMultipart) {
                bool isPatchWithBody = false;
                if (httpRequest.getMethod() == "PATCH") {
                    isPatchWithBody = true;
                    httpRequest.setMethod("POST");
                }
                activeMultipart->prepareSubmit(httpRequest);
                if (isPatchWithBody) {
                    httpRequest.setMethod("PATCH");
                }
            }

            const Poco::Timespan sendRecvTimeout =
                requestTimeout.value_or(timeout);
            const Poco::Timespan connTimeout = requestConnectTimeout.value_or(
                defaultConnectTimeout.value_or(sendRecvTimeout));
            session->setTimeout(connTimeout, sendRecvTimeout, sendRecvTimeout);

            const auto effectiveProxy =
                requestProxy.has_value() ? requestProxy : defaultProxy;
            if (effectiveProxy.has_value()) {
                if (effectiveProxy->empty()) {
                    if (!session->getProxyHost().empty()) {
                        session->setProxy("", 0);
                    }
                } else {
                    const Poco::URI proxyUri(*effectiveProxy);
                    const std::string proxyScheme =
                        RequestDetail::toLowerAscii(proxyUri.getScheme());
                    if (proxyScheme != "http") {
                        throw std::invalid_argument(
                            "Poco backend only supports http:// proxies");
                    }
                    const std::string proxyHost =
                        RequestDetail::toLowerAscii(proxyUri.getHost());
                    const auto proxyPort =
                        static_cast<Poco::UInt16>(proxyUri.getPort());
                    if (session->getProxyHost() != proxyHost ||
                        session->getProxyPort() != proxyPort) {
                        session->setProxy(proxyHost, proxyPort);
                    }
                }
            } else if (!session->getProxyHost().empty()) {
                session->setProxy("", 0);
            }

            try {
                std::ostream &os = session->sendRequest(httpRequest);

                (
                    [&](auto &&arg) {
                        if constexpr (std::invocable<decltype(arg),
                                                     PocoHttpRequest &,
                                                     std::ostream &>) {
                            arg(*this, os);
                        }
                    }(args),
                    ...);

                response.clear();
                std::istream &is = session->receiveResponse(response);

                responseCode = response.getStatus();

                const bool willRedirect =
                    effectiveFollowRedirects &&
                    RequestDetail::isRedirectStatus(responseCode) &&
                    response.has("Location") &&
                    !response.get("Location").empty();

                if (!willRedirect && activeOnHeaders) {
                    std::map<std::string, std::string> hdrMap;
                    for (const auto &header : response) {
                        hdrMap[header.first] = header.second;
                    }
                    activeOnHeaders(responseCode, hdrMap);
                }

                if (activeResponseSink && !willRedirect) {
                    bool receivedAny = false;
                    std::array<char, 8192> buf{};
                    auto *sb = is.rdbuf();
                    while (sb) {
                        const std::streamsize avail = sb->in_avail();
                        std::streamsize n = 0;
                        if (avail > 0) {
                            const auto toRead = std::min<std::streamsize>(
                                avail,
                                static_cast<std::streamsize>(buf.size()));
                            n = sb->sgetn(buf.data(), toRead);
                        } else {
                            const int ch = sb->sbumpc();
                            if (ch == std::char_traits<char>::eof()) {
                                break;
                            }
                            buf[0] = static_cast<char>(ch);
                            n = 1;
                            const std::streamsize more = sb->in_avail();
                            if (more > 0) {
                                const auto toRead = std::min<std::streamsize>(
                                    more, static_cast<std::streamsize>(
                                              buf.size() - 1));
                                n += sb->sgetn(buf.data() + 1, toRead);
                            }
                        }
                        if (n > 0) {
                            receivedAny = true;
                            if (activeResponseSink.onData(std::string_view(
                                    buf.data(), static_cast<std::size_t>(n))) ==
                                StreamControl::Stop) {
                                stoppedByCallback = true;
                                session.reset();
                                sessionScheme.clear();
                                break;
                            }
                        }
                    }
                    if (!stoppedByCallback && !receivedAny) {
                        if (activeResponseSink.onData(std::string_view{}) ==
                            StreamControl::Stop) {
                            stoppedByCallback = true;
                            session.reset();
                            sessionScheme.clear();
                        }
                    }
                    if (!stoppedByCallback && activeResponseSink.onComplete) {
                        activeResponseSink.onComplete();
                    }
                } else if (willRedirect) {
                    std::array<char, 8192> discardBuf{};
                    while (
                        is.read(discardBuf.data(), static_cast<std::streamsize>(
                                                       discardBuf.size())) ||
                        is.gcount() > 0) {
                    }
                    responseBody.clear();
                } else if (activeMaxResponseSize == 0) {
                    Poco::StreamCopier::copyToString(is, responseBody);
                } else {
                    std::array<char, 8192> buf{};
                    while (is.read(buf.data(),
                                   static_cast<std::streamsize>(buf.size())) ||
                           is.gcount() > 0) {
                        const auto count =
                            static_cast<std::size_t>(is.gcount());
                        RequestDetail::appendResponseChunk(
                            responseBody, std::string_view(buf.data(), count),
                            activeMaxResponseSize);
                    }
                }
            } catch (const Poco::Exception &ex) {
                session.reset();
                sessionScheme.clear();
                throw std::runtime_error("Poco HTTP error: " +
                                         ex.displayText());
            } catch (...) {
                session.reset();
                sessionScheme.clear();
                throw;
            }

            const bool isRedirect =
                RequestDetail::isRedirectStatus(responseCode) &&
                response.has("Location") && !response.get("Location").empty();

            if (effectiveFollowRedirects && isRedirect) {
                if (redirectsRemaining-- <= 0) {
                    throw std::runtime_error(
                        "Poco HTTP error: Maximum redirect limit exceeded");
                }
                const RequestDetail::ParsedOrigin fromOrigin{
                    RequestDetail::toLowerAscii(uri.getScheme()),
                    RequestDetail::toLowerAscii(uri.getHost()),
                    static_cast<int>(uri.getPort())};
                Poco::URI targetUri(uri);
                targetUri.resolve(response.get("Location"));
                const std::string targetScheme =
                    RequestDetail::toLowerAscii(targetUri.getScheme());
                if (targetScheme != "http" && targetScheme != "https") {
                    throw std::invalid_argument("Unsupported URI scheme: " +
                                                targetScheme);
                }
                const RequestDetail::ParsedOrigin toOrigin{
                    targetScheme,
                    RequestDetail::toLowerAscii(targetUri.getHost()),
                    static_cast<int>(targetUri.getPort())};
                const bool hadBody = (bodyKind != RequestBody::BodyKind::None);
                const auto decision = RequestDetail::evaluateRedirectPolicy(
                    responseCode, currentMethod, hadBody, fromOrigin, toOrigin,
                    allowCrossOriginRedirect, allowRedirectDowngrade);
                currentMethod = decision.nextMethod;
                redirectSuppressBody =
                    redirectSuppressBody || decision.suppressBody;
                redirectStripSensitive =
                    redirectStripSensitive || decision.stripSensitiveHeaders;
                currentUrl = targetUri.toString();
                continue;
            }

            if constexpr (std::is_invocable_v<Fun, PocoHttpRequest &,
                                              std::string &, int>) {
                return convertRet(*this, responseBody, responseCode);
            } else {
                return convertRet(responseBody, responseCode);
            }
        }
    }

    template <typename... Args>
    HttpResponse request(std::string_view method, const std::string &url,
                         Args &&...args) {
        sendRequest(defaultConvert, method, url, std::forward<Args>(args)...);
        return getResponse();
    }

    static const std::string &defaultConvert(PocoHttpRequest & /*ununsed*/,
                                             const std::string &res,
                                             int /*ununsed*/) {
        return res;
    }

    template <typename... Args>
    const std::string &get(const std::string &url, Args &&...args) {
        return sendRequest(defaultConvert, "GET", url,
                           std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &post(const std::string &url, Args &&...args) {
        return sendRequest(defaultConvert, "POST", url,
                           std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &put(const std::string &url, Args &&...args) {
        return sendRequest(defaultConvert, "PUT", url,
                           std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &patch(const std::string &url, Args &&...args) {
        return sendRequest(defaultConvert, "PATCH", url,
                           std::forward<Args>(args)...);
    }

    template <typename... Args>
    const std::string &delete_(const std::string &url, Args &&...args) {
        return sendRequest(defaultConvert, "DELETE", url,
                           std::forward<Args>(args)...);
    }

    template <
        class Fun, typename... Args,
        typename = std::enable_if_t<
            std::is_invocable_v<Fun, std::string &, int> ||
            std::is_invocable_v<Fun, PocoHttpRequest &, std::string &, int>>>
    auto get(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "GET", url, std::forward<Args>(args)...);
    }

    template <
        class Fun, typename... Args,
        typename = std::enable_if_t<
            std::is_invocable_v<Fun, std::string &, int> ||
            std::is_invocable_v<Fun, PocoHttpRequest &, std::string &, int>>>
    auto post(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "POST", url,
                           std::forward<Args>(args)...);
    }

    template <
        class Fun, typename... Args,
        typename = std::enable_if_t<
            std::is_invocable_v<Fun, std::string &, int> ||
            std::is_invocable_v<Fun, PocoHttpRequest &, std::string &, int>>>
    auto put(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "PUT", url, std::forward<Args>(args)...);
    }

    template <
        class Fun, typename... Args,
        typename = std::enable_if_t<
            std::is_invocable_v<Fun, std::string &, int> ||
            std::is_invocable_v<Fun, PocoHttpRequest &, std::string &, int>>>
    auto patch(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "PATCH", url,
                           std::forward<Args>(args)...);
    }

    template <
        class Fun, typename... Args,
        typename = std::enable_if_t<
            std::is_invocable_v<Fun, std::string &, int> ||
            std::is_invocable_v<Fun, PocoHttpRequest &, std::string &, int>>>
    auto delete_(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "DELETE", url,
                           std::forward<Args>(args)...);
    }

    std::unique_ptr<Poco::Net::HTTPClientSession> session;
    std::string sessionScheme;
    Poco::Net::HTTPRequest httpRequest;
    Poco::Net::HTTPResponse response;
    std::string responseBody;
    std::vector<std::pair<std::string, std::string>> defaultHeaders;
    Poco::Timespan timeout{60, 0};
    Poco::Timespan defaultTimeout{60, 0};
    std::optional<Poco::Timespan> defaultConnectTimeout;
    std::optional<Poco::Timespan> requestTimeout;
    std::optional<Poco::Timespan> requestConnectTimeout;
    std::optional<bool> requestFollowRedirects;
    std::optional<int> requestMaxRedirects;
    std::optional<bool> requestAllowCrossOrigin;
    std::optional<bool> requestAllowDowngrade;
    std::optional<std::string> defaultProxy;
    std::optional<std::string> requestProxy;
    void claimBody(RequestBody::BodyKind kind) {
        if (bodyKind != RequestBody::BodyKind::None) {
            throw std::logic_error("Multiple HTTP body modifiers");
        }
        bodyKind = kind;
    }

    void claimResponseSink(RequestDetail::ResponseSink sink) {
        if (activeResponseSink) {
            throw std::logic_error("Multiple HTTP response sink modifiers");
        }
        activeResponseSink = std::move(sink);
    }

    bool hasDefaultTimeout = false;
    bool inRequest = false;
    bool stoppedByCallback = false;
    bool suppressBody = false;
    bool stripSensitiveHeaders = false;
    bool rawDataHasContentType = false;
    RequestBody::BodyKind bodyKind{RequestBody::BodyKind::None};
    std::vector<std::string> userFramingHeaders;
    std::unique_ptr<Poco::Net::HTMLForm> activeMultipart;
    RequestDetail::ResponseSink activeResponseSink;
    std::function<void(int, const std::map<std::string, std::string> &)>
        activeOnHeaders;
    std::size_t activeMaxResponseSize = 0;

    int responseCode = 0;
    bool followRedirects = false;
    int maxRedirects = 5;
};

namespace PocoRequestArgs {

using RequestBody::Field;
using RequestBody::Fields;
using RequestBody::File;
using RequestBody::Files;
using RequestBody::Memory;
using RequestModifiers::Accept;
using RequestModifiers::BasicAuth;
using RequestModifiers::BearerAuth;
using RequestModifiers::UserAgent;

struct ResponsePocoJson {
    auto operator()(PocoHttpRequest & /*ununsed*/, std::istream &is,
                    int /*ununsed*/) const {
        return Poco::JSON::Parser()
            .parse(is)
            .extract<Poco::JSON::Object::Ptr>();
    }

    auto operator()(PocoHttpRequest & /*ununsed*/, const std::string &jsonIn,
                    int /*ununsed*/) const {
        return Poco::JSON::Parser()
            .parse(jsonIn)
            .extract<Poco::JSON::Object::Ptr>();
    }
};

struct ResponseJson {
#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    auto operator()(PocoHttpRequest & /*ununsed*/, std::istream &is,
                    int /*ununsed*/) const {
        nlohmann::json json;
        is >> json;
        return json;
    }

    auto operator()(PocoHttpRequest & /*ununsed*/, const std::string &jsonIn,
                    int /*ununsed*/) const {
        return nlohmann::json::parse(jsonIn);
    }

    auto operator()(const std::string &json, int /*ununse*/) const {
        return nlohmann::json::parse(json);
    }

#else
    auto operator()(PocoHttpRequest & /*ununsed*/, std::istream &is,
                    int /*ununsed*/) const {
        return Poco::JSON::Parser()
            .parse(is)
            .extract<Poco::JSON::Object::Ptr>();
    }

    auto operator()(PocoHttpRequest & /*ununsed*/, const std::string &jsonIn,
                    int /*ununsed*/) const {
        return Poco::JSON::Parser()
            .parse(jsonIn)
            .extract<Poco::JSON::Object::Ptr>();
    }
#endif
};

struct Json {
    void operator()(PocoHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        request.claimBody(RequestBody::BodyKind::Json);
        request.setBodyHeader("Content-Type", "application/json");
        request.setBodyHeader("Content-Length", std::to_string(body.size()));
    }

    void operator()(PocoHttpRequest &request, std::ostream &os) const {
        if (request.suppressBody) {
            return;
        }
        os.write(body.data(), static_cast<std::streamsize>(body.size()));
    }

    Json(std::string json) : body(std::move(json)) {}

    Json(const Poco::JSON::Object::Ptr &json) {
        std::ostringstream os;
        json->stringify(os);
        body = os.str();
    }

    Json(const Poco::JSON::Array::Ptr &json) {
        std::ostringstream os;
        json->stringify(os);
        body = os.str();
    }

#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
    Json(const nlohmann::json &json) : body(json.dump()) {}
#endif

    Json(const Json &) = default;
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

    void operator()(PocoHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        request.claimBody(RequestBody::BodyKind::RawData);
        const auto byteSize = this->template checkedByteSize<std::streamsize>();
        request.setBodyHeader("Content-Length", std::to_string(byteSize));

        if (!this->contentType.empty()) {
            request.rawDataHasContentType = true;
            request.setBodyHeader("Content-Type", this->contentType);
        }
    }

    void operator()(PocoHttpRequest &request, std::ostream &os) const {
        if (request.suppressBody || this->body.empty()) {
            return;
        }
        const auto byteSize = this->template checkedByteSize<std::streamsize>();
        os.write(reinterpret_cast<const char *>(this->body.data()), byteSize);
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

    void operator()(PocoHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        request.claimBody(RequestBody::BodyKind::Form);
        request.setBodyHeader("Content-Type",
                              "application/x-www-form-urlencoded");
        request.setBodyHeader("Content-Length", std::to_string(body.size()));
    }

    void operator()(PocoHttpRequest &request, std::ostream &os) const {
        if (request.suppressBody) {
            return;
        }
        os.write(body.data(), static_cast<std::streamsize>(body.size()));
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

struct PocoMultipartSink {
    Poco::Net::HTMLForm &form;

    void addPart(const std::string &name,
                 std::unique_ptr<Poco::Net::PartSource> source) {
        form.addPart(name, source.get());
        (void)source.release();
    }

    void addField(const std::string &name, const std::string &value) {
        RequestDetail::validateMultipartMetadata(name, "multipart field name");
        addPart(name, std::make_unique<Poco::Net::StringPartSource>(
                          value, "text/plain"));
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

        const std::string pathStr = file.path.string();
        std::unique_ptr<Poco::Net::PartSource> source;
        if (!file.filename.empty()) {
            const std::string effectiveType = file.contentType.empty()
                                                  ? "application/octet-stream"
                                                  : file.contentType;
            source = std::make_unique<Poco::Net::FilePartSource>(
                pathStr, file.filename, effectiveType);
        } else if (!file.contentType.empty()) {
            source = std::make_unique<Poco::Net::FilePartSource>(
                pathStr, file.contentType);
        } else {
            source = std::make_unique<Poco::Net::FilePartSource>(pathStr);
        }
        addPart(file.name, std::move(source));
    }

    void addMemory(const Memory &mem) {
        RequestDetail::validateMultipartMetadata(mem.name,
                                                 "multipart field name");
        RequestDetail::validateMultipartMetadata(mem.filename,
                                                 "multipart filename", true);
        RequestDetail::validateMultipartMetadata(
            mem.contentType, "multipart content type", true);

        std::string payload(reinterpret_cast<const char *>(mem.data.data()),
                            mem.data.size());
        std::unique_ptr<Poco::Net::PartSource> source;
        if (!mem.filename.empty()) {
            const std::string effectiveType = mem.contentType.empty()
                                                  ? "application/octet-stream"
                                                  : mem.contentType;
            source = std::make_unique<Poco::Net::StringPartSource>(
                payload, effectiveType, mem.filename);
        } else if (!mem.contentType.empty()) {
            source = std::make_unique<Poco::Net::StringPartSource>(
                payload, mem.contentType);
        } else {
            source = std::make_unique<Poco::Net::StringPartSource>(
                payload, "text/plain");
        }
        addPart(mem.name, std::move(source));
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

    void operator()(PocoHttpRequest &request) const {
        if (request.suppressBody) {
            return;
        }
        RequestDetail::validateMultipartMethod(request.httpRequest.getMethod());
        request.claimBody(RequestBody::BodyKind::Multipart);
        request.activeMultipart =
            std::make_unique<Poco::Net::HTMLForm>("multipart/form-data");
        PocoMultipartSink sink{*request.activeMultipart};
        this->applyToSink(sink);
    }

    void operator()(PocoHttpRequest &request, std::ostream &os) const {
        if (!request.suppressBody && request.activeMultipart) {
            request.activeMultipart->write(os);
        }
    }
};

template <class... Parts>
Multipart(Parts...) -> Multipart<std::decay_t<Parts>...>;

struct Headers {
    void operator()(PocoHttpRequest &request) const {
        for (const auto &header : headers) {
            request.setHeader(header.first, header.second);
        }
    }

    void operator()(PocoHttpRequest & /*ununsed*/,
                    std::ostream & /*ununsed*/) const {}

    std::multimap<std::string, std::string> headers;
};

struct FollowRedirects {
    void operator()(PocoHttpRequest &request) const {
        request.requestFollowRedirects = enable;
        request.requestMaxRedirects = max;
        request.requestAllowCrossOrigin = allowCrossOrigin;
        request.requestAllowDowngrade = allowDowngrade;
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    bool enable{true};
    int max{5};
    bool allowCrossOrigin{false};
    bool allowDowngrade{false};
};

struct Proxy {
    Proxy() = default;
    explicit Proxy(std::string url) : url(std::move(url)) {}
    void operator()(PocoHttpRequest &request) const {
        RequestDetail::validateHeaderValue(url);
        request.requestProxy = url;
    }

    std::string url;
};

struct MaxResponseSize {
    explicit MaxResponseSize(std::size_t bytes) : maxBytes(bytes) {}
    void operator()(PocoHttpRequest &request) const {
        request.activeMaxResponseSize = maxBytes;
    }

    std::size_t maxBytes{0};
};

struct OnHeaders {
    template <class Fn>
        requires std::invocable<Fn &, int,
                                const std::map<std::string, std::string> &>
    explicit OnHeaders(Fn fn) : callback(std::move(fn)) {}
    void operator()(PocoHttpRequest &request) const {
        request.activeOnHeaders = callback;
    }

    std::function<void(int, const std::map<std::string, std::string> &)>
        callback;
};

struct Timeout {
    void operator()(PocoHttpRequest &request) const {
        request.setTimeout(timeout);
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    std::chrono::milliseconds timeout;

    Timeout(std::chrono::milliseconds timeout) : timeout(timeout) {}
    Timeout(long seconds) : timeout(std::chrono::seconds(seconds)) {}
};

struct ConnectTimeout {
    void operator()(PocoHttpRequest &request) const {
        request.setConnectTimeout(timeout);
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    std::chrono::milliseconds timeout;
};

struct KeepAlive {
    KeepAlive() = default;

    KeepAlive(long idle, long interval)
        : keepIdle(idle, 0), keepInterval(interval, 0) {}

#if __cplusplus >= 201703L
    KeepAlive(std::chrono::seconds idle, std::chrono::seconds interval)
        : keepIdle(idle.count(), 0), keepInterval(interval.count(), 0) {}
#endif

    void operator()(PocoHttpRequest &request) const {
        // Set Keep-Alive headers
        request.httpRequest.set("Connection", "keep-alive");

        if (request.session) {
            request.session->setKeepAlive(true);
        }
    }

    void operator()(PocoHttpRequest &request, std::ostream & /*unused*/) const {
#if defined(TCP_KEEPIDLE) && defined(TCP_KEEPINTVL)
        if (request.session) {
            auto socket = dynamic_cast<Poco::Net::StreamSocket *>(
                &request.session->socket());
            if (socket && socket->impl() && socket->impl()->initialized()) {
                Poco::Net::SocketImpl *impl = socket->impl();
                impl->setOption(IPPROTO_TCP, TCP_KEEPIDLE, keepIdle);
                impl->setOption(IPPROTO_TCP, TCP_KEEPINTVL, keepInterval);
            }
        }
#else
        (void)request;
#endif
    }

    Poco::Timespan keepIdle{80L,
                            0}; // Default time before sending keep-alive probes
    Poco::Timespan keepInterval{
        60L, 0}; // Default interval between keep-alive probes
};

struct OnData {
    template <class Fn>
        requires std::invocable<Fn &, std::string_view>
    explicit OnData(Fn fn)
        : callback(RequestDetail::makeDataCallback(std::move(fn))) {}

    void operator()(PocoHttpRequest &request) const {
        request.claimResponseSink(RequestDetail::ResponseSink{callback, {}});
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    std::function<StreamControl(std::string_view)> callback;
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

    void operator()(PocoHttpRequest &request) const {
        auto p = std::make_shared<SseParser>(callback, maxBytes);
        auto *req = &request;
        request.claimResponseSink(RequestDetail::ResponseSink{
            [p, req](std::string_view chunk) -> StreamControl {
                const int status = req->getResponseCode();
                const bool isSse = status >= 200 && status < 300 &&
                                   (!req->response.has("Content-Type") ||
                                    RequestDetail::isEventStreamContentType(
                                        req->response.get("Content-Type")));
                if (!isSse) {
                    RequestDetail::appendResponseChunk(
                        req->responseBody, chunk, req->activeMaxResponseSize);
                    return StreamControl::Continue;
                }
                return p->feed(chunk);
            },
            {}});
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    SseParser::EventCallback callback;
    std::size_t maxBytes;
};

struct SaveToStream {
    explicit SaveToStream(std::ostream &out) : stream(&out) {}

    void operator()(PocoHttpRequest &request) const {
        request.claimResponseSink(RequestDetail::ResponseSink{
            RequestDetail::makeStreamWriter(*stream), {}});
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    std::ostream *stream;
};

struct SaveToFile {
    explicit SaveToFile(std::filesystem::path filePath)
        : path(std::move(filePath)) {}

    void operator()(PocoHttpRequest &request) const {
        request.claimResponseSink(RequestDetail::makeFileWriter(path));
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    std::filesystem::path path;
};

} // namespace PocoRequestArgs

#endif // POCOHTTPREQUEST_HPP
