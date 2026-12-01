#pragma once
#ifndef REQUESTBODY_HPP
#define REQUESTBODY_HPP

#include "HttpConstants.hpp"
#include <array>
#include <cctype>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace RequestBody {

template <class T>
concept ByteLike = std::same_as<std::remove_cv_t<T>, char> ||
                   std::same_as<std::remove_cv_t<T>, unsigned char> ||
                   std::same_as<std::remove_cv_t<T>, std::uint8_t> ||
                   std::same_as<std::remove_cv_t<T>, std::byte>;

enum class BodyKind {
    None,
    Json,
    RawData,
    Form,
    Multipart,
};

struct Field {
    std::string name;
    std::string value;

    template <class Sink> void operator()(Sink &sink) const {
        sink.addField(name, value);
    }
};

struct Fields {
    std::vector<Field> fields;

    template <class Sink> void operator()(Sink &sink) const {
        for (const auto &field : fields) {
            field(sink);
        }
    }
};

struct File {
    std::string name;
    std::filesystem::path path;
    std::string filename{};
    std::string contentType{};

    template <class Sink> void operator()(Sink &sink) const {
        sink.addFile(*this);
    }
};

struct Files {
    std::vector<File> files;

    template <class Sink> void operator()(Sink &sink) const {
        for (const auto &file : files) {
            file(sink);
        }
    }
};

struct Memory {
    std::string name;
    std::vector<std::uint8_t> data;
    std::string filename{};
    std::string contentType{};

    template <class Sink> void operator()(Sink &sink) const {
        sink.addMemory(*this);
    }

    template <class Range>
        requires std::ranges::contiguous_range<Range> &&
                 ByteLike<std::ranges::range_value_t<Range>>
    static Memory from(std::string partName, const Range &bytes,
                       std::string partFilename = {},
                       std::string partContentType = {}) {
        const auto *ptr =
            reinterpret_cast<const std::uint8_t *>(std::ranges::data(bytes));
        const std::size_t len = std::ranges::size(bytes);
        return Memory{std::move(partName),
                      std::vector<std::uint8_t>(ptr, ptr + len),
                      std::move(partFilename), std::move(partContentType)};
    }
};

} // namespace RequestBody

namespace RequestDetail {
inline bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

inline bool isFramingHeader(std::string_view key) {
    return equalsIgnoreCase(key, HttpHeader::CONTENT_TYPE) ||
           equalsIgnoreCase(key, HttpHeader::CONTENT_LENGTH) ||
           equalsIgnoreCase(key, HttpHeader::TRANSFER_ENCODING);
}

inline void validateMultipartMetadata(std::string_view value,
                                      std::string_view label,
                                      bool allowEmpty = false) {
    if (!allowEmpty && value.empty()) {
        throw std::invalid_argument(std::string(label) + " cannot be empty");
    }
    for (char ch : value) {
        if (ch == '\r' || ch == '\n' || ch == '\0' || ch == '"' || ch == '\\') {
            throw std::invalid_argument(std::string(label) +
                                        " contains invalid characters");
        }
    }
}

inline void
validateFramingHeaders(RequestBody::BodyKind bodyKind,
                       const std::vector<std::string> &userFramingHeaders,
                       bool rawDataHasContentType = false) {
    if (bodyKind == RequestBody::BodyKind::None || userFramingHeaders.empty()) {
        return;
    }
    for (const auto &header : userFramingHeaders) {
        if (equalsIgnoreCase(header, HttpHeader::CONTENT_LENGTH) ||
            equalsIgnoreCase(header, HttpHeader::TRANSFER_ENCODING)) {
            throw std::logic_error("Conflicting framing header '" + header +
                                   "' with request body");
        }
        if (equalsIgnoreCase(header, HttpHeader::CONTENT_TYPE) &&
            (bodyKind != RequestBody::BodyKind::RawData ||
             rawDataHasContentType)) {
            throw std::logic_error(
                "Conflicting Content-Type header with request body");
        }
    }
}

inline void validateMultipartMethod(std::string_view method) {
    if (!equalsIgnoreCase(method, HttpMethod::POST) &&
        !equalsIgnoreCase(method, HttpMethod::PUT) &&
        !equalsIgnoreCase(method, HttpMethod::PATCH)) {
        throw std::logic_error(
            "Multipart body is only supported with POST, PUT, and PATCH");
    }
}

template <class ContiguousContainer = std::vector<std::uint8_t>>
    requires std::ranges::contiguous_range<ContiguousContainer> &&
             RequestBody::ByteLike<
                 std::ranges::range_value_t<ContiguousContainer>>
struct RawDataBase {
    RawDataBase() = default;
    RawDataBase(const ContiguousContainer &bodyIn,
                std::string_view contentTypeIn = "")
        : body(bodyIn), contentType(contentTypeIn) {}
    RawDataBase(ContiguousContainer &&bodyIn,
                std::string_view contentTypeIn = "")
        : body(std::move(bodyIn)), contentType(contentTypeIn) {}

    template <RequestBody::ByteLike T, std::size_t N>
    RawDataBase(const T (&arr)[N], std::string_view contentTypeIn = "")
        // Exclude a single trailing '\0' from C string literals, preserving
        // any embedded NUL bytes.
        : body(reinterpret_cast<
                   const typename ContiguousContainer::value_type *>(arr),
               reinterpret_cast<
                   const typename ContiguousContainer::value_type *>(arr) +
                   N -
                   (std::is_same_v<std::remove_cv_t<T>, char> && N > 0 &&
                            arr[N - 1] == '\0'
                        ? 1
                        : 0)),
          contentType(contentTypeIn) {}

    template <RequestBody::ByteLike T, std::size_t Extent>
        requires(!std::convertible_to<std::span<T, Extent>,
                                      ContiguousContainer>)
    RawDataBase(std::span<T, Extent> span, std::string_view contentTypeIn = "")
        : body(reinterpret_cast<const typename ContiguousContainer::value_type
                                    *>(span.data()),
               reinterpret_cast<const typename ContiguousContainer::value_type
                                    *>(span.data()) +
                   span.size()),
          contentType(contentTypeIn) {}

    template <RequestBody::ByteLike T, std::size_t N>
        requires(!std::convertible_to<const std::array<T, N> &,
                                      ContiguousContainer>)
    RawDataBase(const std::array<T, N> &arr,
                std::string_view contentTypeIn = "")
        : body(
              reinterpret_cast<
                  const typename ContiguousContainer::value_type *>(arr.data()),
              reinterpret_cast<const typename ContiguousContainer::value_type
                                   *>(arr.data()) +
                  arr.size()),
          contentType(contentTypeIn) {}

    RawDataBase(const RawDataBase &) = default;
    RawDataBase(RawDataBase &&) = default;
    RawDataBase &operator=(const RawDataBase &) = default;
    RawDataBase &operator=(RawDataBase &&) = default;

    template <class TargetSize> TargetSize checkedByteSize() const {
        const std::size_t bytes =
            body.size() * sizeof(typename ContiguousContainer::value_type);
        if (bytes >
            static_cast<std::size_t>(std::numeric_limits<TargetSize>::max())) {
            throw std::overflow_error("RawData payload exceeds backend limit");
        }
        return static_cast<TargetSize>(bytes);
    }

    ContiguousContainer body;
    std::string contentType;
};

inline bool isHeaderTokenChar(unsigned char c) {
    if (std::isalnum(c)) {
        return true;
    }
    switch (c) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

inline void validateHeaderName(std::string_view name) {
    if (name.empty()) {
        throw std::invalid_argument("Header name cannot be empty");
    }
    for (char ch : name) {
        if (!isHeaderTokenChar(static_cast<unsigned char>(ch))) {
            throw std::invalid_argument(
                "Invalid character in HTTP header name: '" + std::string(name) +
                "'");
        }
    }
}

inline void validateHeaderValue(std::string_view value) {
    for (char ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '\r' || c == '\n' || c == '\0' || (c < 0x20 && c != '\t') ||
            c == 0x7F) {
            throw std::invalid_argument(
                "Invalid control character in HTTP header value");
        }
    }
}

inline void
setHeaderInList(std::vector<std::pair<std::string, std::string>> &list,
                const std::string &key, const std::string &value) {
    for (auto &kv : list) {
        if (equalsIgnoreCase(kv.first, key)) {
            kv.second = value;
            return;
        }
    }
    list.emplace_back(key, value);
}

inline bool containsIgnoreCase(std::string_view haystack,
                               std::string_view needle) {
    if (needle.empty() || haystack.size() < needle.size()) {
        return false;
    }
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        if (equalsIgnoreCase(haystack.substr(i, needle.size()), needle)) {
            return true;
        }
    }
    return false;
}

inline bool isSensitiveHeader(std::string_view name) {
    return equalsIgnoreCase(name, HttpHeader::AUTHORIZATION) ||
           equalsIgnoreCase(name, HttpHeader::PROXY_AUTHORIZATION) ||
           equalsIgnoreCase(name, HttpHeader::COOKIE) ||
           equalsIgnoreCase(name, "X-Api-Key") ||
           equalsIgnoreCase(name, "Api-Key") ||
           equalsIgnoreCase(name, "X-Auth-Token") ||
           equalsIgnoreCase(name, "X-Session-Token") ||
           equalsIgnoreCase(name, "OpenAI-Organization") ||
           equalsIgnoreCase(name, "OpenAI-Project") ||
           containsIgnoreCase(name, "api-key") ||
           containsIgnoreCase(name, "auth") ||
           containsIgnoreCase(name, "token") ||
           containsIgnoreCase(name, "secret") ||
           containsIgnoreCase(name, "cookie");
}

inline std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char &ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

struct ParsedOrigin {
    std::string scheme;
    std::string host;
    int port{0};

    bool operator==(const ParsedOrigin &other) const = default;
};

struct RedirectDecision {
    std::string nextMethod;
    bool suppressBody{false};
    bool stripSensitiveHeaders{false};
};

inline RedirectDecision
evaluateRedirectPolicy(int status, std::string_view currentMethod, bool hadBody,
                       const ParsedOrigin &fromOrigin,
                       const ParsedOrigin &toOrigin, bool allowCrossOrigin,
                       bool allowDowngrade) {
    if (!allowDowngrade && fromOrigin.scheme == "https" &&
        toOrigin.scheme == "http") {
        throw std::runtime_error(
            "Redirect downgrade from HTTPS to HTTP blocked");
    }
    const bool crossedOrigin = !(fromOrigin == toOrigin);
    if (crossedOrigin && !allowCrossOrigin) {
        throw std::runtime_error(
            "Cross-origin redirect blocked by default policy");
    }
    RedirectDecision decision;
    decision.nextMethod = std::string(currentMethod);
    decision.stripSensitiveHeaders = crossedOrigin;
    if (status == HttpStatus::SEE_OTHER ||
        ((status == HttpStatus::MOVED_PERMANENTLY ||
          status == HttpStatus::FOUND) &&
         currentMethod == HttpMethod::POST)) {
        if (currentMethod != HttpMethod::HEAD) {
            decision.nextMethod = std::string(HttpMethod::GET);
        }
        decision.suppressBody = true;
    } else if (crossedOrigin && hadBody) {
        throw std::runtime_error(
            "Cross-origin redirect with request body blocked");
    }
    return decision;
}

inline bool isRedirectStatus(int status) {
    return status == HttpStatus::MOVED_PERMANENTLY ||
           status == HttpStatus::FOUND || status == HttpStatus::SEE_OTHER ||
           status == HttpStatus::TEMPORARY_REDIRECT ||
           status == HttpStatus::PERMANENT_REDIRECT;
}

inline std::string base64Encode(std::string_view input) {
    static constexpr char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((input.size() + 2) / 3) * 4);
    for (std::size_t i = 0; i < input.size(); i += 3) {
        const std::uint32_t b0 = static_cast<unsigned char>(input[i]);
        const bool has1 = (i + 1) < input.size();
        const bool has2 = (i + 2) < input.size();
        const std::uint32_t b1 =
            has1 ? static_cast<unsigned char>(input[i + 1]) : 0U;
        const std::uint32_t b2 =
            has2 ? static_cast<unsigned char>(input[i + 2]) : 0U;
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(table[(triple >> 18) & 0x3F]);
        out.push_back(table[(triple >> 12) & 0x3F]);
        out.push_back(has1 ? table[(triple >> 6) & 0x3F] : '=');
        out.push_back(has2 ? table[triple & 0x3F] : '=');
    }
    return out;
}

template <class... Parts> struct MultipartBase {
    std::tuple<Parts...> parts;

    explicit MultipartBase(Parts... p) : parts(std::move(p)...) {}

    template <class Sink> void applyToSink(Sink &sink) const {
        std::apply([&](const auto &...part) { (part(sink), ...); }, parts);
    }
};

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

class UrlEncodedFormSink {
  public:
    void addField(const std::string &name, const std::string &value) {
        if (!first_) {
            oss_ << '&';
        }
        first_ = false;
        oss_ << urlEncode(name) << '=' << urlEncode(value);
    }

    std::string str() const { return oss_.str(); }

  private:
    std::ostringstream oss_;
    bool first_{true};
};
} // namespace RequestDetail

namespace RequestModifiers {

struct BearerAuth {
    std::string token;

    template <class RequestT> void operator()(RequestT &request) const {
        request.setHeader(std::string(HttpHeader::AUTHORIZATION),
                          "Bearer " + token);
    }
};

struct BasicAuth {
    std::string username;
    std::string password;

    template <class RequestT> void operator()(RequestT &request) const {
        request.setHeader(
            std::string(HttpHeader::AUTHORIZATION),
            "Basic " + RequestDetail::base64Encode(username + ":" + password));
    }
};

struct Accept {
    std::string mediaType;

    explicit Accept(std::string_view type) : mediaType(type) {}

    template <class RequestT> void operator()(RequestT &request) const {
        request.setHeader(std::string(HttpHeader::ACCEPT), mediaType);
    }
};

struct UserAgent {
    std::string value;

    explicit UserAgent(std::string_view ua) : value(ua) {}

    template <class RequestT> void operator()(RequestT &request) const {
        request.setHeader(std::string(HttpHeader::USER_AGENT), value);
    }
};

} // namespace RequestModifiers

#endif // REQUESTBODY_HPP
