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
