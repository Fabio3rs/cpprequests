# C++20 named modules (CPPREQUESTS_BUILD_MODULES=ON).
#
#   cpprequests::modules       module `cpprequests`       (modules/cpprequests.cppm)
#   cpprequests::modules_poco  module `cpprequests.poco`  (modules/cpprequests.poco.cppm)
#
# Each module target is a small static library holding the object code of the
# module interface unit (its initializer), linked PUBLIC to the conventional
# cpprequests::cpprequests, which keeps the only copy of the HTTP
# implementation. The interfaces only re-export header declarations, so the
# module objects define no library entities and cannot duplicate symbols of
# libcpprequests or of header-based translation units.
#
# The conventional build does not depend on this file: it requires CMake 3.28
# only when CPPREQUESTS_BUILD_MODULES is ON. BMIs are never installed; the
# consumer's build compiles the installed interface sources with its own
# compiler and flags (CMake does this automatically for imported targets).
include_guard(GLOBAL)

if(CMAKE_VERSION VERSION_LESS 3.28)
    message(FATAL_ERROR
        "CPPREQUESTS_BUILD_MODULES requires CMake 3.28 or newer (running ${CMAKE_VERSION}). "
        "The conventional library does not need it: configure with -DCPPREQUESTS_BUILD_MODULES=OFF.")
endif()
if(NOT CMAKE_GENERATOR MATCHES "Ninja|Visual Studio")
    message(FATAL_ERROR
        "CPPREQUESTS_BUILD_MODULES requires the Ninja, Ninja Multi-Config or Visual Studio "
        "generator (current: ${CMAKE_GENERATOR}).")
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
    message(FATAL_ERROR "C++ modules need GCC 14 or newer (found ${CMAKE_CXX_COMPILER_VERSION})")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16)
    message(FATAL_ERROR "C++ modules need Clang 16 or newer (found ${CMAKE_CXX_COMPILER_VERSION})")
endif()

# Known GCC 14 limitation (validated with GCC 14.2): importers crash with an
# internal compiler error when the module's global module fragment contains
# nlohmann/json's inline code. The interface itself still builds.
set(CPPREQUESTS_MODULES_GCC14_JSON_ICE OFF)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15
   AND NLOHMANN_JSON_AVAILABLE)
    set(CPPREQUESTS_MODULES_GCC14_JSON_ICE ON)
    message(WARNING
        "cpprequests: GCC ${CMAKE_CXX_COMPILER_VERSION} cannot compile importers of module "
        "`cpprequests` when it is built with nlohmann/json (GCC 14 internal compiler error). "
        "Use Clang (or GCC 15+) for module consumers, or configure with "
        "-DCPPREQUESTS_ENABLE_JSON=OFF. Header consumers are unaffected.")
endif()

set(CPPREQUESTS_MODULE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/modules")
set(CPPREQUESTS_MODULE_INSTALL_DIR "${CMAKE_INSTALL_DATADIR}/cpprequests/modules"
    CACHE STRING "Install directory of the C++ module interface sources")

# Logical name -> interface file, for the manifest and pkg-config.
set(CPPREQUESTS_MODULE_NAMES cpprequests)
set(CPPREQUESTS_MODULE_FILE_cpprequests cpprequests.cppm)
set(CPPREQUESTS_MODULE_TARGET_cpprequests cpprequests::modules)
set(CPPREQUESTS_MODULE_PKG_cpprequests cpprequests)
set(CPPREQUESTS_MODULE_IMPORTS_cpprequests "")

function(_cpprequests_add_module_library target export_name module_file)
    add_library(${target} STATIC)
    add_library(cpprequests::${export_name} ALIAS ${target})
    target_sources(${target}
        PUBLIC
            FILE_SET cxx_modules TYPE CXX_MODULES
            BASE_DIRS "${CPPREQUESTS_MODULE_SOURCE_DIR}"
            FILES "${CPPREQUESTS_MODULE_SOURCE_DIR}/${module_file}")
    target_compile_features(${target} PUBLIC cxx_std_20)
    # No warning or sanitizer flags here: CMake records the options used for
    # a module interface and reuses them when consumers build its BMI.
    string(REPLACE "_" "-" output_suffix "${export_name}")
    set_target_properties(${target} PROPERTIES
        EXPORT_NAME ${export_name}
        OUTPUT_NAME cpprequests-${output_suffix}
        CXX_SCAN_FOR_MODULES ON)
    if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
        set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
endfunction()

_cpprequests_add_module_library(cpprequests_modules modules cpprequests.cppm)
target_link_libraries(cpprequests_modules PUBLIC CppRequests_lib)
set(CPPREQUESTS_MODULE_TARGETS cpprequests_modules)

if(CPPREQUESTS_HAS_POCO)
    # GCC 14 crashes (internal compiler error) compiling an interface whose
    # global module fragment overlaps the one of a module it imports, which
    # is what cpprequests.poco does. Clang and newer GCC build it.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15)
        message(WARNING
            "cpprequests: module cpprequests.poco is skipped with GCC ${CMAKE_CXX_COMPILER_VERSION} "
            "(GCC 14 internal compiler error); the POCO backend stays available through headers.")
    else()
        _cpprequests_add_module_library(cpprequests_modules_poco modules_poco cpprequests.poco.cppm)
        target_link_libraries(cpprequests_modules_poco PUBLIC cpprequests_modules)
        list(APPEND CPPREQUESTS_MODULE_TARGETS cpprequests_modules_poco)
        list(APPEND CPPREQUESTS_MODULE_NAMES cpprequests.poco)
        set(CPPREQUESTS_MODULE_FILE_cpprequests.poco cpprequests.poco.cppm)
        set(CPPREQUESTS_MODULE_TARGET_cpprequests.poco cpprequests::modules_poco)
        set(CPPREQUESTS_MODULE_PKG_cpprequests.poco cpprequests-poco)
        set(CPPREQUESTS_MODULE_IMPORTS_cpprequests.poco cpprequests)
    endif()
endif()

if(NOT CPPREQUESTS_INSTALL)
    return()
endif()

set(CPPREQUESTS_EXPORT_MODULES ON)

install(TARGETS ${CPPREQUESTS_MODULE_TARGETS}
    EXPORT cpprequestsModulesTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT development
    FILE_SET cxx_modules DESTINATION "${CPPREQUESTS_MODULE_INSTALL_DIR}" COMPONENT development
    # No CXX_MODULES_BMI destination: BMIs are compiler- and flag-specific.
)
install(EXPORT cpprequestsModulesTargets
    NAMESPACE cpprequests::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/cpprequests"
    CXX_MODULES_DIRECTORY cxx-modules
    COMPONENT development)

# --- module discovery manifest -------------------------------------------------
# lib/cpprequests.modules.json, modelled on libc++'s libc++.modules.json (the
# file `clang -print-library-module-manifest-path` reports): paths are relative
# to the manifest's directory, so the installation stays relocatable. See
# docs/modules.md for the format and its extensions.
function(_cpprequests_relative_install_path out from_dir to_dir)
    if(IS_ABSOLUTE "${from_dir}" OR IS_ABSOLUTE "${to_dir}")
        if(NOT IS_ABSOLUTE "${to_dir}")
            set(to_dir "${CMAKE_INSTALL_PREFIX}/${to_dir}")
        endif()
        set(${out} "${to_dir}" PARENT_SCOPE)
        return()
    endif()
    file(RELATIVE_PATH rel "/__prefix__/${from_dir}" "/__prefix__/${to_dir}")
    set(${out} "${rel}" PARENT_SCOPE)
endfunction()

_cpprequests_relative_install_path(_include_rel
    "${CMAKE_INSTALL_LIBDIR}" "${CMAKE_INSTALL_INCLUDEDIR}/cpprequests")
set(_entries "")
set(_separator "")
foreach(_name IN LISTS CPPREQUESTS_MODULE_NAMES)
    _cpprequests_relative_install_path(_source_rel
        "${CMAKE_INSTALL_LIBDIR}" "${CPPREQUESTS_MODULE_INSTALL_DIR}/${CPPREQUESTS_MODULE_FILE_${_name}}")
    set(_imports "")
    foreach(_import IN LISTS CPPREQUESTS_MODULE_IMPORTS_${_name})
        list(APPEND _imports "\"${_import}\"")
    endforeach()
    list(JOIN _imports ", " _imports)
    string(APPEND _entries "${_separator}
    {
      \"logical-name\": \"${_name}\",
      \"source-path\": \"${_source_rel}\",
      \"is-interface\": true,
      \"is-std-library\": false,
      \"local-arguments\": {
        \"include-directories\": [\"${_include_rel}\"]
      },
      \"_cpprequests\": {
        \"pkg-config\": \"${CPPREQUESTS_MODULE_PKG_${_name}}\",
        \"cmake-target\": \"${CPPREQUESTS_MODULE_TARGET_${_name}}\",
        \"imports\": [${_imports}]
      }
    }")
    set(_separator ",")
endforeach()

string(TOLOWER "${CPPREQUESTS_LIBRARY_TYPE}" _library_type)
set(_bool_json_TRUE true)
set(_bool_json_FALSE false)
set(_bool_json_ON true)
set(_bool_json_OFF false)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cpprequests.modules.json" "{
  \"version\": 1,
  \"revision\": 1,
  \"modules\": [${_entries}
  ],
  \"_cpprequests\": {
    \"manifest-version\": 1,
    \"package-version\": \"${PROJECT_VERSION}\",
    \"cxx-standard\": 20,
    \"library-type\": \"${_library_type}\",
    \"has-poco\": ${_bool_json_${CPPREQUESTS_HAS_POCO}},
    \"has-json\": ${_bool_json_${NLOHMANN_JSON_AVAILABLE}},
    \"link-note\": \"Link with pkg-config --libs of the module's package. When you compile the interfaces yourself, do not also link libcpprequests-modules*.a.\"
  }
}
")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/cpprequests.modules.json"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT development)

# --- pkg-config extension variables (consumed by CppRequestsPkgConfig.cmake) -
if(IS_ABSOLUTE "${CPPREQUESTS_MODULE_INSTALL_DIR}")
    set(_pc_module_dir "${CPPREQUESTS_MODULE_INSTALL_DIR}")
else()
    set(_pc_module_dir "\${prefix}/${CPPREQUESTS_MODULE_INSTALL_DIR}")
endif()
set(CPPREQUESTS_PC_MODULE_VARIABLES "# C++ modules (see docs/modules.md):
cxx_modules_manifest=\${libdir}/cpprequests.modules.json
cxx_module_dir=${_pc_module_dir}
cxx_modules=cpprequests
cxx_module_cpprequests=\${cxx_module_dir}/cpprequests.cppm
")
if("cpprequests.poco" IN_LIST CPPREQUESTS_MODULE_NAMES)
    set(CPPREQUESTS_PC_POCO_MODULE_VARIABLES "# C++ modules (see docs/modules.md):
cxx_module_dir=${_pc_module_dir}
cxx_modules=cpprequests.poco
cxx_module_cpprequests_poco=\${cxx_module_dir}/cpprequests.poco.cppm
")
endif()
