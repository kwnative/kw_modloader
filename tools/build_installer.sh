#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Modloader
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
[[ $# == 4 ]] || { echo 'Usage: build_installer.sh PRODUCT VERSION VERIFIED_PAYLOAD NEW_SETUP_EXE' >&2; exit 2; }
product=$1 version=$2 payload=$(realpath -- "$3")
case $product in kw-suite) title='KW Suite';; kw-modloader) title='KW Modloader';; *) echo 'Unknown installer product' >&2; exit 2;; esac
[[ $version =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ ]] || { echo 'Invalid version' >&2; exit 2; }
[[ -f $payload/bundle-manifest.json && -f $payload/dinput8.dll && ! -e $4 ]] || { echo 'Expected a staged runtime and a new EXE output' >&2; exit 2; }
mkdir -p -- "$(dirname -- "$4")"
output=$(realpath -m -- "$4")
helper=${KWMOD_INSTALL_HELPER:-$root/build/installer/kw_install.exe}
[[ -f $helper ]] || { echo 'Build installer-tools first (or set KWMOD_INSTALL_HELPER).' >&2; exit 2; }
"${KWMOD_INSTALL_VERIFIER:-$root/build/host/kw_install}" verify --payload "$payload"
payload_hash=$(sha256sum "$payload/bundle-manifest.json" | cut -d' ' -f1)
# NSIS expands $ and quotes in defines; reject ambiguous build paths rather
# than accidentally generating a different File/OutFile instruction.
for path in "$root" "$payload" "$helper" "$output"; do
    [[ $path != *'$'* && $path != *'"'* && $path != *$'\n'* && $path != *$'\r'* ]] || { echo 'Unsupported NSIS build path' >&2; exit 2; }
done
"${MAKENSIS:-makensis}" -V2 "-DPRODUCT=$product" "-DTITLE=$title" "-DVERSION=$version" \
    "-DPAYLOAD_DIR=$payload" "-DHELPER_EXE=$helper" "-DOUTPUT_EXE=$output" \
    "-DLICENSE_FILE=$root/LICENSING.md" "$root/packaging/windows/setup.nsi"
"${KWMOD_INSTALL_VERIFIER:-$root/build/host/kw_install}" verify --payload "$payload"
[[ $(sha256sum "$payload/bundle-manifest.json" | cut -d' ' -f1) == "$payload_hash" ]] || { echo 'Payload changed during installer build' >&2; exit 1; }
{
    printf 'format=kw-installer-build-v1\nproduct=%s\nversion=%s\npayload_sha256=%s\n' "$product" "$version" "$payload_hash"
    printf 'setup_sha256=%s\n' "$(sha256sum "$output" | cut -d' ' -f1)"
    printf 'helper_sha256=%s\n' "$(sha256sum "$helper" | cut -d' ' -f1)"
    printf 'nsis_version=%s\n' "$("${MAKENSIS:-makensis}" -VERSION)"
} > "$output.installer-info"
echo "INSTALLER $output"
