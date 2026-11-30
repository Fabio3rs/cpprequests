# C++ HTTP Request Library

A C++ HTTP client library providing both Poco and cURL implementations for making various types of HTTP requests. Supports JSON handling, form data, file uploads, custom headers, and timeouts.
Inspired by [requests](https://docs.python-requests.org/en/master/) library in Python.

***Note**: This library is a work in progress and may not be suitable for production use.*
***Note**: The API is subject to change.*

## Contributions

Contributions are welcome! If you have suggestions for improvements or new features, feel free to open an issue or submit a pull request. Please ensure that your code adheres to the project's coding standards and includes appropriate tests.
I am adding new features and improvements as I find time, but I would appreciate any help in making this library more useful.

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
   - Poco Libraries (Foundation, Net, NetSSL, JSON)
   - cURL library
   - nlohmann/json for JSON handling
   - Google Test (for tests)

2. **Include in your project**:
   - Add the `include` directory to your include path and include `CppRequests.hpp` (uses cURL by default; define `PREFER_POCO` to use the Poco backend)
   - Link with required libraries (`curl`, or `PocoJSON`, `PocoNetSSL`, `PocoNet`, `PocoFoundation` when using Poco)

## Usage Examples

### GET Request
```cpp
#include "CppRequests.hpp"

HttpRequest request;
request.get("http://127.0.0.1:5000/get");
auto response = request.getResponseJson();
```

### POST with JSON
```cpp
nlohmann::json data = {{"key", "value"}};
request.post("http://127.0.0.1:5000/post", RequestArgs::Json(data));
```

### PUT with Raw Data
```cpp
request.put("http://127.0.0.1:5000/put",
            RequestArgs::RawData{"raw content", "text/plain"});
```

### File Upload
```cpp
RequestArgs::Files::File file = {"filename.txt", "/path/to/file.txt"};
request.post("http://127.0.0.1:5000/upload", RequestArgs::Files{{file}});
```

### Custom Headers
```cpp
request.get(
    "http://127.0.0.1:5000/get",
    RequestArgs::Headers{{{"X-Custom-Header", "header-value"}}}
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
