cmake_minimum_required(VERSION 3.12)
project(CppRequests C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_C_EXTENSIONS ON)

option(ENABLE_TESTS "Enable tests" ON)
option(ENABLE_SANITIZERS "Enable sanitizers" ON)

if (${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
    message(STATUS "Setting G++ flags")
    add_compile_options(-Wall -Werror -Wextra -Wformat-security -Wconversion -Wsign-conversion  -Wno-gnu -Wno-gnu-statement-expression)
elseif(${CMAKE_CXX_COMPILER_ID} STREQUAL "MSVC")
    message(STATUS "Setting MSVC flags")
    add_compile_options(/W4 /WX)
elseif(${CMAKE_CXX_COMPILER_ID} STREQUAL "Clang")
    message(STATUS "Setting Clang flags")
    add_compile_options(-Werror -Weverything -Wno-covered-switch-default -Wno-disabled-macro-expansion -Wno-c++98-compat -Wno-c++98-compat-pedantic -Wno-padded -Wno-global-constructors -Wno-exit-time-destructors -Wno-weak-vtables -Wno-documentation -Wno-documentation-unknown-command)
endif()

if(ENABLE_TESTS)
    include(CTest)
    enable_testing()
    find_package(GTest)

    if(GTest_FOUND)
        include(GoogleTest)
    endif()
endif()

find_library(CURL_LIBRARY curl)
find_package(Poco COMPONENTS Crypto JSON Redis Net NetSSL)

# Try to find nlohmann_json package first (for system installations)
find_package(nlohmann_json QUIET)

if(nlohmann_json_FOUND)
    message(STATUS "Found nlohmann_json package")
    add_definitions(-DCPPREQUEST_ENABLE_NLOHMANN_JSON)
    set(NLOHMANN_JSON_AVAILABLE TRUE)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/include/nlohmann/json.hpp")
    # Fallback: if include/nlohmann/json.hpp exists locally, enable it
    message(STATUS "Found local nlohmann/json.hpp")
    add_definitions(-DCPPREQUEST_ENABLE_NLOHMANN_JSON)
    set(NLOHMANN_JSON_AVAILABLE TRUE)
else()
    message(STATUS "nlohmann_json not found - JSON functionality will be disabled")
    set(NLOHMANN_JSON_AVAILABLE FALSE)
endif()

if(ENABLE_SANITIZERS)
    add_compile_options(-fno-omit-frame-pointer -fsanitize=address -fsanitize=alignment -fsanitize=bool -fsanitize=bounds -fsanitize=enum -fsanitize=float-cast-overflow -fsanitize=float-divide-by-zero -fsanitize=integer-divide-by-zero -fsanitize=leak -fsanitize=nonnull-attribute -fsanitize=pointer-compare -fsanitize=pointer-overflow -fsanitize=pointer-subtract -fsanitize=return -fsanitize=returns-nonnull-attribute -fsanitize=shift -fsanitize=signed-integer-overflow -fsanitize=undefined -fsanitize=unreachable -fsanitize=vla-bound -fsanitize=vptr -g)
    add_link_options(-fno-omit-frame-pointer -fsanitize=address -fsanitize=alignment -fsanitize=bool -fsanitize=bounds -fsanitize=enum -fsanitize=float-cast-overflow -fsanitize=float-divide-by-zero -fsanitize=integer-divide-by-zero -fsanitize=leak -fsanitize=nonnull-attribute -fsanitize=pointer-compare -fsanitize=pointer-overflow -fsanitize=pointer-subtract -fsanitize=return -fsanitize=returns-nonnull-attribute -fsanitize=shift -fsanitize=signed-integer-overflow -fsanitize=undefined -fsanitize=unreachable -fsanitize=vla-bound -fsanitize=vptr -g)

    if(${CMAKE_CXX_COMPILER_ID} STREQUAL "Clang")
        message(STATUS "Setting Clang sanitize flags")
        add_compile_options(-fsanitize=implicit-conversion -fsanitize=unsigned-integer-overflow)
        add_link_options(-fsanitize=implicit-conversion -fsanitize=unsigned-integer-overflow)
    endif()
endif()

# Add include directory
include_directories(include)

# Function to filter out excluded files
function(filter_out excluded output)
    set(result "")
    foreach(file ${${output}})
        if(NOT "${file}" IN_LIST ${excluded})
            list(APPEND result ${file})
        endif()
    endforeach()
    set(${output} "${result}" PARENT_SCOPE)
endfunction()

# Add source files
file(GLOB_RECURSE SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

# Exclude specific files
set(EXCLUDE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
filter_out(EXCLUDE_FILES SOURCES)

message(STATUS "Sources: ${SOURCES}")

add_library(CppRequests_lib STATIC ${SOURCES})

# Link optional nlohmann_json to the library if available
if(nlohmann_json_FOUND)
    target_link_libraries(CppRequests_lib PRIVATE nlohmann_json::nlohmann_json)
endif()

# Add executable
add_executable(CppRequests "src/main.cpp")

# Link libraries including optional nlohmann_json
set(LINK_LIBRARIES CppRequests_lib ${CURL_LIBRARY} ${Poco_LIBRARIES})
if(nlohmann_json_FOUND)
    list(APPEND LINK_LIBRARIES nlohmann_json::nlohmann_json)
endif()

target_link_libraries(CppRequests ${LINK_LIBRARIES})

if(ENABLE_TESTS)
    add_subdirectory(tests)
endif()
