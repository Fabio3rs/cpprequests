#!/usr/bin/env bash
# Builds and runs the external consumers against an installed cpprequests.
#
#   tests/consumers/run_consumer_tests.sh --prefix DIR [options]
#
#   --prefix DIR        installation prefix (cmake --install --prefix DIR)
#   --work DIR          scratch directory (default: mktemp -d); the consumer
#                       sources are copied there, outside the source tree
#   --source-tree DIR   fail if any consumer command line references DIR
#   --cxx COMPILER      C++ compiler (default: $CXX or c++)
#   --modules           also build the C++ module consumers
#   --skip-poco         do not build the POCO consumers (e.g. Clang with the
#                       POCO 1.11 headers of Ubuntu 24.04, whose unqualified
#                       format() call is ambiguous with C++20 std::format)
#   --expect-poco 0|1, --expect-json 0|1, --expect-shared 0|1,
#   --expect-modules 0|1  assert the installed variant
#
# Set CPPREQUESTS_TEST_URL (e.g. http://127.0.0.1:5000/get) to add a live
# request to every consumer.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
prefix="" work="" source_tree="" cxx="${CXX:-c++}" modules=0 skip_poco=OFF
cmake_expect=()
while [[ $# -gt 0 ]]; do
    case "$1" in
        --prefix) prefix="$2"; shift 2 ;;
        --work) work="$2"; shift 2 ;;
        --source-tree) source_tree="$(cd "$2" && pwd)"; shift 2 ;;
        --cxx) cxx="$2"; shift 2 ;;
        --modules) modules=1; shift ;;
        --skip-poco) skip_poco=ON; shift ;;
        --expect-poco) cmake_expect+=("-DEXPECT_POCO=$2"); shift 2 ;;
        --expect-json) cmake_expect+=("-DEXPECT_JSON=$2"); shift 2 ;;
        --expect-shared) cmake_expect+=("-DEXPECT_SHARED=$2"); shift 2 ;;
        --expect-modules) cmake_expect+=("-DEXPECT_MODULES=$2"); shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
[[ -n "$prefix" ]] || { echo "--prefix is required" >&2; exit 2; }
prefix="$(cd "$prefix" && pwd)"
[[ -n "$work" ]] || work="$(mktemp -d)"
mkdir -p "$work"
work="$(cd "$work" && pwd)"
generator=()
if command -v ninja > /dev/null; then generator=(-G Ninja); fi

step() { printf '\n== %s\n' "$*"; }

rm -rf "$work/src"
cp -R "$here" "$work/src"

pcfile="$(find "$prefix" -name cpprequests.pc -path '*pkgconfig*' | head -n 1)"
[[ -n "$pcfile" ]] || { echo "cpprequests.pc not found under $prefix" >&2; exit 1; }
pcdir="$(dirname "$pcfile")"
export PKG_CONFIG_PATH="$pcdir${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
libdir="$(pkg-config --variable=libdir cpprequests)"
export LD_LIBRARY_PATH="$libdir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# Fails if a file names a path inside $source_tree. The path must start a
# token (or follow -I) and end at a separator, so /src does not match
# /work/src and /pfx does not match /pfx-moved.
check_no_source_tree() {
    [[ -z "$source_tree" ]] && return 0
    local escaped pattern
    escaped="$(printf '%s' "${source_tree%/}" | sed 's/[][\.*^$+?(){}|]/\\&/g')"
    pattern="(^|[^A-Za-z0-9._/-]|-I)${escaped}(/|[^A-Za-z0-9._-]|\$)"
    if grep -rqsE "$pattern" "$@"; then
        echo "consumer build references the source tree $source_tree:" >&2
        grep -rlsE "$pattern" "$@" >&2
        exit 1
    fi
}

step "find_package consumer ($cxx)"
cmake -S "$work/src/find_package" -B "$work/find_package" "${generator[@]}" \
    -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_PREFIX_PATH="$prefix" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCONSUMER_SKIP_POCO=$skip_poco "${cmake_expect[@]}"
cmake --build "$work/find_package"
(cd "$work/find_package" && ctest --output-on-failure)  # no --test-dir: CMake < 3.20
check_no_source_tree "$work/find_package/compile_commands.json"

step "pkg-config consumer ($cxx, $(pkg-config --modversion cpprequests), $(pkg-config --variable=library_type cpprequests))"
pc_flags=$(pkg-config --cflags --libs cpprequests)
echo "flags: $pc_flags"
check_no_source_tree <(echo "$pc_flags")
# shellcheck disable=SC2086
"$cxx" -std=c++20 "$work/src/pkgconfig/main.cpp" -o "$work/pkgconfig_consumer" $pc_flags
"$work/pkgconfig_consumer"
if [[ "$skip_poco" == ON ]]; then
    echo "POCO consumers skipped (--skip-poco)"
elif [[ "$(pkg-config --variable=has_poco cpprequests)" == yes ]]; then
    pc_flags=$(pkg-config --cflags --libs cpprequests-poco)
    # shellcheck disable=SC2086
    "$cxx" -std=c++20 -DPREFER_POCO "$work/src/pkgconfig/main.cpp" \
        -o "$work/pkgconfig_consumer_poco" $pc_flags
    "$work/pkgconfig_consumer_poco"
elif pkg-config --exists cpprequests-poco; then
    echo "cpprequests-poco.pc is installed but has_poco=no" >&2
    exit 1
fi

if [[ "$modules" == 1 ]]; then
    # Without CMake: compile the installed interface named by pkg-config,
    # import it, and link only `pkg-config --libs` (never the
    # libcpprequests-modules*.a objects, which would duplicate the
    # module initializer of our own interface object).
    step "pkg-config module consumer ($cxx)"
    [[ "$(pkg-config --variable=has_modules cpprequests)" == yes ]] ||
        { echo "has_modules is not yes" >&2; exit 1; }
    iface="$(pkg-config --variable=cxx_module_cpprequests cpprequests)"
    manifest="$(pkg-config --variable=cxx_modules_manifest cpprequests)"
    [[ -f "$iface" && -f "$manifest" ]] || { echo "module files missing" >&2; exit 1; }
    has_json=0
    [[ "$(pkg-config --variable=has_json cpprequests)" == yes ]] && has_json=1
    pcm_dir="$work/pc_modules"
    rm -rf "$pcm_dir" && mkdir -p "$pcm_dir"
    # shellcheck disable=SC2046
    if "$cxx" --version | grep -qi clang; then
        "$cxx" -std=c++20 $(pkg-config --cflags cpprequests) -x c++-module \
            --precompile "$iface" -o "$pcm_dir/cpprequests.pcm"
        "$cxx" -std=c++20 -c "$pcm_dir/cpprequests.pcm" -o "$pcm_dir/cpprequests_iface.o"
        "$cxx" -std=c++20 -fmodule-file=cpprequests="$pcm_dir/cpprequests.pcm" \
            -DCONSUMER_USES_MODULES -DCONSUMER_HAS_JSON=$has_json -I"$work/src/common" \
            -c "$work/src/modules/import_only.cpp" -o "$pcm_dir/import_only.o"
    else
        (cd "$pcm_dir" &&
            "$cxx" -std=c++20 -fmodules-ts $(pkg-config --cflags cpprequests) \
                -x c++ -c "$iface" -o cpprequests_iface.o &&
            "$cxx" -std=c++20 -fmodules-ts -DCONSUMER_USES_MODULES \
                -DCONSUMER_HAS_JSON=$has_json -I"$work/src/common" \
                -c "$work/src/modules/import_only.cpp" -o import_only.o)
    fi
    # shellcheck disable=SC2046
    "$cxx" "$pcm_dir/import_only.o" "$pcm_dir/cpprequests_iface.o" \
        $(pkg-config --libs cpprequests) -o "$pcm_dir/import_only"
    "$pcm_dir/import_only"

    cmake_version="$(cmake --version | sed -n 's/^cmake version \([0-9.]*\).*/\1/p')"
    if printf '%s\n3.28.3\n' "$cmake_version" | sort -V -C; then
        echo "CMake $cmake_version < 3.28.4: CMake module consumers skipped (see README)"
    else
    step "C++ module consumers ($cxx)"
    cmake -S "$work/src/modules" -B "$work/modules" -G Ninja \
        -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_PREFIX_PATH="$prefix" \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCONSUMER_SKIP_POCO=$skip_poco
    cmake --build "$work/modules"
    (cd "$work/modules" && ctest --output-on-failure)
    check_no_source_tree "$work/modules/compile_commands.json"
    fi
fi

step "all consumers passed (work dir: $work)"
