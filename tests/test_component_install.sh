#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Modloader
set -euo pipefail
sdk=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/kw-component-install.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
unset MAKEFLAGS MFLAGS MAKEOVERRIDES MAKECMDGOALS DESTDIR BUNDLE_DIR BUILD_DIR
mkdir -p "$work/component"
printf 'payload fixture\n' > "$work/component/runtime.bin"
printf 'Fixture component\n' > "$work/component/README.md"
cat > "$work/component/Makefile" <<'MAKEFILE'
REPO_ROOT := $(CURDIR)
OUT_DIR := $(REPO_ROOT)/build
.PHONY: all
all:
BUNDLE_FILES := $(REPO_ROOT)/runtime.bin=plugins/$(or $(ENTRY_NAME),fixture.dll)
include $(KWMOD_SDK_ROOT)/mk/bundle.mk
MAKEFILE
stage() { make --no-print-directory -C "$work/component" KWMOD_SDK_ROOT="$sdk" "$@"; }
reject() { if "$@" > "$work/rejected.log" 2>&1; then echo 'FAIL expected unsafe staging rejection' >&2; exit 1; fi; }
reject stage install
stage install DESTDIR="$work/output with spaces"
[[ -f "$work/output with spaces/plugins/fixture.dll" && -f "$work/output with spaces/bundle-manifest.json" ]]
stage install DESTDIR="$work/output with spaces" ENTRY_NAME=renamed.dll
[[ -f "$work/output with spaces/plugins/renamed.dll" && ! -e "$work/output with spaces/plugins/fixture.dll" ]]
mkdir "$work/foreign"
printf 'operator-owned data\n' > "$work/foreign/keep.txt"
reject stage install DESTDIR="$work/foreign"
grep -qx 'operator-owned data' "$work/foreign/keep.txt"
printf 'PASS component install: explicit destination, spaces, layout changes, stale-file removal and foreign-file protection\n'
