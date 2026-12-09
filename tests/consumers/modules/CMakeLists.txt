# External consumer of the installed C++ modules through find_package().
#   cmake -G Ninja -DCMAKE_PREFIX_PATH=<prefix> -DCMAKE_CXX_COMPILER=<gcc14+/clang16+>
cmake_minimum_required(VERSION 3.28)
project(cpprequests_module_consumer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(cpprequests 0.1 CONFIG REQUIRED COMPONENTS modules OPTIONAL_COMPONENTS modules_poco)

set(common "${CMAKE_CURRENT_SOURCE_DIR}/../common")
enable_testing()

# 1. Only `import cpprequests;`.
add_executable(import_only import_only.cpp)
target_include_directories(import_only PRIVATE "${common}")
target_compile_definitions(import_only PRIVATE CONSUMER_USES_MODULES
    CONSUMER_HAS_JSON=$<BOOL:${cpprequests_HAS_JSON}>)
target_link_libraries(import_only PRIVATE cpprequests::modules)
add_test(NAME modules.import_only COMMAND import_only)

# 2. One translation unit includes the headers, another imports the module;
#    objects cross the boundary and entity addresses must match.
add_executable(mixed_tus mixed_header_tu.cpp mixed_module_tu.cpp)
target_include_directories(mixed_tus PRIVATE "${common}")
target_compile_definitions(mixed_tus PRIVATE CONSUMER_USES_MODULES)
target_link_libraries(mixed_tus PRIVATE cpprequests::modules)
add_test(NAME modules.mixed_translation_units COMMAND mixed_tus)

# 3. Headers and `import` in the same translation unit (includes first).
#    GCC 14 cannot merge an imported global module fragment with the same
#    headers (README, "C++ modules"), so this one needs Clang or GCC 15+.
if(NOT (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15))
    add_executable(same_tu same_tu.cpp)
    target_link_libraries(same_tu PRIVATE cpprequests::modules)
    add_test(NAME modules.headers_and_import_same_tu COMMAND same_tu)
endif()

# 4. The POCO backend module, imported together with `cpprequests`.
if(TARGET cpprequests::modules_poco AND NOT CONSUMER_SKIP_POCO)
    add_executable(poco_module poco_module.cpp)
    target_link_libraries(poco_module PRIVATE cpprequests::modules_poco)
    add_test(NAME modules.poco COMMAND poco_module)
endif()
