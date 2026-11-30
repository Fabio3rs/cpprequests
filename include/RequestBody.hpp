#pragma once
#ifndef REQUESTBODY_HPP
#define REQUESTBODY_HPP

#include <cctype>
#include <concepts>
#include <filesystem>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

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
    std::map<std::string, std::string> fields;

    template <class Sink> void operator()(Sink &sink) const {
        for (const auto &[name, value] : fields) {
            sink.addField(name, value);
        }
    }
};

struct File {
    std::string name;
    std::filesystem::path path;

    template <class Sink> void operator()(Sink &sink) const {
        sink.addFile(name, path);
    }
};

struct Files {
    std::vector<File> files;

    template <class Sink> void operator()(Sink &sink) const {
        for (const auto &file : files) {
            sink.addFile(file.name, file.path);
        }
    }
};

namespace RequestDetail {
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
