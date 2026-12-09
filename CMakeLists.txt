cmake_minimum_required(VERSION 3.18)
project(CppRequests
    VERSION 0.1.0
    DESCRIPTION "Modern C++20 HTTP client library (libcurl and optional POCO backends)"
    HOMEPAGE_URL "https://github.com/Fabio3rs/cpprequests"
    LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CPPREQUESTS_IS_TOP_LEVEL ON)
else()
    set(CPPREQUESTS_IS_TOP_LEVEL OFF)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# A parent project's BUILD_SHARED_LIBS does not silently turn the dependency
# into a shared library: only a top-level build follows it.
set(CPPREQUESTS_SHARED_DEFAULT OFF)
if(CPPREQUESTS_IS_TOP_LEVEL AND BUILD_SHARED_LIBS)
    set(CPPREQUESTS_SHARED_DEFAULT ON)
endif()

option(CPPREQUESTS_BUILD_TESTS "Enable CppRequests tests" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_ENABLE_SANITIZERS "Enable sanitizers for CppRequests" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_BUILD_EXAMPLES "Build example executable" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_ENABLE_POCO "Enable optional POCO backend" ON)
option(CPPREQUESTS_ENABLE_JSON "Enable optional nlohmann_json support" ON)
option(CPPREQUESTS_BUILD_SHARED "Build libcpprequests as a shared library (static by default)"
    ${CPPREQUESTS_SHARED_DEFAULT})
option(CPPREQUESTS_INSTALL "Generate install rules, CMake/pkg-config metadata and CPack configuration"
    ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_BUILD_MODULES "Build the C++20 named modules (requires CMake 3.28+, Ninja, GCC 14+ or Clang 16+)" OFF)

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

# CURLOPT_PROTOCOLS_STR and CURLOPT_REDIR_PROTOCOLS_STR require curl 7.85.
set(CPPREQUESTS_MINIMUM_CURL_VERSION 7.85)
find_package(CURL ${CPPREQUESTS_MINIMUM_CURL_VERSION} REQUIRED)

# Optional dependencies are used through their imported targets. A parent
# project that already provides them (add_subdirectory, FetchContent) is
# not searched again.
set(CPPREQUESTS_POCO_TARGETS Poco::Crypto Poco::JSON Poco::Net Poco::NetSSL)
set(CPPREQUESTS_HAS_POCO FALSE)
if(CPPREQUESTS_ENABLE_POCO)
    set(_cpprequests_poco_complete TRUE)
    foreach(_target IN LISTS CPPREQUESTS_POCO_TARGETS)
        if(NOT TARGET ${_target})
            set(_cpprequests_poco_complete FALSE)
        endif()
    endforeach()
    if(NOT _cpprequests_poco_complete)
        find_package(Poco CONFIG COMPONENTS Crypto JSON Net NetSSL)
        set(_cpprequests_poco_complete TRUE)
        foreach(_target IN LISTS CPPREQUESTS_POCO_TARGETS)
            if(NOT TARGET ${_target})
                set(_cpprequests_poco_complete FALSE)
            endif()
        endforeach()
    endif()
    set(CPPREQUESTS_HAS_POCO ${_cpprequests_poco_complete})
    unset(_cpprequests_poco_complete)
    unset(_target)
endif()

set(NLOHMANN_JSON_AVAILABLE FALSE)
if(CPPREQUESTS_ENABLE_JSON)
    if(NOT TARGET nlohmann_json::nlohmann_json)
        find_package(nlohmann_json CONFIG)
    endif()
    if(TARGET nlohmann_json::nlohmann_json)
        set(NLOHMANN_JSON_AVAILABLE TRUE)
    endif()
endif()

if(CPPREQUESTS_BUILD_SHARED)
    set(CPPREQUESTS_LIBRARY_TYPE SHARED)
    set(CPPREQUESTS_CONFIG_SHARED 1)
else()
    set(CPPREQUESTS_LIBRARY_TYPE STATIC)
    set(CPPREQUESTS_CONFIG_SHARED 0)
endif()

# Feature header describing exactly this build (see cmake/cpprequests_config.hpp.in).
set(CPPREQUESTS_CONFIG_HAS_POCO ${CPPREQUESTS_HAS_POCO})
set(CPPREQUESTS_CONFIG_HAS_NLOHMANN_JSON ${NLOHMANN_JSON_AVAILABLE})
set(CPPREQUESTS_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/include")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cpprequests_config.hpp.in"
    "${CPPREQUESTS_GENERATED_INCLUDE_DIR}/cpprequests/cpprequests_config.hpp"
    @ONLY)

include(GNUInstallDirs)

# The target keeps its historical name (CppRequests_lib) for projects that
# reference it directly; it is exported, aliased and installed as
# cpprequests::cpprequests / libcpprequests.
add_library(CppRequests_lib ${CPPREQUESTS_LIBRARY_TYPE}
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CurlHttpRequest.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/lib.cpp"
)
add_library(cpprequests::cpprequests ALIAS CppRequests_lib)

set_target_properties(CppRequests_lib PROPERTIES
    OUTPUT_NAME cpprequests
    EXPORT_NAME cpprequests
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
)
# Position-independent code lets the static archive be linked into shared
# objects. An explicit CMAKE_POSITION_INDEPENDENT_CODE still wins.
if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
    set_target_properties(CppRequests_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
if(CPPREQUESTS_BUILD_SHARED AND WIN32)
    set_target_properties(CppRequests_lib PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

target_compile_features(CppRequests_lib PUBLIC cxx_std_20)
target_include_directories(CppRequests_lib PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CPPREQUESTS_GENERATED_INCLUDE_DIR}/cpprequests>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/cpprequests>"
)
target_link_libraries(CppRequests_lib PUBLIC CURL::libcurl)
target_compile_options(CppRequests_lib PRIVATE ${CPPREQUESTS_WARN_FLAGS} ${CPPREQUESTS_SAN_COMPILE_FLAGS})
# The sanitizer runtimes must be linked into whatever links an instrumented
# libcpprequests (for a static archive, the final executable), so the flags
# propagate to in-tree consumers. BUILD_INTERFACE keeps them out of the
# installed package.
if(CPPREQUESTS_SAN_LINK_FLAGS)
    target_link_options(CppRequests_lib PUBLIC
        "$<BUILD_INTERFACE:${CPPREQUESTS_SAN_LINK_FLAGS}>")
endif()

# The compiled sources only use libcurl: POCO is a usage requirement of the
# header-only PocoHttpRequest backend, so a shared libcpprequests does not
# depend on the POCO libraries itself.
if(CPPREQUESTS_HAS_POCO)
    target_link_libraries(CppRequests_lib INTERFACE ${CPPREQUESTS_POCO_TARGETS})
    target_compile_definitions(CppRequests_lib INTERFACE CPPREQUESTS_HAS_POCO)
endif()

if(NLOHMANN_JSON_AVAILABLE)
    target_link_libraries(CppRequests_lib PUBLIC nlohmann_json::nlohmann_json)
    target_compile_definitions(CppRequests_lib PUBLIC CPPREQUEST_ENABLE_NLOHMANN_JSON)
endif()

if(CPPREQUESTS_BUILD_MODULES)
    include(CppRequestsModules)
endif()

if(CPPREQUESTS_BUILD_EXAMPLES)
    add_executable(CppRequests "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
    target_link_libraries(CppRequests PRIVATE CppRequests_lib)
    target_compile_options(CppRequests PRIVATE ${CPPREQUESTS_WARN_FLAGS} ${CPPREQUESTS_SAN_COMPILE_FLAGS})
    target_link_options(CppRequests PRIVATE ${CPPREQUESTS_SAN_LINK_FLAGS})
endif()

if(CPPREQUESTS_INSTALL)
    include(CppRequestsInstall)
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
