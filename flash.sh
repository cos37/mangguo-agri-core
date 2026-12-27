#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# Mangguo AgriCore one-click build + flash helper (OpenOCD).
#
# Default flow: incremental build -> flash build/Mangguo.elf -> verify -> reset.
# Tested with OpenOCD 0.12.0, ST-Link and CMSIS-DAP probes.
# ---------------------------------------------------------------------------
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ELF="${OPENOCD_ELF:-$SCRIPT_DIR/build/Mangguo.elf}"
INTERFACE="${OPENOCD_INTERFACE:-stlink}"
TARGET="${OPENOCD_TARGET:-stm32f4x}"
TRANSPORT="${OPENOCD_TRANSPORT:-}"
SPEED="${OPENOCD_SPEED:-}"
OPENOCD_SCRIPTS="${OPENOCD_SCRIPTS:-}"
MAKE_BIN="${MAKE:-}"
JOBS="${JOBS:-}"
DO_BUILD=1
DRY_RUN=0

usage() {
    cat <<'EOF'
Usage: ./flash.sh [options]

Build the firmware and flash it with OpenOCD.

Options:
  -b, --build             Build before flashing (default)
  -B, --no-build          Flash the existing ELF without building
  -i, --interface NAME    OpenOCD interface config (default: stlink)
                          Common: stlink, cmsis-dap, jlink, ftdi
  -t, --target NAME       OpenOCD target config (default: stm32f4x)
      --transport NAME    Force transport, e.g. swd, hla_swd, dapdirect_swd
      --speed KHZ         Adapter speed in kHz (optional)
  -f, --file PATH         ELF/HEX to flash (default: build/Mangguo.elf)
  -s, --scripts DIR       OpenOCD scripts directory (auto-detected)
  -j, --jobs N            Build parallelism (default: CPU count)
  -n, --dry-run           Print the OpenOCD command without executing
  -h, --help              Show this help

Environment overrides:
  OPENOCD, OPENOCD_INTERFACE, OPENOCD_TARGET, OPENOCD_TRANSPORT,
  OPENOCD_SPEED, OPENOCD_ELF, OPENOCD_SCRIPTS, MAKE, JOBS

Examples:
  ./flash.sh                     # ST-Link, build + flash
  ./flash.sh --no-build          # only flash the current ELF
  ./flash.sh -i cmsis-dap        # DAPLink / CMSIS-DAP probe
  ./flash.sh -i jlink --transport swd
EOF
}

die() {
    echo "flash.sh: $*" >&2
    exit 1
}

find_openocd() {
    local p
    if [[ -n "${OPENOCD:-}" ]]; then
        printf '%s\n' "$OPENOCD"
        return 0
    fi
    for p in openocd openocd.exe; do
        if p="$(command -v "$p" 2>/dev/null)"; then
            printf '%s\n' "$p"
            return 0
        fi
    done
    for p in \
        "/c/msys64/ucrt64/bin/openocd.exe" \
        "/c/msys64/mingw64/bin/openocd.exe" \
        "/c/Program Files/OpenOCD/bin/openocd.exe" \
        "/usr/bin/openocd" \
        "/usr/local/bin/openocd"; do
        if [[ -f "$p" ]]; then
            printf '%s\n' "$p"
            return 0
        fi
    done
    return 1
}

find_scripts() {
    local base d
    if [[ -n "$OPENOCD_SCRIPTS" ]]; then
        printf '%s\n' "$OPENOCD_SCRIPTS"
        return 0
    fi
    if [[ "$OPENOCD_BIN" == */* ]]; then
        base="$(dirname "$OPENOCD_BIN")/../share/openocd/scripts"
    else
        base=""
    fi
    for d in \
        "$base" \
        "/usr/share/openocd/scripts" \
        "/usr/local/share/openocd/scripts" \
        "/c/msys64/ucrt64/share/openocd/scripts" \
        "/c/msys64/mingw64/share/openocd/scripts"; do
        if [[ -n "$d" && -f "$d/interface/stlink.cfg" ]]; then
            printf '%s\n' "$d"
            return 0
        fi
    done
    printf '\n'
}

find_make() {
    local m
    if [[ -n "$MAKE_BIN" ]]; then
        printf '%s\n' "$MAKE_BIN"
        return 0
    fi
    for m in make mingw32-make; do
        if m="$(command -v "$m" 2>/dev/null)"; then
            printf '%s\n' "$m"
            return 0
        fi
    done
    return 1
}

# OpenOCD is a native program on Windows; convert MSYS/Git-Bash paths for -c
# strings and -s. cygpath -m keeps forward slashes, which Tcl handles safely.
native_path() {
    local p="$1"
    local drive
    local rest
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
        return 0
    fi
    # Git Bash/MSYS may expose Windows drives as /mnt/d/...; OpenOCD is a
    # native Windows binary and cannot open /mnt paths as firmware files.
    case "$p" in
        /mnt/[A-Za-z]/*)
            drive="${p#/mnt/}"
            drive="${drive%%/*}"
            rest="${p#/mnt/$drive/}"
            printf '%s:/%s\n' "$(printf '%s' "$drive" | tr '[:lower:]' '[:upper:]')" "$rest"
            ;;
        /[A-Za-z]/*)
            drive="${p#/}"
            drive="${drive%%/*}"
            rest="${p#/$drive/}"
            printf '%s:/%s\n' "$(printf '%s' "$drive" | tr '[:lower:]' '[:upper:]')" "$rest"
            ;;
        *)
            printf '%s\n' "$p"
            ;;
    esac
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -b|--build)       DO_BUILD=1; shift ;;
        -B|--no-build)    DO_BUILD=0; shift ;;
        -i|--interface)   INTERFACE="${2:?missing interface}"; shift 2 ;;
        -t|--target)      TARGET="${2:?missing target}"; shift 2 ;;
        --transport)      TRANSPORT="${2:?missing transport}"; shift 2 ;;
        --speed)          SPEED="${2:?missing speed}"; shift 2 ;;
        -f|--file)        ELF="${2:?missing file}"; shift 2 ;;
        -s|--scripts)     OPENOCD_SCRIPTS="${2:?missing scripts dir}"; shift 2 ;;
        -j|--jobs)        JOBS="${2:?missing jobs}"; shift 2 ;;
        -n|--dry-run)     DRY_RUN=1; shift ;;
        -h|--help)        usage; exit 0 ;;
        *)                usage; die "unknown option: $1" ;;
    esac
done

OPENOCD_BIN="$(find_openocd)" || die "OpenOCD not found. Install it or set OPENOCD=/path/to/openocd."
SCRIPTS_DIR="$(find_scripts)"

if [[ -n "$SCRIPTS_DIR" ]]; then
    [[ -f "$SCRIPTS_DIR/interface/$INTERFACE.cfg" ]] \
        || die "interface config not found: $SCRIPTS_DIR/interface/$INTERFACE.cfg"
    [[ -f "$SCRIPTS_DIR/target/$TARGET.cfg" ]] \
        || die "target config not found: $SCRIPTS_DIR/target/$TARGET.cfg"
fi

if [[ -z "$JOBS" ]]; then
    if command -v nproc >/dev/null 2>&1; then
        JOBS="$(nproc)"
    elif command -v getconf >/dev/null 2>&1; then
        JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
    else
        JOBS=4
    fi
fi

if [[ "$DO_BUILD" -eq 1 ]]; then
    MAKE_CMD="$(find_make)" || die "make not found. Install make or set MAKE=/path/to/make."
    echo "==> Building with $MAKE_CMD -j$JOBS"
    ( cd "$SCRIPT_DIR" && "$MAKE_CMD" -j"$JOBS" )
fi

[[ -f "$ELF" ]] || die "firmware not found: $ELF (run without --no-build first)"
[[ -f "$OPENOCD_BIN" ]] || command -v "$OPENOCD_BIN" >/dev/null 2>&1 \
    || die "OpenOCD executable not found: $OPENOCD_BIN"

ARGS=()
if [[ -n "$SCRIPTS_DIR" ]]; then
    ARGS+=(-s "$(native_path "$SCRIPTS_DIR")")
fi
ARGS+=(-f "interface/${INTERFACE}.cfg" -f "target/${TARGET}.cfg")
if [[ -n "$TRANSPORT" ]]; then
    ARGS+=(-c "transport select ${TRANSPORT}")
fi
if [[ -n "$SPEED" ]]; then
    ARGS+=(-c "adapter speed ${SPEED}")
fi
ARGS+=(-c "program \"$(native_path "$ELF")\" verify reset exit")

if [[ "$DRY_RUN" -eq 1 ]]; then
    printf 'openocd'
    printf ' %q' "${ARGS[@]}"
    printf '\n'
    exit 0
fi

echo "==> Flashing $(basename "$ELF") via ${INTERFACE} (${TARGET})"
if ! "$OPENOCD_BIN" "${ARGS[@]}"; then
    echo >&2
    echo "OpenOCD failed. Check:" >&2
    echo "  - probe is connected (ST-Link / CMSIS-DAP / J-Link) and visible in Device Manager" >&2
    echo "  - SWDIO/SWCLK/GND/3V3 wiring, target powered" >&2
    echo "  - interface: ./flash.sh -i stlink|cmsis-dap|jlink" >&2
    echo "  - if using an ST-Link V3 clone, try: ./flash.sh --transport dapdirect_swd" >&2
    exit 1
fi

echo "==> Done. Target reset and running."
