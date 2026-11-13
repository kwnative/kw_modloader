#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Modloader
set -euo pipefail
[[ $# == 2 && $1 =~ ^v[A-Za-z0-9._-]+$ && -n ${GH_TOKEN:-} && -n ${GH_REPO:-} ]] || { echo 'Usage: publish_release.sh TAG DIST (with GH_TOKEN/GH_REPO)' >&2; exit 2; }
tag=$1 dist=$2
shopt -s nullglob
checksums=("$dist"/kw-modloader-"$tag"-*-SHA256SUMS)
[[ ${#checksums[@]} == 1 ]] || { echo 'Expected one artifact set for this tag' >&2; exit 1; }
prefix=${checksums[0]%-SHA256SUMS}
assets=("$prefix-windows-x86.zip" "$prefix-setup.exe" "$prefix-sources.tar.gz" "$prefix-build-info.txt" "${checksums[0]}")
for asset in "${assets[@]}"; do [[ -f $asset ]] || exit 1; done
(cd "$dist" && sha256sum -c "$(basename -- "${checksums[0]}")")
extra=()
[[ $tag != *-* ]] || extra+=(--prerelease --latest=false)
gh release create "$tag" "${assets[@]}" --verify-tag --draft --generate-notes --title "KW Modloader $tag" "${extra[@]}"
gh release edit "$tag" --draft=false
