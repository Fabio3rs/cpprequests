#pragma once

#include "Response.hpp"

#ifdef PREFER_POCO
#ifndef CPPREQUESTS_HAS_POCO
#error "PREFER_POCO requires cpprequests built with the POCO backend"
#else
#include "PocoHttpRequest.hpp"

using HttpRequest = PocoHttpRequest;

namespace RequestArgs {
using namespace PocoRequestArgs;
} // namespace RequestArgs
#endif

#else
#include "CurlHttpRequest.hpp"

using HttpRequest = CurlHttpRequest;

namespace RequestArgs {
using namespace CurlRequestArgs;
} // namespace RequestArgs

#endif
