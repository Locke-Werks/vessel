#!/usr/bin/env bash
# add-license.sh — prepend the Vessel GPLv3 header to first-party source files.
#
# Usage:
#   scripts/add-license.sh path/to/file.cpp [more...]
#   scripts/add-license.sh --check path/to/file.cpp [more...]
#   find host -name '*.cpp' -print0 | xargs -0 scripts/add-license.sh
#   find host -name '*.cpp' -print0 | xargs -0 scripts/add-license.sh --check
#
# Behavior:
#   - Idempotent: files that already carry the header are left alone.
#   - Skips vendored code (host/third_party/, drivers/sudovda/, host/src/webui/vendored/).
#   - Touches only first-party source extensions: .cpp .h .hpp .c .cc .m .mm .swift
#   - --check mode: exits 1 if any input file is missing the header. CI gate.
#   - Non-source files passed in are ignored silently.

set -euo pipefail

YEAR="$(date +%Y)"

read -r -d '' HEADER <<EOF || true
// Vessel — productivity remote desktop
// Copyright (C) ${YEAR} Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.
EOF

# First-line marker — robust against em-dash byte representation, year drift,
# and copyright-holder edits to the second line.
HEADER_MARKER='^// Vessel.*productivity remote desktop'

EXCLUDE_PREFIXES=(
  "host/third_party/"
  "drivers/sudovda/"
  "host/src/webui/vendored/"
)

is_excluded() {
  local f="$1"
  for pfx in "${EXCLUDE_PREFIXES[@]}"; do
    case "$f" in
      "$pfx"*|./"$pfx"*) return 0 ;;
    esac
  done
  return 1
}

is_supported_ext() {
  case "$1" in
    *.cpp|*.h|*.hpp|*.c|*.cc|*.m|*.mm|*.swift) return 0 ;;
  esac
  return 1
}

has_header() {
  head -n1 "$1" 2>/dev/null | grep -qE "$HEADER_MARKER"
}

add_header_to() {
  local f="$1" tmp
  tmp="$(mktemp)"
  printf '%s\n\n' "$HEADER" > "$tmp"
  cat "$f" >> "$tmp"
  mv "$tmp" "$f"
}

usage() {
  sed -n '2,16p' "$0" | sed 's|^# \?||'
}

mode="add"
files=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    --check) mode="check" ;;
    -h|--help) usage; exit 0 ;;
    --) shift; while [[ $# -gt 0 ]]; do files+=("$1"); shift; done; break ;;
    -*) printf 'unknown flag: %s\n' "$1" >&2; usage >&2; exit 2 ;;
    *) files+=("$1") ;;
  esac
  shift
done

if [[ ${#files[@]} -eq 0 ]]; then
  printf 'no files given\n' >&2
  usage >&2
  exit 2
fi

missing=()
added=()

for f in "${files[@]}"; do
  [[ -f "$f" ]] || continue
  is_excluded "$f" && continue
  is_supported_ext "$f" || continue
  if has_header "$f"; then
    continue
  fi
  if [[ "$mode" == "check" ]]; then
    missing+=("$f")
  else
    add_header_to "$f"
    added+=("$f")
  fi
done

if [[ "$mode" == "check" ]]; then
  if [[ ${#missing[@]} -gt 0 ]]; then
    printf 'missing license header:\n' >&2
    printf '  %s\n' "${missing[@]}" >&2
    exit 1
  fi
  exit 0
fi

if [[ ${#added[@]} -gt 0 ]]; then
  printf 'added header:\n'
  printf '  %s\n' "${added[@]}"
fi
