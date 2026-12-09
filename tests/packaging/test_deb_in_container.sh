#!/usr/bin/env bash
# Installs a generated libcpprequests-dev .deb in a disposable container, runs
# the external consumers against /usr, removes the package and checks that
# nothing is left behind.
#
#   tests/packaging/test_deb_in_container.sh path/to/libcpprequests-dev_*.deb [image]
#
# Requires docker (or podman via CONTAINER=podman). Default image: ubuntu:24.04.
# With MODULES=1 the module consumers are also built, with the image's
# clang-18 (CMake 3.28 and clang-scan-deps from the distribution); POCO
# consumers are skipped there because Ubuntu 24.04's POCO 1.11 headers do not
# compile with Clang in C++20 mode (ambiguous unqualified format()).
#
# With CXX_EXECUTE=/path/to/cxx_execute (a binary that runs in the image) the
# cxx_execute examples are run too: --package always, --auto-link when the
# package has no POCO backend (otherwise two .pc files declare the include
# directory and cxx_execute asks for --package), --modules with MODULES=1.
# CPPREQUESTS_TEST_URL is forwarded (and the host network used) when set.
set -euo pipefail
deb="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
image="${2:-ubuntu:24.04}"
engine="${CONTAINER:-docker}"
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

modules="${MODULES:-0}"
extra=()
if [[ -n "${CXX_EXECUTE:-}" ]]; then
    extra+=(-v "$CXX_EXECUTE:/usr/local/bin/cxx_execute:ro"
            -v "$here/../examples/cxx_execute:/examples:ro" -e WITH_CXX_EXECUTE=1)
fi
if [[ -n "${CPPREQUESTS_TEST_URL:-}" ]]; then
    extra+=(--network host -e CPPREQUESTS_TEST_URL="$CPPREQUESTS_TEST_URL")
fi
"$engine" run --rm -e MODULES="$modules" "${extra[@]}" \
    -v "$deb:/pkg/$(basename "$deb"):ro" \
    -v "$here/consumers:/consumers:ro" \
    "$image" bash -euxc '
        export DEBIAN_FRONTEND=noninteractive
        for i in 1 2 3; do apt-get update -qq && break; sleep 10; done
        apt-get install -y -qq --no-install-recommends g++ cmake ninja-build pkg-config >/dev/null
        apt-get install -y -qq --no-install-recommends /pkg/*.deb >/dev/null
        dpkg -s libcpprequests-dev | grep -E "^(Status|Version|Depends):"
        cp -R /consumers /tmp/consumers
        /tmp/consumers/run_consumer_tests.sh --prefix /usr --work /tmp/work --cxx g++
        if [ "$MODULES" = 1 ]; then
            apt-get install -y -qq --no-install-recommends clang-18 clang-tools-18 >/dev/null
            /tmp/consumers/run_consumer_tests.sh --prefix /usr --work /tmp/work-modules \
                --cxx clang++-18 --modules --expect-modules 1 --skip-poco
        fi
        if [ "${WITH_CXX_EXECUTE:-0}" = 1 ]; then
            cx="--examples /examples"
            [ "$(pkg-config --variable=has_poco cpprequests)" = no ] && cx="$cx --auto-link"
            [ "$MODULES" = 1 ] && cx="$cx --cxx clang++-18 --modules"
            /tmp/consumers/run_cxx_execute_tests.sh --prefix /usr $cx
        fi
        apt-get remove -y -qq libcpprequests-dev >/dev/null
        if dpkg -s libcpprequests-dev 2>/dev/null | grep -q "Status: install"; then
            echo "package still installed" >&2; exit 1
        fi
        left=$(find /usr -path "*cpprequests*" \
            \( -name "*.hpp" -o -name "*.pc" -o -name "*.cmake" -o -name "libcpprequests*" -o -name "*.cppm" -o -name "*.modules.json" \) | wc -l)
        test "$left" -eq 0
        echo "PACKAGE INSTALL/REMOVE OK"
    '
