// Header-based translation unit of the mixed_tus program.
#include "CppRequests.hpp"

#include "SseParser.hpp"

const void *header_tu_ok_address() { return &HttpStatus::OK; }
const void *header_tu_json_type_address() { return &MediaType::JSON; }

HttpResponse header_tu_make_response() {
    HttpResponse response;
    response.status = HttpStatus::CREATED;
    response.rawHeaders.emplace_back("Retry-After", "7");
    response.headers["Retry-After"] = "7";
    return response;
}

int header_tu_feed(SseParser &parser, std::string_view chunk) {
    return parser.feed(chunk) == StreamControl::Continue ? 0 : 1;
}

int header_tu_request_status(CurlHttpRequest &client, const std::string &url) {
    return client.request(HttpMethod::GET, url, RequestArgs::Timeout{5L}).status;
}
