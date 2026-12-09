# External consumer of an installed cpprequests through find_package().
# Configure with -DCMAKE_PREFIX_PATH=<prefix>; optional EXPECT_* variables
# assert that the package metadata matches the installed variant.
cmake_minimum_required(VERSION 3.18)
project(cpprequests_find_package_consumer LANGUAGES CXX)
# Poco::JSON (Ubuntu's POCO 1.11 config) declares the C feature
# c_variadic_macros; CMake < 3.22 then refuses to generate a C++-only project
# ("Cannot use features from non-enabled language C").
if(CMAKE_VERSION VERSION_LESS 3.22)
    enable_language(C)
endif()

find_package(cpprequests 0.1 CONFIG REQUIRED)

foreach(feature IN ITEMS POCO JSON SHARED MODULES)
    if(DEFINED EXPECT_${feature})
        set(actual ${cpprequests_HAS_${feature}})
        if(feature STREQUAL "SHARED")
            set(actual ${cpprequests_SHARED})
        endif()
        if((EXPECT_${feature} AND NOT actual) OR (NOT EXPECT_${feature} AND actual))
            message(FATAL_ERROR "cpprequests ${feature}: expected ${EXPECT_${feature}}, package says '${actual}'")
        endif()
    endif()
endforeach()

get_target_property(type cpprequests::cpprequests TYPE)
message(STATUS "cpprequests ${cpprequests_VERSION}: ${type}, poco=${cpprequests_HAS_POCO}, "
    "json=${cpprequests_HAS_JSON}, modules=${cpprequests_HAS_MODULES}")
if(cpprequests_SHARED AND NOT type STREQUAL "SHARED_LIBRARY")
    message(FATAL_ERROR "cpprequests_SHARED is set but the target is ${type}")
endif()

add_executable(consumer main.cpp)
target_include_directories(consumer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../common")
target_link_libraries(consumer PRIVATE cpprequests::cpprequests)
target_compile_definitions(consumer PRIVATE
    EXPECT_POCO=$<BOOL:${cpprequests_HAS_POCO}>
    EXPECT_JSON=$<BOOL:${cpprequests_HAS_JSON}>
    EXPECT_SHARED=$<BOOL:${cpprequests_SHARED}>)

enable_testing()
add_test(NAME find_package.consumer COMMAND consumer)

if(cpprequests_HAS_POCO AND NOT CONSUMER_SKIP_POCO)
    add_executable(consumer_poco main.cpp)
    target_include_directories(consumer_poco PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../common")
    target_link_libraries(consumer_poco PRIVATE cpprequests::cpprequests)
    target_compile_definitions(consumer_poco PRIVATE PREFER_POCO
        EXPECT_POCO=1 EXPECT_JSON=$<BOOL:${cpprequests_HAS_JSON}>
        EXPECT_SHARED=$<BOOL:${cpprequests_SHARED}>)
    add_test(NAME find_package.consumer_poco COMMAND consumer_poco)
endif()
