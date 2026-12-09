#!/usr/bin/env bash
# Installs a generated libcpprequests-dev .deb in a disposable container, runs
# the external consumers against /usr, removes the package and checks that
# nothing is left behind.
#
#   tests/packaging/test_deb_in_container.sh path/to/libcpprequests-dev_*.deb [image]
#
# Requires docker (or podman via CONTAINER=podman). Default image: ubuntu:24.04.
set -euo pipefail
deb="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
image="${2:-ubuntu:24.04}"
engine="${CONTAINER:-docker}"
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

"$engine" run --rm \
    -v "$deb:/pkg/$(basename "$deb"):ro" \
    -v "$here/consumers:/consumers:ro" \
    "$image" bash -euxc '
        export DEBIAN_FRONTEND=noninteractive
        apt-get update -qq
        apt-get install -y -qq --no-install-recommends g++ cmake ninja-build pkg-config >/dev/null
        apt-get install -y -qq --no-install-recommends /pkg/*.deb >/dev/null
        dpkg -s libcpprequests-dev | grep -E "^(Status|Version|Depends):"
        cp -R /consumers /tmp/consumers
        /tmp/consumers/run_consumer_tests.sh --prefix /usr --work /tmp/work --cxx g++
        apt-get remove -y -qq libcpprequests-dev >/dev/null
        if dpkg -s libcpprequests-dev 2>/dev/null | grep -q "Status: install"; then
            echo "package still installed" >&2; exit 1
        fi
        left=$(find /usr -path "*cpprequests*" \
            \( -name "*.hpp" -o -name "*.pc" -o -name "*.cmake" -o -name "libcpprequests*" -o -name "*.cppm" -o -name "*.modules.json" \) | wc -l)
        test "$left" -eq 0
        echo "PACKAGE INSTALL/REMOVE OK"
    '
