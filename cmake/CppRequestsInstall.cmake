# Install rules, CMake package metadata, pkg-config files and CPack.
#
# Layout (relative to CMAKE_INSTALL_PREFIX, GNUInstallDirs):
#   include/cpprequests/*.hpp                public headers + cpprequests_config.hpp
#   lib/libcpprequests.{a,so}                the library
#   lib/cmake/cpprequests/                   find_package(cpprequests) files
#   lib/pkgconfig/cpprequests[-poco].pc      pkg-config metadata
#   lib/cpprequests.modules.json             module discovery manifest (modules)
#   share/cpprequests/modules/*.cppm         module interface sources (modules)
#   share/doc/cpprequests/                   LICENSE, README.md
include_guard(GLOBAL)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(CPPREQUESTS_ENABLE_SANITIZERS AND NOT MSVC)
    message(WARNING
        "cpprequests: CPPREQUESTS_ENABLE_SANITIZERS is ON; installed binaries are "
        "instrumented and CPack packaging is disabled. Configure with "
        "-DCPPREQUESTS_ENABLE_SANITIZERS=OFF (or the 'release' preset) for distribution.")
endif()

set(CPPREQUESTS_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/cpprequests"
    CACHE STRING "Install directory of the cpprequests CMake package files")
set(CPPREQUESTS_PKGCONFIG_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
    CACHE STRING "Install directory of the cpprequests pkg-config files")
set(CPPREQUESTS_HEADER_INSTALL_DIR "${CMAKE_INSTALL_INCLUDEDIR}/cpprequests")
set(CPPREQUESTS_DOC_INSTALL_DIR "${CMAKE_INSTALL_DATADIR}/doc/cpprequests")

install(TARGETS CppRequests_lib
    EXPORT cpprequestsTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT development
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
        NAMELINK_COMPONENT development
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)

set(CPPREQUESTS_PUBLIC_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/CppRequests.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/CurlHttpRequest.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/HttpConstants.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/RequestBody.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/Response.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/SseParser.hpp"
    "${CPPREQUESTS_GENERATED_INCLUDE_DIR}/cpprequests/cpprequests_config.hpp"
)
# The POCO header is only shipped by variants that were built with POCO.
if(CPPREQUESTS_HAS_POCO)
    list(APPEND CPPREQUESTS_PUBLIC_HEADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/PocoHttpRequest.hpp")
endif()
install(FILES ${CPPREQUESTS_PUBLIC_HEADERS}
    DESTINATION "${CPPREQUESTS_HEADER_INSTALL_DIR}"
    COMPONENT development)

install(EXPORT cpprequestsTargets
    NAMESPACE cpprequests::
    DESTINATION "${CPPREQUESTS_CMAKE_INSTALL_DIR}"
    COMPONENT development)

if(NOT DEFINED CPPREQUESTS_EXPORT_MODULES)
    set(CPPREQUESTS_EXPORT_MODULES OFF)
endif()
set(CPPREQUESTS_MODULES_MANIFEST_INSTALL_PATH
    "${CMAKE_INSTALL_LIBDIR}/cpprequests.modules.json")

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cpprequestsConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfig.cmake"
    INSTALL_DESTINATION "${CPPREQUESTS_CMAKE_INSTALL_DIR}"
    PATH_VARS CPPREQUESTS_MODULES_MANIFEST_INSTALL_PATH
)
# 0.x releases only promise compatibility within the same minor version.
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/cpprequestsConfigVersion.cmake"
    DESTINATION "${CPPREQUESTS_CMAKE_INSTALL_DIR}"
    COMPONENT development)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    "${CMAKE_CURRENT_SOURCE_DIR}/README.md"
    DESTINATION "${CPPREQUESTS_DOC_INSTALL_DIR}"
    COMPONENT development)

include(CppRequestsPkgConfig)
include(CppRequestsPackaging)
