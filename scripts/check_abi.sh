#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -ne 2 ]; then
    echo "Usage: $0 <sysroot> <armhf-elf>" >&2
    exit 64
fi

SYSROOT="$1"
BIN="$2"
READELF="${READELF:-arm-linux-gnueabihf-readelf}"
export LC_ALL=C

test -d "$SYSROOT" && test -f "$BIN" || {
    echo "ERROR: sysroot or binary missing" >&2
    exit 1
}

header="$("$READELF" -h "$BIN")"
segments="$("$READELF" -l "$BIN")"
if ! grep -Eq 'Class:[[:space:]]+ELF32' <<< "$header" ||
   ! grep -Eq 'Machine:[[:space:]]+ARM$' <<< "$header" ||
   ! grep -Eq 'Version5 EABI, hard-float ABI' <<< "$header" ||
   ! grep -Fq '[Requesting program interpreter: /lib/ld-linux-armhf.so.3]' <<< "$segments"; then
    echo "ERROR: expected a dynamically linked ARM EABI5 hard-float executable: $BIN" >&2
    exit 1
fi

versions="$("$READELF" --version-info "$BIN")"
if grep -Fq GLIBC_PRIVATE <<< "$versions"; then
    echo "ERROR: binary depends on a private glibc ABI: $BIN" >&2
    exit 1
fi
check_version() {
    local namespace="$1" ceiling="$2" required
    required="$( (grep -oE "${namespace}_[0-9]+(\.[0-9]+)+" <<< "$versions" || true) | sort -Vu | tail -n 1)"
    if [ -z "$required" ]; then
        printf '%s\n' "$namespace has no version requirements"
        return
    fi
    if [ "$(printf '%s\n' "$required" "${namespace}_$ceiling" | sort -V | tail -n 1)" != "${namespace}_$ceiling" ]; then
        echo "ERROR: $required exceeds ${namespace}_$ceiling" >&2
        exit 1
    fi
    printf '%s\n' "$required (limit ${namespace}_$ceiling)"
}

check_version GLIBC 2.23
check_version GLIBCXX 3.4.21
check_version CXXABI 1.3.9

dynamic="$("$READELF" -d "$BIN")"
needed="$(sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' <<< "$dynamic")"
while IFS= read -r library; do
    [ -n "$library" ] || continue
    if [[ "$library" =~ ^lib(EGL|GLESv2|GAL)\.so(\.|$) ]]; then
        echo "ERROR: link-only graphics stub recorded in DT_NEEDED: $library" >&2
        exit 1
    fi
    if [ ! -e "$SYSROOT/lib/$library" ] && [ ! -e "$SYSROOT/usr/lib/$library" ]; then
        echo "ERROR: required shared library missing from the firmware sysroot: $library" >&2
        exit 1
    fi
    printf 'DT_NEEDED %s\n' "$library"
done <<< "$needed"
echo "OK: MediaNav ARMhf ABI verified for $BIN"
