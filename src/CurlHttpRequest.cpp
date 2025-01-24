#include "CurlHttpRequest.hpp"
#include <sstream>
#include <stdexcept>

CurlHttpRequest::CurlHttpRequest() {
    curl = curl_easy_init();
    if (!curl) {
        throw std::runtime_error("Failed to initialize cURL");
    }
    setVerifySsl(true); // Enable SSL verification by default
}

CurlHttpRequest::~CurlHttpRequest() {
    if (headers) {
        curl_slist_free_all(headers);
    }
    if (mime) {
        curl_mime_free(mime);
    }
    if (curl) {
        curl_easy_cleanup(curl);
    }
}

std::map<std::string, std::string> CurlHttpRequest::getResponseHeaders() const {
    return responseHeaders;
}

CurlHttpRequest &CurlHttpRequest::setHeader(const std::string &key,
                                            const std::string &value) {
    std::string header = key + ": " + value;
    this->headers = curl_slist_append(this->headers, header.c_str());

    return *this;
}

CurlHttpRequest &CurlHttpRequest::setTimeout(long timeout) {
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout);

    return *this;
}

CurlHttpRequest &CurlHttpRequest::setVerifySsl(bool verify) {
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, verify ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, verify ? 2L : 0L);

    return *this;
}

const std::string &CurlHttpRequest::sendCustomRequest(
    const std::string &method, const std::string &url, const std::string &body,
    const std::string &contentType) {
    responseBody.clear();
    responseHeaders.clear();
    responseCode = 0;

    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, this->headers);

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBody);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, headerCallback);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &responseHeaders);

    if (!body.empty()) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, body.size());
        if (!contentType.empty()) {
            setHeader("Content-Type", contentType);
        }
    }

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        throw std::runtime_error("cURL error: " +
                                 std::string(curl_easy_strerror(res)));
    }

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &responseCode);
    return responseBody;
}

size_t CurlHttpRequest::writeCallback(char *buffer, size_t size, size_t nmemb,
                                      void *userdata) {
    std::string *response = static_cast<std::string *>(userdata);
    response->append(buffer, size * nmemb);
    return size * nmemb;
}

size_t CurlHttpRequest::headerCallback(char *buffer, size_t size, size_t nmemb,
                                       void *userdata) {
    std::map<std::string, std::string> *headers =
        static_cast<std::map<std::string, std::string> *>(userdata);
    std::string line(buffer, size * nmemb);
    size_t pos = line.find(':');
    if (pos != std::string::npos) {
        std::string key = line.substr(0, pos);
        std::string value = line.substr(pos + 1);
        value.erase(value.find_last_not_of(" \r\n") + 1);
        (*headers)[key] = value;
    }
    return size * nmemb;
}

std::string CurlHttpRequest::buildQueryString(
    const std::map<std::string, std::string> &params) const {
    std::ostringstream oss;
    for (auto it = params.begin(); it != params.end(); ++it) {
        if (it != params.begin()) {
            oss << "&";
        }
        oss << it->first << "=" << it->second;
    }
    return oss.str();
}
