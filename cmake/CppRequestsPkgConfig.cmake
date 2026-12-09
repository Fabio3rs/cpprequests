# pkg-config metadata: cpprequests.pc and, with POCO, cpprequests-poco.pc.
#
# * Relocatable: prefix is derived from ${pcfiledir} whenever the install
#   directories are relative (GNUInstallDirs default), so the installed tree
#   can be moved or unpacked anywhere (TGZ/ZIP, DESTDIR, containers).
# * Only `-I${includedir}/cpprequests` is emitted, never `-I${includedir}`:
#   pkg-config does not normalise `${pcfiledir}/../..`, so a bare include
#   directory could become an explicit -I/usr/include and break #include_next.
# * A dependency is written to Requires only if its own .pc file was found
#   when cpprequests was configured. Otherwise its flags are taken from the
#   CMake imported targets (CURL::libcurl, Poco::*, nlohmann_json) and written
#   literally. POCO never ships .pc files, so it always takes that path.
# * libcurl is a public dependency (Requires/Libs): the header-only request
#   templates call libcurl directly from the consumer's translation units.
include_guard(GLOBAL)
include(GNUInstallDirs)

option(CPPREQUESTS_PKGCONFIG_RELOCATABLE
    "Write pkg-config files whose prefix is relative to their own location" ON)

find_package(PkgConfig QUIET)

# Implicit directories never need -I/-L.
set(_cpprequests_pc_implicit_dirs
    ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES}
    ${CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES}
    /usr/include /usr/lib /lib)

function(_cpprequests_pc_has_module out module)
    set(found FALSE)
    if(PKG_CONFIG_FOUND)
        execute_process(
            COMMAND "${PKG_CONFIG_EXECUTABLE}" --exists "${module}"
            RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
        if(result EQUAL 0)
            set(found TRUE)
        endif()
    endif()
    set(${out} ${found} PARENT_SCOPE)
endfunction()

# Flattens a library item (imported target, path, -l flag, name) into
# pkg-config link flags and include flags, following imported targets.
function(_cpprequests_pc_collect item libs_var cflags_var visited_var)
    set(libs "${${libs_var}}")
    set(cflags "${${cflags_var}}")
    set(visited "${${visited_var}}")

    if(item MATCHES "^\\$<LINK_ONLY:(.+)>$")
        set(item "${CMAKE_MATCH_1}")
    elseif(item MATCHES "^\\$<")
        return() # other generator expressions are not representable
    endif()

    if(TARGET "${item}")
        if(item IN_LIST visited)
            return()
        endif()
        list(APPEND visited "${item}")
        get_target_property(type "${item}" TYPE)
        get_target_property(aliased "${item}" ALIASED_TARGET)
        if(aliased)
            set(item "${aliased}")
        endif()
        if(NOT type STREQUAL "INTERFACE_LIBRARY")
            get_target_property(location "${item}" LOCATION)
            if(location)
                _cpprequests_pc_collect("${location}" libs cflags visited)
            endif()
        endif()
        get_target_property(includes "${item}" INTERFACE_INCLUDE_DIRECTORIES)
        foreach(dir IN LISTS includes)
            if(dir AND NOT dir MATCHES "^\\$<" AND NOT dir IN_LIST _cpprequests_pc_implicit_dirs)
                list(APPEND cflags "-I${dir}")
            endif()
        endforeach()
        get_target_property(definitions "${item}" INTERFACE_COMPILE_DEFINITIONS)
        foreach(definition IN LISTS definitions)
            if(definition AND NOT definition MATCHES "^\\$<")
                list(APPEND cflags "-D${definition}")
            endif()
        endforeach()
        get_target_property(deps "${item}" INTERFACE_LINK_LIBRARIES)
        foreach(dep IN LISTS deps)
            if(dep)
                _cpprequests_pc_collect("${dep}" libs cflags visited)
            endif()
        endforeach()
    elseif(IS_ABSOLUTE "${item}")
        get_filename_component(dir "${item}" DIRECTORY)
        get_filename_component(name "${item}" NAME_WE)
        string(REGEX REPLACE "^lib" "" name "${name}")
        if(NOT dir IN_LIST _cpprequests_pc_implicit_dirs)
            list(APPEND libs "-L${dir}")
        endif()
        list(APPEND libs "-l${name}")
    elseif(item MATCHES "^-")
        list(APPEND libs "${item}")
    elseif(item MATCHES "::")
        message(WARNING "cpprequests: pkg-config cannot represent unknown target ${item}")
    else()
        list(APPEND libs "-l${item}")
    endif()

    # `visited` only guards the current path against cycles: a library
    # reached again later is appended again, and _cpprequests_pc_join keeps
    # its last occurrence, which preserves static link order.
    set(${libs_var} "${libs}" PARENT_SCOPE)
    set(${cflags_var} "${cflags}" PARENT_SCOPE)
endfunction()

# Joins flags, keeping the first occurrence of each (KEEP first) or the last
# one (KEEP last, for link order).
function(_cpprequests_pc_join out keep)
    set(items ${ARGN})
    if(keep STREQUAL "last")
        list(REVERSE items)
        list(REMOVE_DUPLICATES items)
        list(REVERSE items)
    else()
        list(REMOVE_DUPLICATES items)
    endif()
    set(text "")
    foreach(i IN LISTS items)
        string(APPEND text " ${i}")
    endforeach()
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# --- prefix and directories --------------------------------------------------
set(_pc_dir "${CPPREQUESTS_PKGCONFIG_INSTALL_DIR}")
set(CPPREQUESTS_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
if(CPPREQUESTS_PKGCONFIG_RELOCATABLE AND NOT IS_ABSOLUTE "${_pc_dir}")
    file(RELATIVE_PATH _pc_up "/__prefix__/${_pc_dir}" "/__prefix__")
    string(REGEX REPLACE "/$" "" _pc_up "${_pc_up}")
    set(CPPREQUESTS_PC_PREFIX "\${pcfiledir}/${_pc_up}")
endif()
foreach(_kind LIBDIR INCLUDEDIR DATADIR)
    if(IS_ABSOLUTE "${CMAKE_INSTALL_${_kind}}")
        set(CPPREQUESTS_PC_${_kind} "${CMAKE_INSTALL_${_kind}}")
    else()
        set(CPPREQUESTS_PC_${_kind} "\${prefix}/${CMAKE_INSTALL_${_kind}}")
    endif()
endforeach()

# --- variant -----------------------------------------------------------------
string(TOLOWER "${CPPREQUESTS_LIBRARY_TYPE}" CPPREQUESTS_PC_LIBRARY_TYPE)
set(CPPREQUESTS_PC_HAS_POCO no)
if(CPPREQUESTS_HAS_POCO)
    set(CPPREQUESTS_PC_HAS_POCO yes)
endif()
set(CPPREQUESTS_PC_HAS_JSON no)
if(NLOHMANN_JSON_AVAILABLE)
    set(CPPREQUESTS_PC_HAS_JSON yes)
endif()
set(CPPREQUESTS_PC_HAS_MODULES no)
if(CPPREQUESTS_EXPORT_MODULES)
    set(CPPREQUESTS_PC_HAS_MODULES yes)
endif()
set(CPPREQUESTS_PC_VARIANT
    "${CPPREQUESTS_PC_LIBRARY_TYPE}, poco=${CPPREQUESTS_PC_HAS_POCO}, json=${CPPREQUESTS_PC_HAS_JSON}, modules=${CPPREQUESTS_PC_HAS_MODULES}")
if(NOT DEFINED CPPREQUESTS_PC_MODULE_VARIABLES)
    set(CPPREQUESTS_PC_MODULE_VARIABLES "")
endif()
if(NOT DEFINED CPPREQUESTS_PC_POCO_MODULE_VARIABLES)
    set(CPPREQUESTS_PC_POCO_MODULE_VARIABLES "")
endif()

# --- cpprequests.pc ----------------------------------------------------------
set(_requires "")
set(_cflags "")
set(_libs "")
set(_visited "")

_cpprequests_pc_has_module(_has_libcurl_pc libcurl)
if(_has_libcurl_pc)
    list(APPEND _requires "libcurl >= ${CPPREQUESTS_MINIMUM_CURL_VERSION}")
else()
    _cpprequests_pc_collect(CURL::libcurl _libs _cflags _visited)
endif()

if(NLOHMANN_JSON_AVAILABLE)
    _cpprequests_pc_has_module(_has_json_pc nlohmann_json)
    if(_has_json_pc)
        list(APPEND _requires nlohmann_json)
    else()
        _cpprequests_pc_collect(nlohmann_json::nlohmann_json _libs _cflags _visited)
    endif()
    list(APPEND _cflags -DCPPREQUEST_ENABLE_NLOHMANN_JSON)
endif()
# Mirrors INTERFACE_COMPILE_DEFINITIONS of cpprequests::cpprequests.
if(CPPREQUESTS_HAS_POCO)
    list(APPEND _cflags -DCPPREQUESTS_HAS_POCO)
endif()

list(JOIN _requires ", " CPPREQUESTS_PC_REQUIRES)
_cpprequests_pc_join(CPPREQUESTS_PC_CFLAGS first ${_cflags})
_cpprequests_pc_join(CPPREQUESTS_PC_LIBS last ${_libs})

configure_file("${CMAKE_CURRENT_LIST_DIR}/cpprequests.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/pkgconfig/cpprequests.pc" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/pkgconfig/cpprequests.pc"
    DESTINATION "${_pc_dir}" COMPONENT development)

# --- cpprequests-poco.pc -----------------------------------------------------
if(CPPREQUESTS_HAS_POCO)
    set(_poco_requires "")
    set(_poco_cflags "")
    set(_poco_libs "")
    set(_poco_visited CURL::libcurl nlohmann_json::nlohmann_json)
    _cpprequests_pc_has_module(_has_poco_pc poco)
    if(_has_poco_pc)
        set(_poco_requires ", poco")
    else()
        foreach(_lib IN LISTS CPPREQUESTS_POCO_TARGETS)
            _cpprequests_pc_collect("${_lib}" _poco_libs _poco_cflags _poco_visited)
        endforeach()
    endif()
    set(CPPREQUESTS_PC_POCO_REQUIRES "${_poco_requires}")
    _cpprequests_pc_join(CPPREQUESTS_PC_POCO_CFLAGS first ${_poco_cflags})
    _cpprequests_pc_join(CPPREQUESTS_PC_POCO_LIBS last ${_poco_libs})
    configure_file("${CMAKE_CURRENT_LIST_DIR}/cpprequests-poco.pc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/pkgconfig/cpprequests-poco.pc" @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/pkgconfig/cpprequests-poco.pc"
        DESTINATION "${_pc_dir}" COMPONENT development)
endif()
