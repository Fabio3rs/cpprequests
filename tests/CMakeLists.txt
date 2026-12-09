set(CPPREQUESTS_TEST_SOURCES
    test.cpp
    test_sse_and_core.cpp
)

if(NLOHMANN_JSON_AVAILABLE)
    list(APPEND CPPREQUESTS_TEST_SOURCES
        test_CurlHttpRequest.cpp
        test_stabilization.cpp
    )
endif()

if(CPPREQUESTS_HAS_POCO AND NLOHMANN_JSON_AVAILABLE)
    list(APPEND CPPREQUESTS_TEST_SOURCES test_PocoHttpRequest.cpp)
endif()

add_executable(CppRequests_tests ${CPPREQUESTS_TEST_SOURCES})
target_compile_definitions(CppRequests_tests PRIVATE CURSOURCEDIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(CppRequests_tests PRIVATE CppRequests_lib GTest::GTest GTest::Main)
target_compile_options(CppRequests_tests PRIVATE ${CPPREQUESTS_WARN_FLAGS} ${CPPREQUESTS_SAN_COMPILE_FLAGS})
target_link_options(CppRequests_tests PRIVATE ${CPPREQUESTS_SAN_LINK_FLAGS})

gtest_discover_tests(CppRequests_tests
    DISCOVERY_MODE PRE_TEST
)

# In-tree C++ module consumers (the same sources as the external consumer
# project in consumers/modules, linked to the build-tree targets).
if(CPPREQUESTS_BUILD_MODULES AND NOT CPPREQUESTS_MODULES_GCC14_JSON_ICE)
    set(CPPREQUESTS_CONSUMERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/consumers")

    add_executable(CppRequests_module_import_only "${CPPREQUESTS_CONSUMERS_DIR}/modules/import_only.cpp")
    target_include_directories(CppRequests_module_import_only PRIVATE "${CPPREQUESTS_CONSUMERS_DIR}/common")
    target_compile_definitions(CppRequests_module_import_only PRIVATE
        CONSUMER_USES_MODULES CONSUMER_HAS_JSON=$<BOOL:${NLOHMANN_JSON_AVAILABLE}>)
    target_link_libraries(CppRequests_module_import_only PRIVATE cpprequests::modules)
    add_test(NAME modules.import_only COMMAND CppRequests_module_import_only)

    add_executable(CppRequests_module_mixed_tus
        "${CPPREQUESTS_CONSUMERS_DIR}/modules/mixed_header_tu.cpp"
        "${CPPREQUESTS_CONSUMERS_DIR}/modules/mixed_module_tu.cpp")
    target_include_directories(CppRequests_module_mixed_tus PRIVATE "${CPPREQUESTS_CONSUMERS_DIR}/common")
    target_compile_definitions(CppRequests_module_mixed_tus PRIVATE CONSUMER_USES_MODULES)
    target_link_libraries(CppRequests_module_mixed_tus PRIVATE cpprequests::modules)
    add_test(NAME modules.mixed_translation_units COMMAND CppRequests_module_mixed_tus)
    set_tests_properties(modules.import_only modules.mixed_translation_units PROPERTIES
        ENVIRONMENT "CPPREQUESTS_TEST_URL=http://127.0.0.1:5000/get")

    if(NOT (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15))
        add_executable(CppRequests_module_same_tu "${CPPREQUESTS_CONSUMERS_DIR}/modules/same_tu.cpp")
        target_link_libraries(CppRequests_module_same_tu PRIVATE cpprequests::modules)
        add_test(NAME modules.headers_and_import_same_tu COMMAND CppRequests_module_same_tu)
    endif()

    if(TARGET cpprequests::modules_poco)
        add_executable(CppRequests_module_poco "${CPPREQUESTS_CONSUMERS_DIR}/modules/poco_module.cpp")
        target_link_libraries(CppRequests_module_poco PRIVATE cpprequests::modules_poco)
        add_test(NAME modules.poco COMMAND CppRequests_module_poco)
        set_tests_properties(modules.poco PROPERTIES
            ENVIRONMENT "CPPREQUESTS_TEST_URL=http://127.0.0.1:5000/get")
    endif()

    # The project's policy level (CMake 3.18) leaves module scanning off for
    # ordinary targets; importers must opt in.
    foreach(module_test IN ITEMS CppRequests_module_import_only CppRequests_module_mixed_tus
                                 CppRequests_module_same_tu CppRequests_module_poco)
        if(TARGET ${module_test})
            set_target_properties(${module_test} PROPERTIES CXX_SCAN_FOR_MODULES ON)
        endif()
    endforeach()
endif()
