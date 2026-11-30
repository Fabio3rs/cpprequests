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

namespace PocoRequestArgs {
struct Form;
struct Files;
} // namespace PocoRequestArgs

class PocoHttpRequest {
  public:
    PocoHttpRequest() = default;
    ~PocoHttpRequest() = default;

    int getResponseCode() const { return responseCode; }
    auto getResponseHeaders() const { return response; }

    std::optional<std::string> getResponseHeader(const std::string &key) const {
        auto it = response.find(key);
        if (it != response.end()) {
            return it->second;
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
        for (const auto &header : response) {
            resp.headers.emplace(header.first, header.second);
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
        if (!inRequest) {
            defaultHeaders.emplace(key, value);
        }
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
        followRedirects = enable;
        maxRedirects = max;
        return *this;
    }

    PocoHttpRequest &setFilesAndForm(PocoRequestArgs::Files *files,
                                     PocoRequestArgs::Form *form);

    template <class Fun, typename... Args>
    decltype(auto) sendRequest(Fun convertRet, const std::string &method,
                               const std::string &url, Args &&...args) {
        std::string currentUrl = url;
        std::string currentMethod = method;
        int redirectsRemaining = maxRedirects;
        responseCode = 0;

        while (true) {
            responseBody.clear();
            response.clear();
            responseCode = 0;
            filesHandledForm = false;
            httpRequest = Poco::Net::HTTPRequest{};
            for (const auto &header : defaultHeaders) {
                httpRequest.set(header.first, header.second);
            }

            PocoRequestArgs::Form *form = nullptr;
            PocoRequestArgs::Files *files = nullptr;

            if constexpr (std::tuple_size<std::tuple<Args...>>::value > 0) {
                (
                    [&](auto &arg) {
                        using T = std::decay_t<decltype(arg)>;
                        if constexpr (std::is_same_v<T,
                                                     PocoRequestArgs::Form>) {
                            form = &arg;
                        } else if constexpr (std::is_same_v<
                                                 T, PocoRequestArgs::Files>) {
                            files = &arg;
                        } else {
                            /**/
                        }
                    }(args),
                    ...);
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
                    self.activeOnData = nullptr;
                    self.requestTimeout.reset();
                    self.requestConnectTimeout.reset();
                }
                ~RequestScope() {
                    self.inRequest = false;
                    self.activeOnData = nullptr;
                    self.requestTimeout.reset();
                    self.requestConnectTimeout.reset();
                }
            } scope{*this};

            stoppedByCallback = false;
            setFilesAndForm(files, form);

            (args(*this), ...);

            const Poco::Timespan sendRecvTimeout =
                requestTimeout.value_or(timeout);
            const Poco::Timespan connTimeout = requestConnectTimeout.value_or(
                defaultConnectTimeout.value_or(sendRecvTimeout));
            session->setTimeout(connTimeout, sendRecvTimeout, sendRecvTimeout);

            try {
                std::ostream &os = session->sendRequest(httpRequest);

                (args(*this, os), ...);

                response.clear();
                std::istream &is = session->receiveResponse(response);

                responseCode = response.getStatus();

                const bool willRedirect =
                    followRedirects && responseCode >= 300 &&
                    responseCode < 400 && response.has("Location") &&
                    currentMethod == "GET" && redirectsRemaining > 0;

                if (activeOnData && !willRedirect) {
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
                        if (n > 0 &&
                            activeOnData(std::string_view(
                                buf.data(), static_cast<std::size_t>(n))) ==
                                StreamControl::Stop) {
                            stoppedByCallback = true;
                            session.reset();
                            sessionScheme.clear();
                            break;
                        }
                    }
                } else {
                    Poco::StreamCopier::copyToString(is, responseBody);
                    if (willRedirect) {
                        responseBody.clear();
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

            const bool isRedirect = responseCode >= 300 && responseCode < 400 &&
                                    response.has("Location");

            if (followRedirects && isRedirect && currentMethod == "GET" &&
                redirectsRemaining-- > 0) {
                Poco::URI location(response.get("Location"));
                if (location.isRelative()) {
                    uri.resolve(location);
                    currentUrl = uri.toString();
                } else {
                    currentUrl = location.toString();
                }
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
    HttpResponse request(const std::string &method, const std::string &url,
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
    std::multimap<std::string, std::string> defaultHeaders;
    Poco::Timespan timeout{60, 0};
    Poco::Timespan defaultTimeout{60, 0};
    std::optional<Poco::Timespan> defaultConnectTimeout;
    std::optional<Poco::Timespan> requestTimeout;
    std::optional<Poco::Timespan> requestConnectTimeout;
    bool hasDefaultTimeout = false;
    bool inRequest = false;
    bool filesHandledForm = false;
    bool stoppedByCallback = false;
    std::function<StreamControl(std::string_view)> activeOnData;

    int responseCode = 0;
    bool followRedirects = true;
    int maxRedirects = 5;
};

namespace PocoRequestArgs {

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
        request.setHeader("Content-Type", "application/json");
        request.setHeader("Content-Length", std::to_string(body.size()));
    }

    void operator()(PocoHttpRequest & /*ununsed*/, std::ostream &os) const {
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

    void operator()(PocoHttpRequest &request) const {
        const auto byteSize =
            body.size() * sizeof(typename ContiguousContainer::value_type);
        request.setHeader("Content-Length", std::to_string(byteSize));

        if (!contentType.empty()) {
            request.setHeader("Content-Type", contentType);
        }
    }

    void operator()(PocoHttpRequest & /*ununsed*/, std::ostream &os) const {
        const auto byteSize =
            body.size() * sizeof(typename ContiguousContainer::value_type);
        os.write(reinterpret_cast<const char *>(body.data()),
                 static_cast<std::streamsize>(byteSize));
    }

    ContiguousContainer body;
    std::string contentType;
};

template <std::size_t N>
RawData(const char (&)[N], std::string = "") -> RawData<std::string>;

template <class T, std::size_t N>
RawData(const T (&)[N], std::string = "") -> RawData<std::vector<T>>;

struct Form {
    void operator()(PocoHttpRequest &request) const {
        if (request.filesHandledForm) {
            return;
        }
        bool isPatchWithBody = false;
        if (request.httpRequest.getMethod() == "PATCH") {
            isPatchWithBody = true;

            // Workaround: Poco does not support PATCH with body
            request.httpRequest.setMethod("POST");
        }

        form.prepareSubmit(request.httpRequest);

        if (isPatchWithBody) {
            request.httpRequest.setMethod("PATCH");
        }
    }

    void operator()(PocoHttpRequest &request, std::ostream &os) const {
        if (request.filesHandledForm) {
            return;
        }
        form.write(os);
    }

    Poco::Net::HTMLForm &form;
};

struct Files {
    void operator()(PocoHttpRequest &request) {
        if (files.empty()) {
            return;
        }

        if (!std::holds_alternative<std::unique_ptr<Poco::Net::HTMLForm>>(
                formVar)) {
            return;
        }

        Poco::Net::HTMLForm &form =
            *std::get<std::unique_ptr<Poco::Net::HTMLForm>>(formVar);
        form.prepareSubmit(request.httpRequest);
    }

    void operator()(PocoHttpRequest & /*ununsed*/, std::ostream &os) {
        if (files.empty()) {
            return;
        }

        if (!std::holds_alternative<std::unique_ptr<Poco::Net::HTMLForm>>(
                formVar)) {
            return;
        }

        Poco::Net::HTMLForm &form =
            *std::get<std::unique_ptr<Poco::Net::HTMLForm>>(formVar);
        form.write(os);
    }

    struct File {
        std::string name;
        std::string filename;
    };

    std::vector<File> files;

    Files(std::vector<File> files) : files(std::move(files)) {}
    Files() = default;

    friend class ::PocoHttpRequest;

  private:
    std::variant<Form *, std::unique_ptr<Poco::Net::HTMLForm>> formVar;
};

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
        request.activeOnData = callback;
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
        request.activeOnData = [p,
                                req](std::string_view chunk) -> StreamControl {
            const int status = req->getResponseCode();
            const bool isSse = status >= 200 && status < 300 &&
                               (!req->response.has("Content-Type") ||
                                RequestDetail::isEventStreamContentType(
                                    req->response.get("Content-Type")));
            if (!isSse) {
                req->responseBody.append(chunk);
                return StreamControl::Continue;
            }
            return p->feed(chunk);
        };
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    SseParser::EventCallback callback;
    std::size_t maxBytes;
};

struct SaveToStream {
    explicit SaveToStream(std::ostream &out) : stream(&out) {}

    void operator()(PocoHttpRequest &request) const {
        request.activeOnData = RequestDetail::makeStreamWriter(*stream);
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    std::ostream *stream;
};

struct SaveToFile {
    explicit SaveToFile(std::filesystem::path filePath)
        : path(std::move(filePath)) {}

    void operator()(PocoHttpRequest &request) const {
        request.activeOnData = RequestDetail::makeFileWriter(path);
    }

    void operator()(PocoHttpRequest & /*unused*/,
                    std::ostream & /*unused*/) const {}

    std::filesystem::path path;
};

} // namespace PocoRequestArgs

inline PocoHttpRequest &
PocoHttpRequest::setFilesAndForm(PocoRequestArgs::Files *files,
                                 PocoRequestArgs::Form *form) {
    if (files && !files->files.empty()) {
        files->formVar =
            std::make_unique<Poco::Net::HTMLForm>("multipart/form-data");

        Poco::Net::HTMLForm &pocoForm =
            *std::get<std::unique_ptr<Poco::Net::HTMLForm>>(files->formVar);
        if (form) {
            filesHandledForm = true;
            for (const auto &kv : form->form) {
                pocoForm.set(kv.first, kv.second);
            }
        }
        for (const auto &file : files->files) {
            pocoForm.addPart(file.name,
                             new Poco::Net::FilePartSource(file.filename));
        }
    }

    return *this;
}

#endif // POCOHTTPREQUEST_HPP
