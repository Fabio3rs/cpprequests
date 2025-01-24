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
#include <ios>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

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

    PocoHttpRequest &
    setHeaders(const std::multimap<std::string, std::string> &headers) {
        for (const auto &header : headers) {
            request.set(header.first, header.second);
        }
        return *this;
    }

    PocoHttpRequest &setHeader(const std::string &key,
                               const std::string &value) {
        request.set(key, value);
        return *this;
    }

    PocoHttpRequest &setTimeout(long seconds) {
        timeout = Poco::Timespan(seconds, 0);

        if (session) {
            session->setTimeout(timeout);
        }
        return *this;
    }

    PocoHttpRequest &setFilesAndForm(PocoRequestArgs::Files *files,
                                     PocoRequestArgs::Form *form);

    template <class Fun, typename... Args>
    auto sendRequest(Fun convertRet, const std::string &method,
                     const std::string &url, Args &&...args)
        -> decltype(convertRet(*this, "responseBody", 0)) {
        responseBody.clear();
        response.clear();
        PocoRequestArgs::Form *form = nullptr;
        PocoRequestArgs::Files *files = nullptr;

        if constexpr (std::tuple_size<std::tuple<Args...>>::value > 0) {
            (
                [&](auto &arg) {
                    using T = std::decay_t<decltype(arg)>;
                    if constexpr (std::is_same_v<T, PocoRequestArgs::Form>) {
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

        Poco::URI uri(url);

        if (!session || (uri.getHost() != session->getHost() ||
                         uri.getPort() != session->getPort())) {
            if (uri.getScheme() == "https") {
                session = std::make_unique<Poco::Net::HTTPSClientSession>();
            } else {
                session = std::make_unique<Poco::Net::HTTPClientSession>();
            }
        }

        session->setTimeout(timeout);

        session->setHost(uri.getHost());
        session->setPort(uri.getPort());

        request.setURI(uri.getPathAndQuery());
        request.setMethod(method);

        setFilesAndForm(files, form);

        (args(*this), ...);

        try {
            std::ostream &os = session->sendRequest(request);

            (args(*this, os), ...);

            response.clear();
            std::istream &is = session->receiveResponse(response);

            responseCode = response.getStatus();

            Poco::StreamCopier::copyToString(is, responseBody);

            return convertRet(*this, responseBody, responseCode);
        } catch (const Poco::Exception &ex) {
            throw std::runtime_error("Poco HTTP error: " + ex.displayText());
        }

        /* unreachable */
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

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto get(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "GET", url, std::forward<Args>(args)...);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto post(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "POST", url,
                           std::forward<Args>(args)...);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto put(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "PUT", url, std::forward<Args>(args)...);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto patch(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "PATCH", url,
                           std::forward<Args>(args)...);
    }

    template <class Fun, typename... Args,
              typename = std::enable_if_t<
                  std::is_invocable_v<Fun, std::string &, int>>>
    auto delete_(Fun convertRet, const std::string &url, Args &&...args) {
        return sendRequest(convertRet, "DELETE", url,
                           std::forward<Args>(args)...);
    }

    std::unique_ptr<Poco::Net::HTTPClientSession> session;
    Poco::Net::HTTPRequest request;
    Poco::Net::HTTPResponse response;
    std::string responseBody;
    Poco::Timespan timeout{0};

    int responseCode = 0;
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

    RawData(const RawData &) = default;
    RawData(RawData &&) = default;
    RawData &operator=(const RawData &) = default;
    RawData &operator=(RawData &&) = default;

    void operator()(PocoHttpRequest &request) const {
        request.setHeader("Content-Length", std::to_string(body.size()));

        if (!contentType.empty()) {
            request.setHeader("Content-Type", contentType);
        }
    }

    void operator()(PocoHttpRequest & /*ununsed*/, std::ostream &os) const {
        os.write(body.data(), static_cast<std::streamsize>(body.size()));
    }

    ContiguousContainer body;
    std::string contentType;
};

struct Form {
    void operator()(PocoHttpRequest &request) const {
        bool isPatchWithBody = false;
        if (request.request.getMethod() == "PATCH") {
            isPatchWithBody = true;

            // Workaround: Poco does not support PATCH with body
            request.request.setMethod("POST");
        }

        form.prepareSubmit(request.request);

        if (isPatchWithBody) {
            request.request.setMethod("PATCH");
        }
    }

    void operator()(PocoHttpRequest & /*ununsed*/, std::ostream &os) const {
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
        form.prepareSubmit(request.request);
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

    long timeout;

#if __cplusplus >= 201703L
    Timeout(std::chrono::seconds timeout) : timeout(timeout.count()) {}
#endif

    Timeout(long timeout) : timeout(timeout) {}
};

struct KeepAlive {
    KeepAlive() = default;

    KeepAlive(long idle, long interval)
        : keepIdle(idle, 0), keepInterval(interval, 0) {}

#if __cplusplus >= 201703L
    KeepAlive(std::chrono::seconds idle, std::chrono::seconds interval)
        : keepIdle(idle.count()), keepInterval(interval.count()) {}
#endif

    void operator()(PocoHttpRequest &request) const {
        // Set Keep-Alive headers
        request.request.set("Connection", "keep-alive");

        if (request.session) {
            request.session->setKeepAlive(true);
        }

        // Note: If you need to configure socket options for keep-alive,
        // it must be done at the socket level:
        if (request.session) {
            auto socket = dynamic_cast<Poco::Net::StreamSocket *>(
                &request.session->socket());
            if (socket) {
                Poco::Net::SocketImpl *impl = socket->impl();
                impl->setOption(IPPROTO_TCP, TCP_KEEPIDLE, keepIdle);
                impl->setOption(IPPROTO_TCP, TCP_KEEPINTVL, keepInterval);
            }
        }
    }

    Poco::Timespan keepIdle{80L,
                            0}; // Default time before sending keep-alive probes
    Poco::Timespan keepInterval{
        60L, 0}; // Default interval between keep-alive probes
};

} // namespace PocoRequestArgs

inline PocoHttpRequest &
PocoHttpRequest::setFilesAndForm(PocoRequestArgs::Files *files,
                                 PocoRequestArgs::Form *form) {
    if (files && form) {
        files->formVar = form;
        form->form.setEncoding("multipart/form-data");
        for (const auto &file : files->files) {
            form->form.addPart(file.name,
                               new Poco::Net::FilePartSource(file.filename));
        }
    } else if (files) {
        files->formVar =
            std::make_unique<Poco::Net::HTMLForm>("multipart/form-data");

        Poco::Net::HTMLForm &pocoForm =
            *std::get<std::unique_ptr<Poco::Net::HTMLForm>>(files->formVar);
        for (const auto &file : files->files) {
            pocoForm.addPart(file.name,
                             new Poco::Net::FilePartSource(file.filename));
        }
    }

    return *this;
}

#endif // POCOHTTPREQUEST_HPP
