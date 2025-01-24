file(GLOB_RECURSE TEST_SOURCES "*.cpp")

add_executable(CppRequests_tests ${TEST_SOURCES})
target_compile_definitions(CppRequests_tests PRIVATE -DCURSOURCEDIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(CppRequests_tests CppRequests_lib GTest::GTest GTest::Main ${CURL_LIBRARY} ${Poco_LIBRARIES})
gtest_discover_tests(CppRequests_tests)
