#pragma once
#ifndef REQUESTBODY_HPP
#define REQUESTBODY_HPP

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
    return equalsIgnoreCase(key, "Content-Type") ||
           equalsIgnoreCase(key, "Content-Length") ||
           equalsIgnoreCase(key, "Transfer-Encoding");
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
        if (equalsIgnoreCase(header, "Content-Length") ||
            equalsIgnoreCase(header, "Transfer-Encoding")) {
            throw std::logic_error("Conflicting framing header '" + header +
                                   "' with request body");
        }
        if (equalsIgnoreCase(header, "Content-Type") &&
            (bodyKind != RequestBody::BodyKind::RawData ||
             rawDataHasContentType)) {
            throw std::logic_error(
                "Conflicting Content-Type header with request body");
        }
    }
}

inline void validateMultipartMethod(std::string_view method) {
    if (!equalsIgnoreCase(method, "POST") && !equalsIgnoreCase(method, "PUT") &&
        !equalsIgnoreCase(method, "PATCH")) {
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
                const std::string &contentTypeIn = "")
        : body(bodyIn), contentType(contentTypeIn) {}
    RawDataBase(ContiguousContainer &&bodyIn, std::string contentTypeIn = "")
        : body(std::move(bodyIn)), contentType(std::move(contentTypeIn)) {}

    template <RequestBody::ByteLike T, std::size_t N>
    RawDataBase(const T (&arr)[N], std::string contentTypeIn = "")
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
          contentType(std::move(contentTypeIn)) {}

    template <RequestBody::ByteLike T, std::size_t Extent>
        requires(!std::convertible_to<std::span<T, Extent>,
                                      ContiguousContainer>)
    RawDataBase(std::span<T, Extent> span, std::string contentTypeIn = "")
        : body(reinterpret_cast<const typename ContiguousContainer::value_type
                                    *>(span.data()),
               reinterpret_cast<const typename ContiguousContainer::value_type
                                    *>(span.data()) +
                   span.size()),
          contentType(std::move(contentTypeIn)) {}

    template <RequestBody::ByteLike T, std::size_t N>
        requires(!std::convertible_to<const std::array<T, N> &,
                                      ContiguousContainer>)
    RawDataBase(const std::array<T, N> &arr, std::string contentTypeIn = "")
        : body(
              reinterpret_cast<
                  const typename ContiguousContainer::value_type *>(arr.data()),
              reinterpret_cast<const typename ContiguousContainer::value_type
                                   *>(arr.data()) +
                  arr.size()),
          contentType(std::move(contentTypeIn)) {}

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
    return equalsIgnoreCase(name, "Authorization") ||
           equalsIgnoreCase(name, "Proxy-Authorization") ||
           equalsIgnoreCase(name, "Cookie") ||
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

struct ParsedOrigin {
    std::string scheme;
    std::string host;
    int port{0};

    bool operator==(const ParsedOrigin &other) const = default;
};

inline std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char &ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

inline ParsedOrigin parseOrigin(std::string_view url) {
    const std::size_t schemeEnd = url.find("://");
    if (schemeEnd == std::string_view::npos) {
        throw std::invalid_argument("Invalid URL (missing scheme): " +
                                    std::string(url));
    }
    std::string scheme = toLowerAscii(url.substr(0, schemeEnd));
    if (scheme != "http" && scheme != "https") {
        throw std::invalid_argument("Unsupported URI scheme: " + scheme);
    }
    const std::size_t authStart = schemeEnd + 3;
    const std::size_t authEnd = url.find_first_of("/?#", authStart);
    std::string_view authority =
        authEnd == std::string_view::npos
            ? url.substr(authStart)
            : url.substr(authStart, authEnd - authStart);

    // Strip userinfo if present
    const std::size_t atPos = authority.rfind('@');
    if (atPos != std::string_view::npos) {
        authority = authority.substr(atPos + 1);
    }

    std::string host;
    int port = (scheme == "https") ? 443 : 80;

    if (!authority.empty() && authority.front() == '[') {
        const std::size_t closeBracket = authority.find(']');
        if (closeBracket == std::string_view::npos) {
            throw std::invalid_argument("Invalid IPv6 host in URL");
        }
        host = toLowerAscii(authority.substr(0, closeBracket + 1));
        if (closeBracket + 1 < authority.size() &&
            authority[closeBracket + 1] == ':') {
            port = std::stoi(std::string(authority.substr(closeBracket + 2)));
        }
    } else {
        const std::size_t colonPos = authority.rfind(':');
        if (colonPos != std::string_view::npos) {
            host = toLowerAscii(authority.substr(0, colonPos));
            port = std::stoi(std::string(authority.substr(colonPos + 1)));
        } else {
            host = toLowerAscii(authority);
        }
    }

    return ParsedOrigin{std::move(scheme), std::move(host), port};
}

inline std::string resolveRedirectUrl(std::string_view baseUrl,
                                      std::string_view location) {
    if (location.find("://") != std::string_view::npos) {
        return std::string(location);
    }
    const std::size_t schemeEnd = baseUrl.find("://");
    const std::size_t authStart = schemeEnd + 3;
    const std::size_t pathStart = baseUrl.find_first_of("/?#", authStart);
    const std::string_view originPart = pathStart == std::string_view::npos
                                            ? baseUrl
                                            : baseUrl.substr(0, pathStart);
    if (location.rfind("//", 0) == 0) {
        return std::string(baseUrl.substr(0, schemeEnd + 1)) +
               std::string(location);
    }
    if (!location.empty() && location.front() == '/') {
        return std::string(originPart) + std::string(location);
    }
    std::string basePath = pathStart == std::string_view::npos
                               ? "/"
                               : std::string(baseUrl.substr(pathStart));
    const std::size_t queryPos = basePath.find_first_of("?#");
    if (queryPos != std::string::npos) {
        basePath.resize(queryPos);
    }
    const std::size_t lastSlash = basePath.rfind('/');
    if (lastSlash != std::string::npos) {
        basePath.resize(lastSlash + 1);
    } else {
        basePath = "/";
    }
    return std::string(originPart) + basePath + std::string(location);
}

inline bool isRedirectStatus(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 ||
           status == 308;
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

#endif // REQUESTBODY_HPP
