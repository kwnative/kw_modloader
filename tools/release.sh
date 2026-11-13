#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Modloader
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
die() { echo "Loader release: $*" >&2; exit 1; }
verify() {
    [[ $(git -C "$root" rev-parse --show-toplevel) == "$root" && -z $(git -C "$root" status --porcelain --untracked-files=all) ]] || die 'commit the loader source before creating release artifacts'
}
[[ $# -ge 1 ]] || die 'usage: release.sh verify | package VERSION TIMESTAMP PAYLOAD SETUP DIST'
if [[ $1 == verify && $# == 1 ]]; then verify; exit 0; fi
[[ $1 == package && $# == 6 ]] || die 'invalid arguments'
version=$2 timestamp=$3 payload=$4 setup=$5 dist=$6
[[ $version =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ && $timestamp =~ ^[0-9]{12}$ ]] || die 'invalid version/timestamp'
verify
work=$(mktemp -d "${TMPDIR:-/tmp}/kw-loader-release.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
name=kw-modloader-$version-$timestamp
mkdir "$work/$name"
git -C "$root" archive HEAD | tar -xf - -C "$work/$name"
{
    printf 'format=kw-modloader-build-v1\nversion=%s\ntimestamp_utc=%s\n' "$version" "$timestamp"
    printf 'source=%s\nhost=linux\ntarget=windows-x86\n' "$(git -C "$root" rev-parse HEAD)"
    printf 'windows_cxx=%s\n' "$("${WINDOWS_CXX:-i686-w64-mingw32-g++}" --version | sed -n '1p')"
} > "$work/build-info.txt"
cp "$work/build-info.txt" "$work/$name/RELEASE-BUILD-INFO.txt"
tar --sort=name -cf - -C "$work" "$name" | gzip -n > "$work/source.tar.gz"
verify
bash "$root/tools/package_artifacts.sh" "$name" "$payload" "$setup" "$work/source.tar.gz" "$work/build-info.txt" "$dist"
