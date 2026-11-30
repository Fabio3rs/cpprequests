#pragma once
#ifndef REQUESTBODY_HPP
#define REQUESTBODY_HPP

#include <cctype>
#include <concepts>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace RequestBody {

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
        if (ch == '\r' || ch == '\n' || ch == '\0' || ch == '"' ||
            ch == '\\') {
            throw std::invalid_argument(std::string(label) +
                                        " contains invalid characters");
        }
    }
}

inline void validateFramingHeaders(
    RequestBody::BodyKind bodyKind,
    const std::vector<std::string> &userFramingHeaders) {
    if (bodyKind == RequestBody::BodyKind::None ||
        userFramingHeaders.empty()) {
        return;
    }
    for (const auto &header : userFramingHeaders) {
        if (equalsIgnoreCase(header, "Content-Length") ||
            equalsIgnoreCase(header, "Transfer-Encoding")) {
            throw std::logic_error("Conflicting framing header '" + header +
                                   "' with request body");
        }
        if (equalsIgnoreCase(header, "Content-Type") &&
            bodyKind != RequestBody::BodyKind::RawData) {
            throw std::logic_error(
                "Conflicting Content-Type header with request body");
        }
    }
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
