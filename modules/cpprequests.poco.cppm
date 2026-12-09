// C++20 named module `cpprequests.poco`: the optional POCO backend.
//
//   import cpprequests.poco;   // also makes `cpprequests` available
//
// Only built and installed when cpprequests was configured with POCO.
// It follows the strategy of `cpprequests` (headers in the global module
// fragment, using-declarations in the purview) and re-exports `cpprequests`
// for the shared types (HttpResponse, SseEvent, HttpStatus, RequestBody, ...).
//
// It deliberately exports no HttpRequest/RequestArgs aliases: those names
// belong to `cpprequests` (libcurl, the default backend), so both modules can
// be imported together without conflicting declarations. Name the backend
// explicitly: PocoHttpRequest and PocoRequestArgs. Conventional consumers keep
// PREFER_POCO + CppRequests.hpp, which is unaffected by modules.
module;

#include "PocoHttpRequest.hpp"
#include "cpprequests_config.hpp"

#if !CPPREQUESTS_CONFIG_HAS_POCO
#error "cpprequests was configured without the POCO backend"
#endif

export module cpprequests.poco;

export import cpprequests;

export {
using ::PocoHttpRequest;
}

export namespace PocoRequestArgs {
// Bodies and multipart (Multipart/RawData deduction guides come with them).
using PocoRequestArgs::Field;
using PocoRequestArgs::Fields;
using PocoRequestArgs::File;
using PocoRequestArgs::Files;
using PocoRequestArgs::Form;
using PocoRequestArgs::Json;
using PocoRequestArgs::Memory;
using PocoRequestArgs::Multipart;
using PocoRequestArgs::PocoMultipartSink;
using PocoRequestArgs::RawData;
// Headers and authentication.
using PocoRequestArgs::Accept;
using PocoRequestArgs::BasicAuth;
using PocoRequestArgs::BearerAuth;
using PocoRequestArgs::Headers;
using PocoRequestArgs::UserAgent;
// Timeouts.
using PocoRequestArgs::ConnectTimeout;
using PocoRequestArgs::KeepAlive;
using PocoRequestArgs::Timeout;
// Transport and redirects.
using PocoRequestArgs::FollowRedirects;
using PocoRequestArgs::Proxy;
// Response handling, streaming callbacks and SSE.
using PocoRequestArgs::MaxResponseSize;
using PocoRequestArgs::OnData;
using PocoRequestArgs::OnHeaders;
using PocoRequestArgs::OnSse;
using PocoRequestArgs::ResponseJson;
using PocoRequestArgs::ResponsePocoJson;
using PocoRequestArgs::SaveToFile;
using PocoRequestArgs::SaveToStream;
} // namespace PocoRequestArgs
