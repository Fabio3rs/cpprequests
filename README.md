# C++ HTTP Request Library

A C++ HTTP client library providing both Poco and cURL implementations for making various types of HTTP requests. Supports JSON handling, form data, file uploads, custom headers, and timeouts.
Inspired by [requests](https://docs.python-requests.org/en/master/) library in Python.

## Features

- **Multiple Backends**: Choose between Poco or cURL implementations
- **HTTP Methods**: GET, POST, PUT, PATCH, DELETE
- **Data Formats**:
  - JSON payloads
  - Form data
  - Raw data
  - File uploads (multipart/form-data)
- **Custom Headers**
- **Timeout Configuration**
- **Response Handling**:
  - Status code checking
  - JSON response parsing

## Installation

1. **Dependencies**:
   - Poco Libraries (Net and Foundation)
   - cURL library
   - nlohmann/json for JSON handling
   - Google Test (for tests)

2. **Include in your project**:
   - Add the header files (`PocoHttpRequest.hpp`, `CurlHttpRequest.hpp`) to your include path
   - Link with required libraries (PocoNet, PocoFoundation, curl)

## Usage Examples

### GET Request
```cpp
PocoHttpRequest request;  // or CurlHttpRequest
request.get("http://localhost:5000/get");
auto response = request.getResponseJson();
```

### POST with JSON
```cpp
nlohmann::json data = {{"key", "value"}};
request.post("http://localhost:5000/post", PocoRequestArgs::Json(data));
```

### PUT with Raw Data
```cpp
request.put("http://localhost:5000/put",
            PocoRequestArgs::RawData{"raw content", "text/plain"});
```

### File Upload
```cpp
PocoRequestArgs::Files::File file = {"filename.txt", "/path/to/file.txt"};
request.post("http://localhost:5000/upload", PocoRequestArgs::Files{{file}});
```

### Custom Headers
```cpp
request.get(
    "http://localhost:5000/get",
    PocoRequestArgs::Headers{{{"X-Custom-Header", "header-value"}}}
);
```

### Timeout Configuration
```cpp
request.setTimeout(5);  // 5 seconds
```

## Running Tests

1. **Prerequisites**:
   - Test server running on `localhost:5000`
   - Install Python dependencies for test server:
     ```bash
     pip install flask
     ```

2. **Start test server**:
   ```bash
   python testserver.py
   ```

3. **Build and run tests**:
   ```bash
   mkdir build && cd build
   cmake .. && make
   ctest --output-on-failure
   ```

## Test Server Endpoints

The test server should implement these endpoints:
- `GET /get`
- `POST /post`
- `PUT /put`
- `PATCH /patch`
- `DELETE /delete`
- `POST /upload` (for file uploads)
- `GET /timeout_test` (delayed response)

## Error Handling

The library throws `std::runtime_error` for network errors and timeouts. Always wrap calls in try-catch blocks:

```cpp
try {
    request.get("http://example.com");
} catch (const std::exception& e) {
    // Handle error
}
```
