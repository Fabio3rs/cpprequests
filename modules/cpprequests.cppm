// C++20 named module `cpprequests`: a facade over the existing headers.
//
//   import cpprequests;
//
// Export strategy (the same one libc++ uses for `std`): the headers are
// included in the global module fragment, so every declaration stays attached
// to the global module, and the module purview only re-exports them with
// using-declarations. Consequently:
//   * header and module consumers name the very same entities: a translation
//     unit may `#include "CppRequests.hpp"` while another one does
//     `import cpprequests;` (or both in one TU, includes first) with no ODR
//     violation and no second copy of any symbol;
//   * the HTTP implementation is shared: the non-inline code lives in
//     libcpprequests, and this interface adds no definitions of its own;
//   * templates, deduction guides, concepts, hidden friends and member
//     functions remain the header ones, so overload resolution and CTAD behave
//     exactly as with #include.
//
// The libcurl backend is the default: HttpRequest and RequestArgs refer to
// CurlHttpRequest and CurlRequestArgs, as in CppRequests.hpp without
// PREFER_POCO. PREFER_POCO is a header-only switch; module users import
// `cpprequests.poco` and name PocoHttpRequest/PocoRequestArgs explicitly.
//
// Macros are not exported by modules. Feature checks use the constants in
// cpprequests::config, or `#include "cpprequests_config.hpp"` (macros only).
// libcurl's own API (curl_easy_setopt, CURLOPT_*, CURLE_*) is a C macro/enum
// API: include <curl/curl.h> before importing to use it inside WithCurl.
module;

#ifdef PREFER_POCO
#undef PREFER_POCO
#endif
#include "CppRequests.hpp"
#include "CurlHttpRequest.hpp"
#include "HttpConstants.hpp"
#include "RequestBody.hpp"
#include "Response.hpp"
#include "SseParser.hpp"
#include "cpprequests_config.hpp"

export module cpprequests;

// --- build configuration -----------------------------------------------------
export namespace cpprequests::config {
using cpprequests::config::has_curl;
using cpprequests::config::has_json;
using cpprequests::config::has_poco;
using cpprequests::config::shared_library;
using cpprequests::config::version;
using cpprequests::config::version_major;
using cpprequests::config::version_minor;
using cpprequests::config::version_patch;
} // namespace cpprequests::config

// --- HTTP constants (HttpConstants.hpp) ----------------------------------------
export namespace HttpMethod {
using HttpMethod::CONNECT;
using HttpMethod::DELETE_;
using HttpMethod::GET;
using HttpMethod::HEAD;
using HttpMethod::OPTIONS;
using HttpMethod::PATCH;
using HttpMethod::POST;
using HttpMethod::PUT;
using HttpMethod::TRACE;
} // namespace HttpMethod

export namespace HttpStatus {
using HttpStatus::StatusRange;

using HttpStatus::CLIENT_ERROR_RANGE;
using HttpStatus::INFORMATIONAL_RANGE;
using HttpStatus::REDIRECT_RANGE;
using HttpStatus::SERVER_ERROR_RANGE;
using HttpStatus::SUCCESS_RANGE;

using HttpStatus::ACCEPTED;
using HttpStatus::BAD_GATEWAY;
using HttpStatus::BAD_REQUEST;
using HttpStatus::CONFLICT;
using HttpStatus::CREATED;
using HttpStatus::FORBIDDEN;
using HttpStatus::FOUND;
using HttpStatus::GATEWAY_TIMEOUT;
using HttpStatus::INTERNAL_SERVER_ERROR;
using HttpStatus::MOVED_PERMANENTLY;
using HttpStatus::NO_CONTENT;
using HttpStatus::NOT_FOUND;
using HttpStatus::NOT_MODIFIED;
using HttpStatus::OK;
using HttpStatus::PERMANENT_REDIRECT;
using HttpStatus::SEE_OTHER;
using HttpStatus::SERVICE_UNAVAILABLE;
using HttpStatus::TEMPORARY_REDIRECT;
using HttpStatus::TOO_MANY_REQUESTS;
using HttpStatus::UNAUTHORIZED;
} // namespace HttpStatus

export namespace HttpHeader {
using HttpHeader::ACCEPT;
using HttpHeader::AUTHORIZATION;
using HttpHeader::CONNECTION;
using HttpHeader::CONTENT_LENGTH;
using HttpHeader::CONTENT_TYPE;
using HttpHeader::COOKIE;
using HttpHeader::LOCATION;
using HttpHeader::PROXY_AUTHORIZATION;
using HttpHeader::RETRY_AFTER;
using HttpHeader::SET_COOKIE;
using HttpHeader::TRANSFER_ENCODING;
using HttpHeader::USER_AGENT;
} // namespace HttpHeader

export namespace MediaType {
using MediaType::BINARY;
using MediaType::FORM;
using MediaType::HTML;
using MediaType::JPEG;
using MediaType::JSON;
using MediaType::MULTIPART;
using MediaType::PDF;
using MediaType::PNG;
using MediaType::SSE;
using MediaType::TEXT;
using MediaType::WAV;
using MediaType::XML;
} // namespace MediaType

// --- request bodies, multipart parts and modifiers (RequestBody.hpp) ---------
export namespace RequestBody {
using RequestBody::BodyKind;
using RequestBody::ByteLike;
using RequestBody::Field;
using RequestBody::Fields;
using RequestBody::File;
using RequestBody::Files;
using RequestBody::Memory;
} // namespace RequestBody

export namespace RequestModifiers {
using RequestModifiers::Accept;
using RequestModifiers::BasicAuth; // authentication
using RequestModifiers::BearerAuth;
using RequestModifiers::UserAgent;
} // namespace RequestModifiers

// --- responses, streaming and SSE (Response.hpp, SseParser.hpp) --------------
export {
using ::HttpResponse;
using ::SseEvent;
using ::SseParser;
using ::StreamControl;
using ::TransportErrorCategory;
}

// --- libcurl backend (CurlHttpRequest.hpp) ------------------------------------
export {
using ::classifyCurlCode;
using ::CurlError;
using ::CurlHttpRequest;
using ::CurlSlist;

// libcurl types that appear in the public signatures (CurlError::code(),
// setCurlOption(), WithCurl callbacks). Their constants and functions are C
// macros/enumerators: include <curl/curl.h> to use them.
using ::CURL;
using ::CURLcode;
using ::CURLoption;
using ::curl_off_t;
}

export namespace CurlRequestArgs {
// Bodies and multipart (Multipart/RawData deduction guides come with them).
using CurlRequestArgs::CurlMimeSink;
using CurlRequestArgs::Field;
using CurlRequestArgs::Fields;
using CurlRequestArgs::File;
using CurlRequestArgs::Files;
using CurlRequestArgs::Form;
using CurlRequestArgs::Json;
using CurlRequestArgs::Memory;
using CurlRequestArgs::Multipart;
using CurlRequestArgs::RawData;
// Headers, parameters, cookies and authentication.
using CurlRequestArgs::Accept;
using CurlRequestArgs::BasicAuth;
using CurlRequestArgs::BearerAuth;
using CurlRequestArgs::Cookies;
using CurlRequestArgs::Headers;
using CurlRequestArgs::Params;
using CurlRequestArgs::UserAgent;
// Timeouts and cancellation.
using CurlRequestArgs::ConnectTimeout;
using CurlRequestArgs::IdleTimeout;
using CurlRequestArgs::KeepAlive;
using CurlRequestArgs::LowSpeedTimeout;
using CurlRequestArgs::StopToken;
using CurlRequestArgs::Timeout;
// Transport, TLS and redirects.
using CurlRequestArgs::CaInfo;
using CurlRequestArgs::Cert;
using CurlRequestArgs::FollowRedirects;
using CurlRequestArgs::Key;
using CurlRequestArgs::Proxy;
using CurlRequestArgs::VerifySsl;
using CurlRequestArgs::WithCurl;
// Response handling, streaming callbacks and SSE.
using CurlRequestArgs::MaxResponseSize;
using CurlRequestArgs::OnData;
using CurlRequestArgs::OnHeaders;
using CurlRequestArgs::OnSse;
using CurlRequestArgs::ResponseJson;
using CurlRequestArgs::SaveToFile;
using CurlRequestArgs::SaveToStream;
} // namespace CurlRequestArgs

// --- default backend aliases (CppRequests.hpp without PREFER_POCO) -----------
export {
using ::HttpRequest;
}

// RequestArgs is a using-directive for CurlRequestArgs in the header. A
// using-directive cannot be exported, so every name is re-declared here; both
// spellings denote the same entities.
//
// GCC 14 mishandles an exported using-declaration that brings a class template
// into a namespace other than its own, so there the three class templates are
// provided as alias templates of the CurlRequestArgs ones instead (still the
// same types). See README, "C++ modules", for the GCC 14 notes.
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ < 15
#define CPPREQUESTS_MODULE_GCC14_ALIASES 1
#endif

export namespace RequestArgs {
using CurlRequestArgs::Accept;
using CurlRequestArgs::BasicAuth;
using CurlRequestArgs::BearerAuth;
using CurlRequestArgs::CaInfo;
using CurlRequestArgs::Cert;
using CurlRequestArgs::ConnectTimeout;
using CurlRequestArgs::Cookies;
using CurlRequestArgs::CurlMimeSink;
using CurlRequestArgs::Field;
using CurlRequestArgs::Fields;
using CurlRequestArgs::File;
using CurlRequestArgs::Files;
using CurlRequestArgs::FollowRedirects;
using CurlRequestArgs::Form;
using CurlRequestArgs::Headers;
using CurlRequestArgs::IdleTimeout;
using CurlRequestArgs::Json;
using CurlRequestArgs::KeepAlive;
using CurlRequestArgs::Key;
using CurlRequestArgs::LowSpeedTimeout;
using CurlRequestArgs::MaxResponseSize;
using CurlRequestArgs::Memory;
using CurlRequestArgs::OnData;
using CurlRequestArgs::OnHeaders;
using CurlRequestArgs::OnSse;
using CurlRequestArgs::Params;
using CurlRequestArgs::Proxy;
using CurlRequestArgs::ResponseJson;
using CurlRequestArgs::SaveToFile;
using CurlRequestArgs::SaveToStream;
using CurlRequestArgs::StopToken;
using CurlRequestArgs::Timeout;
using CurlRequestArgs::UserAgent;
using CurlRequestArgs::VerifySsl;
#ifndef CPPREQUESTS_MODULE_GCC14_ALIASES
using CurlRequestArgs::Multipart;
using CurlRequestArgs::RawData;
using CurlRequestArgs::WithCurl;
#else
template <class... Parts>
using Multipart = CurlRequestArgs::Multipart<Parts...>;
template <class ContiguousContainer = std::vector<std::uint8_t>>
using RawData = CurlRequestArgs::RawData<ContiguousContainer>;
template <class Fn> using WithCurl = CurlRequestArgs::WithCurl<Fn>;
#endif
} // namespace RequestArgs

// --- nlohmann/json (only when the installed variant has it) ------------------
// HttpResponse::json(), CurlHttpRequest::getResponseJson() and
// Json(const nlohmann::json&) use nlohmann::json; it is re-exported so that
// importers can name it without including <nlohmann/json.hpp>.
// nlohmann/json 3.11+ declares json inside a versioned inline namespace; the
// using-declaration is placed in that same namespace.
#ifdef CPPREQUEST_ENABLE_NLOHMANN_JSON
#if defined(NLOHMANN_JSON_NAMESPACE_BEGIN) && defined(NLOHMANN_JSON_NAMESPACE)
export NLOHMANN_JSON_NAMESPACE_BEGIN
using NLOHMANN_JSON_NAMESPACE::json;
using NLOHMANN_JSON_NAMESPACE::ordered_json;
NLOHMANN_JSON_NAMESPACE_END
#else
export namespace nlohmann {
using nlohmann::json;
using nlohmann::ordered_json;
} // namespace nlohmann
#endif
#endif
