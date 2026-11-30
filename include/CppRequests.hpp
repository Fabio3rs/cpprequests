#pragma once

#include "Response.hpp"

#ifdef PREFER_POCO
#include "PocoHttpRequest.hpp"

using HttpRequest = PocoHttpRequest;

namespace RequestArgs {
using namespace PocoRequestArgs;
} // namespace RequestArgs

#else
#include "CurlHttpRequest.hpp"

using HttpRequest = CurlHttpRequest;

namespace RequestArgs {
using namespace CurlRequestArgs;
} // namespace RequestArgs

#endif
