# CPack configuration: DEB and TGZ on Linux, ZIP on Windows, TGZ elsewhere.
#
#   cmake --preset package && cmake --build --preset package
#   cd build/package && cpack            # or: cpack -G TGZ
#
# Packages contain exactly what `cmake --install` installs (headers, library,
# CMake package, pkg-config files, module sources when built, LICENSE and
# README). Sanitizer-instrumented builds are never packaged.
include_guard(GLOBAL)

if(CPPREQUESTS_ENABLE_SANITIZERS AND NOT MSVC)
    message(STATUS "cpprequests: CPack disabled because CPPREQUESTS_ENABLE_SANITIZERS is ON")
    return()
endif()

get_property(_cpprequests_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _cpprequests_multi_config AND NOT CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo|MinSizeRel)$")
    message(STATUS
        "cpprequests: packaging a '${CMAKE_BUILD_TYPE}' build; use Release or "
        "RelWithDebInfo for distribution packages")
endif()

set(CPPREQUESTS_PACKAGE_CONTACT "Fabio Rossini Sluzala"
    CACHE STRING "Maintainer recorded in generated packages")

set(CPACK_PACKAGE_NAME "cpprequests")
set(CPACK_PACKAGE_VENDOR "cpprequests")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_CONTACT "${CPPREQUESTS_PACKAGE_CONTACT}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_VERBATIM_VARIABLES ON)

if(NOT DEFINED CPACK_GENERATOR)
    if(WIN32)
        set(CPACK_GENERATOR ZIP)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_program(CPPREQUESTS_DPKG_DEB dpkg-deb)
        mark_as_advanced(CPPREQUESTS_DPKG_DEB)
        if(CPPREQUESTS_DPKG_DEB)
            set(CPACK_GENERATOR TGZ DEB)
        else()
            set(CPACK_GENERATOR TGZ)
        endif()
    else()
        set(CPACK_GENERATOR TGZ)
    endif()
endif()

# Source packages are not produced from the working tree.
set(CPACK_SOURCE_GENERATOR "")
set(CPACK_SOURCE_IGNORE_FILES
    "/\\.git/" "/\\.github/" "/build" "/\\.venv/" "/\\.cache/"
    "/\\.vscode/" "/\\.agents/" "/\\.codex/")

# --- Debian ------------------------------------------------------------------
# The package ships headers, the static (or shared) library and build
# metadata, so it is a -dev package. Its dependencies follow the variant: the
# headers include curl/curl.h and, when enabled, nlohmann/json and POCO.
set(CPACK_DEBIAN_PACKAGE_NAME "libcpprequests-dev")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION "libdevel")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "${PROJECT_HOMEPAGE_URL}")
# CPack prepends CPACK_PACKAGE_DESCRIPTION_SUMMARY as the synopsis line.
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
    "Composable variadic request API, streaming/SSE, multipart and safe redirects. Variant: ${CPPREQUESTS_LIBRARY_TYPE}, POCO=${CPPREQUESTS_HAS_POCO}, nlohmann/json=${NLOHMANN_JSON_AVAILABLE}, modules=${CPPREQUESTS_EXPORT_MODULES}.")

set(_cpprequests_deb_depends "libcurl4-openssl-dev | libcurl-dev")
if(NLOHMANN_JSON_AVAILABLE)
    string(APPEND _cpprequests_deb_depends ", nlohmann-json3-dev")
endif()
if(CPPREQUESTS_HAS_POCO)
    string(APPEND _cpprequests_deb_depends ", libpoco-dev")
endif()
set(CPPREQUESTS_DEB_DEPENDS "${_cpprequests_deb_depends}"
    CACHE STRING "Depends field of the generated Debian package")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "${CPPREQUESTS_DEB_DEPENDS}")
if(CPPREQUESTS_BUILD_SHARED)
    # Runtime dependencies of libcpprequests.so (libcurl flavour, libstdc++).
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
endif()

include(CPack)
