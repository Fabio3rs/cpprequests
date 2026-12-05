cmake_minimum_required(VERSION 3.18)
project(CppRequests VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CPPREQUESTS_IS_TOP_LEVEL ON)
else()
    set(CPPREQUESTS_IS_TOP_LEVEL OFF)
endif()

option(CPPREQUESTS_BUILD_TESTS "Enable CppRequests tests" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_ENABLE_SANITIZERS "Enable sanitizers for CppRequests" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_BUILD_EXAMPLES "Build example executable" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_INSTALL "Install CppRequests and its CMake package" ${CPPREQUESTS_IS_TOP_LEVEL})
option(CPPREQUESTS_ENABLE_POCO "Enable optional POCO backend" ON)
option(CPPREQUESTS_ENABLE_JSON "Enable optional nlohmann_json support" ON)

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

set(CPPREQUESTS_HAS_POCO FALSE)
if(CPPREQUESTS_ENABLE_POCO)
    if(NOT TARGET Poco::Crypto OR NOT TARGET Poco::JSON OR
       NOT TARGET Poco::Net OR NOT TARGET Poco::NetSSL)
        find_package(Poco CONFIG COMPONENTS Crypto JSON Net NetSSL)
    endif()
    if(TARGET Poco::Crypto AND TARGET Poco::JSON AND
       TARGET Poco::Net AND TARGET Poco::NetSSL)
        set(CPPREQUESTS_HAS_POCO TRUE)
        # Some Poco packages export C compile features from Poco::JSON.
        if(CPPREQUESTS_IS_TOP_LEVEL)
            enable_language(C)
        endif()
    endif()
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

add_library(CppRequests_lib STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CurlHttpRequest.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/lib.cpp"
)
add_library(cpprequests::cpprequests ALIAS CppRequests_lib)
set_target_properties(CppRequests_lib PROPERTIES EXPORT_NAME cpprequests)

target_compile_features(CppRequests_lib PUBLIC cxx_std_20)
target_include_directories(CppRequests_lib PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_link_libraries(CppRequests_lib PUBLIC CURL::libcurl)
target_compile_options(CppRequests_lib PRIVATE ${CPPREQUESTS_WARN_FLAGS} ${CPPREQUESTS_SAN_COMPILE_FLAGS})
if(CPPREQUESTS_SAN_LINK_FLAGS)
    # A static archive needs the sanitizer runtimes at the final link.
    target_link_options(CppRequests_lib INTERFACE ${CPPREQUESTS_SAN_LINK_FLAGS})
endif()

if(CPPREQUESTS_HAS_POCO)
    target_link_libraries(CppRequests_lib PUBLIC Poco::Crypto Poco::JSON Poco::Net Poco::NetSSL)
    target_compile_definitions(CppRequests_lib PUBLIC CPPREQUESTS_HAS_POCO)
endif()

if(CPPREQUESTS_INSTALL)
    include(CMakePackageConfigHelpers)
    set(cpprequests_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/cpprequests")
    configure_package_config_file(cmake/cpprequestsConfig.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfig.cmake"
        INSTALL_DESTINATION "${cpprequests_package_dir}")
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfigVersion.cmake"
        COMPATIBILITY ExactVersion)
    install(TARGETS CppRequests_lib EXPORT cpprequestsTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    install(EXPORT cpprequestsTargets NAMESPACE cpprequests::
        DESTINATION "${cpprequests_package_dir}")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfig.cmake"
                  "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfigVersion.cmake"
        DESTINATION "${cpprequests_package_dir}")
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
