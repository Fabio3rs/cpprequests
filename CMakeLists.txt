cmake_minimum_required(VERSION 3.18)
project(CppRequests C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CPPREQUESTS_IS_TOP_LEVEL ON)
else()
    set(CPPREQUESTS_IS_TOP_LEVEL OFF)
endif()

option(CPPREQUESTS_BUILD_TESTS "Enable CppRequests tests" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_ENABLE_SANITIZERS "Enable sanitizers for CppRequests" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_BUILD_EXAMPLES "Build example executable" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_ENABLE_POCO "Enable optional POCO backend" ON)
option(CPPREQUESTS_ENABLE_JSON "Enable optional nlohmann_json support" ON)

# Backward-compatible aliases if legacy cache variables are passed explicitly.
if(DEFINED ENABLE_TESTS)
    set(CPPREQUESTS_BUILD_TESTS "${ENABLE_TESTS}")
endif()
if(DEFINED ENABLE_SANITIZERS)
    set(CPPREQUESTS_ENABLE_SANITIZERS "${ENABLE_SANITIZERS}")
endif()

set(CPPREQUESTS_WARN_FLAGS "")
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(CPPREQUESTS_WARN_FLAGS -Wall -Werror -Wextra -Wformat-security -Wconversion -Wsign-conversion)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(CPPREQUESTS_WARN_FLAGS /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(CPPREQUESTS_WARN_FLAGS -Wall -Werror -Wextra -Wformat-security -Wconversion -Wsign-conversion)
endif()

set(CPPREQUESTS_SAN_COMPILE_FLAGS "")
set(CPPREQUESTS_SAN_LINK_FLAGS "")
if(CPPREQUESTS_ENABLE_SANITIZERS AND NOT MSVC)
    set(CPPREQUESTS_SAN_COMPILE_FLAGS
        -fno-omit-frame-pointer -fsanitize=address,undefined -g)
    set(CPPREQUESTS_SAN_LINK_FLAGS
        -fno-omit-frame-pointer -fsanitize=address,undefined -g)
endif()

find_package(CURL REQUIRED)

set(CPPREQUESTS_HAS_POCO FALSE)
if(CPPREQUESTS_ENABLE_POCO)
    find_package(Poco COMPONENTS Crypto JSON Net NetSSL)
    if(Poco_FOUND)
        set(CPPREQUESTS_HAS_POCO TRUE)
    endif()
endif()

set(NLOHMANN_JSON_AVAILABLE FALSE)
if(CPPREQUESTS_ENABLE_JSON)
    find_package(nlohmann_json)
    if(nlohmann_json_FOUND)
        set(NLOHMANN_JSON_AVAILABLE TRUE)
    endif()
endif()

add_library(CppRequests_lib STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CurlHttpRequest.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/lib.cpp"
)
add_library(cpprequests::cpprequests ALIAS CppRequests_lib)

target_compile_features(CppRequests_lib PUBLIC cxx_std_20)
target_include_directories(CppRequests_lib PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_link_libraries(CppRequests_lib PUBLIC CURL::libcurl)
target_compile_options(CppRequests_lib PRIVATE ${CPPREQUESTS_WARN_FLAGS} ${CPPREQUESTS_SAN_COMPILE_FLAGS})
target_link_options(CppRequests_lib PRIVATE ${CPPREQUESTS_SAN_LINK_FLAGS})

if(CPPREQUESTS_HAS_POCO)
    target_link_libraries(CppRequests_lib PUBLIC ${Poco_LIBRARIES})
    target_compile_definitions(CppRequests_lib PUBLIC CPPREQUESTS_HAS_POCO)
endif()

if(NLOHMANN_JSON_AVAILABLE)
    target_link_libraries(CppRequests_lib PUBLIC nlohmann_json::nlohmann_json)
    target_compile_definitions(CppRequests_lib PUBLIC CPPREQUEST_ENABLE_NLOHMANN_JSON)
endif()

if(CPPREQUESTS_BUILD_EXAMPLES)
    add_executable(CppRequests "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
    target_link_libraries(CppRequests PRIVATE CppRequests_lib)
    target_compile_options(CppRequests PRIVATE ${CPPREQUESTS_WARN_FLAGS} ${CPPREQUESTS_SAN_COMPILE_FLAGS})
    target_link_options(CppRequests PRIVATE ${CPPREQUESTS_SAN_LINK_FLAGS})
endif()

if(CPPREQUESTS_BUILD_TESTS)
    include(CTest)
    enable_testing()
    find_package(GTest)
    if(GTest_FOUND)
        include(GoogleTest)
        add_subdirectory(tests)
    endif()
endif()
