#pragma once

#if __has_include("cpprequests_config.hpp")
#include "cpprequests_config.hpp"
#endif

#include <string_view>

namespace HttpMethod {

inline constexpr std::string_view GET = "GET";
inline constexpr std::string_view POST = "POST";
inline constexpr std::string_view PUT = "PUT";
inline constexpr std::string_view PATCH = "PATCH";
inline constexpr std::string_view DELETE_ = "DELETE";
inline constexpr std::string_view HEAD = "HEAD";
inline constexpr std::string_view OPTIONS = "OPTIONS";
inline constexpr std::string_view TRACE = "TRACE";
inline constexpr std::string_view CONNECT = "CONNECT";

} // namespace HttpMethod

namespace HttpStatus {

struct StatusRange {
    int first;
    int last;

    [[nodiscard]] constexpr bool contains(int status) const noexcept {
        return status >= first && status <= last;
    }

    constexpr bool operator()(int status) const noexcept {
        return contains(status);
    }

    friend constexpr bool operator==(int status, StatusRange range) noexcept {
        return range.contains(status);
    }
};

inline constexpr StatusRange INFORMATIONAL_RANGE{100, 199};
inline constexpr StatusRange SUCCESS_RANGE{200, 299};
inline constexpr StatusRange REDIRECT_RANGE{300, 399};
inline constexpr StatusRange CLIENT_ERROR_RANGE{400, 499};
inline constexpr StatusRange SERVER_ERROR_RANGE{500, 599};

inline constexpr int OK = 200;
inline constexpr int CREATED = 201;
inline constexpr int ACCEPTED = 202;
inline constexpr int NO_CONTENT = 204;

inline constexpr int MOVED_PERMANENTLY = 301;
inline constexpr int FOUND = 302;
inline constexpr int SEE_OTHER = 303;
inline constexpr int NOT_MODIFIED = 304;
inline constexpr int TEMPORARY_REDIRECT = 307;
inline constexpr int PERMANENT_REDIRECT = 308;

inline constexpr int BAD_REQUEST = 400;
inline constexpr int UNAUTHORIZED = 401;
inline constexpr int FORBIDDEN = 403;
inline constexpr int NOT_FOUND = 404;
inline constexpr int CONFLICT = 409;
inline constexpr int TOO_MANY_REQUESTS = 429;

inline constexpr int INTERNAL_SERVER_ERROR = 500;
inline constexpr int BAD_GATEWAY = 502;
inline constexpr int SERVICE_UNAVAILABLE = 503;
inline constexpr int GATEWAY_TIMEOUT = 504;

} // namespace HttpStatus

namespace HttpHeader {

inline constexpr std::string_view AUTHORIZATION = "Authorization";
inline constexpr std::string_view PROXY_AUTHORIZATION = "Proxy-Authorization";
inline constexpr std::string_view CONTENT_TYPE = "Content-Type";
inline constexpr std::string_view CONTENT_LENGTH = "Content-Length";
inline constexpr std::string_view ACCEPT = "Accept";
inline constexpr std::string_view USER_AGENT = "User-Agent";
inline constexpr std::string_view RETRY_AFTER = "Retry-After";
inline constexpr std::string_view LOCATION = "Location";
inline constexpr std::string_view COOKIE = "Cookie";
inline constexpr std::string_view SET_COOKIE = "Set-Cookie";
inline constexpr std::string_view TRANSFER_ENCODING = "Transfer-Encoding";
inline constexpr std::string_view CONNECTION = "Connection";

} // namespace HttpHeader

namespace MediaType {

inline constexpr std::string_view JSON = "application/json";
inline constexpr std::string_view XML = "application/xml";
inline constexpr std::string_view BINARY = "application/octet-stream";
inline constexpr std::string_view FORM = "application/x-www-form-urlencoded";
inline constexpr std::string_view MULTIPART = "multipart/form-data";
inline constexpr std::string_view SSE = "text/event-stream";
inline constexpr std::string_view TEXT = "text/plain";
inline constexpr std::string_view HTML = "text/html";
inline constexpr std::string_view PDF = "application/pdf";
inline constexpr std::string_view PNG = "image/png";
inline constexpr std::string_view JPEG = "image/jpeg";
inline constexpr std::string_view WAV = "audio/wav";

} // namespace MediaType
