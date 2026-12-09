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
#   --expect-poco 0|1, --expect-json 0|1, --expect-shared 0|1,
#   --expect-modules 0|1  assert the installed variant
#
# Set CPPREQUESTS_TEST_URL (e.g. http://127.0.0.1:5000/get) to add a live
# request to every consumer.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
prefix="" work="" source_tree="" cxx="${CXX:-c++}" modules=0
cmake_expect=()
while [[ $# -gt 0 ]]; do
    case "$1" in
        --prefix) prefix="$2"; shift 2 ;;
        --work) work="$2"; shift 2 ;;
        --source-tree) source_tree="$(cd "$2" && pwd)"; shift 2 ;;
        --cxx) cxx="$2"; shift 2 ;;
        --modules) modules=1; shift ;;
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

check_no_source_tree() {
    [[ -z "$source_tree" ]] && return 0
    if grep -rqsF "$source_tree" "$@"; then
        echo "consumer build references the source tree $source_tree:" >&2
        grep -rlsF "$source_tree" "$@" >&2
        exit 1
    fi
}

step "find_package consumer ($cxx)"
cmake -S "$work/src/find_package" -B "$work/find_package" "${generator[@]}" \
    -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_PREFIX_PATH="$prefix" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "${cmake_expect[@]}"
cmake --build "$work/find_package"
ctest --test-dir "$work/find_package" --output-on-failure
check_no_source_tree "$work/find_package/compile_commands.json"

step "pkg-config consumer ($cxx, $(pkg-config --modversion cpprequests), $(pkg-config --variable=library_type cpprequests))"
pc_flags=$(pkg-config --cflags --libs cpprequests)
echo "flags: $pc_flags"
check_no_source_tree <(echo "$pc_flags")
# shellcheck disable=SC2086
"$cxx" -std=c++20 "$work/src/pkgconfig/main.cpp" -o "$work/pkgconfig_consumer" $pc_flags
"$work/pkgconfig_consumer"
if [[ "$(pkg-config --variable=has_poco cpprequests)" == yes ]]; then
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
    step "C++ module consumers ($cxx)"
    cmake -S "$work/src/modules" -B "$work/modules" -G Ninja \
        -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_PREFIX_PATH="$prefix" \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
    cmake --build "$work/modules"
    ctest --test-dir "$work/modules" --output-on-failure
    check_no_source_tree "$work/modules/compile_commands.json"
fi

step "all consumers passed (work dir: $work)"
