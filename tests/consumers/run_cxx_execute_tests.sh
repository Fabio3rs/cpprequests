#!/usr/bin/env bash
# Runs the cxx_execute examples against an installed cpprequests.
#
#   tests/consumers/run_cxx_execute_tests.sh --prefix DIR [--cxx C] [--url URL]
#                                            [--modules] [--auto-link]
#
#   --prefix     installation prefix (cpprequests.pc is looked up below it)
#   --examples   directory of the example scripts (default:
#                examples/cxx_execute of this source tree)
#   --cxx        compiler handed to cxx_execute (default: its own choice)
#   --url        URL to GET (default: $CPPREQUESTS_TEST_URL or httpbin.org)
#   --modules    also run the `import cpprequests;` example (Clang 18+, or
#                GCC 14 with a package built without nlohmann/json)
#   --auto-link  also run with --auto-link instead of --package; needs the
#                headers to be owned by an installed DEB (dpkg) and a
#                single matching .pc, i.e. a package built without POCO
#
# cxx_execute is taken from $CXX_EXECUTE or PATH; the test is skipped (exit
# 0, message on stdout) when it is not installed.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
examples="$here/../../examples/cxx_execute"
prefix="" cxx="" url="${CPPREQUESTS_TEST_URL:-https://httpbin.org/get}"
modules=0 auto_link=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --prefix) prefix="$2"; shift 2 ;;
        --cxx) cxx="$2"; shift 2 ;;
        --examples) examples="$2"; shift 2 ;;
        --url) url="$2"; shift 2 ;;
        --modules) modules=1; shift ;;
        --auto-link) auto_link=1; shift ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
[[ -n "$prefix" ]] || { echo "--prefix is required" >&2; exit 2; }

exe="${CXX_EXECUTE:-$(command -v cxx_execute || true)}"
if [[ -z "$exe" ]]; then
    echo "cxx_execute not found: skipped"
    exit 0
fi

pc="$(find "$prefix" -name cpprequests.pc -path '*pkgconfig*' -print -quit)"
[[ -n "$pc" ]] || { echo "cpprequests.pc not found under $prefix" >&2; exit 1; }
export PKG_CONFIG_PATH="$(dirname "$pc")${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"

args=()
[[ -n "$cxx" ]] && args+=(--compiler "$cxx")

step() { printf '\n== %s\n' "$*"; }

step "cxx_execute --package=cpprequests"
"$exe" "${args[@]}" --package=cpprequests "$examples/http_get.cpp" "$url"

if [[ "$auto_link" == 1 ]]; then
    step "cxx_execute --auto-link"
    "$exe" "${args[@]}" --auto-link "$examples/http_get.cpp" "$url"
fi

if [[ "$modules" == 1 ]]; then
    step "cxx_execute --modules"
    iface="$(pkg-config --variable=cxx_module_cpprequests cpprequests)"
    [[ -f "$iface" ]] || { echo "module interface not installed: '$iface'" >&2; exit 1; }
    "$exe" "${args[@]}" --modules --package=cpprequests --source="$iface" \
        "$examples/http_get_module.cpp" "$url"
fi
step "cxx_execute examples passed"
