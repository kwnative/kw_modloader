#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Modloader
# Shared by the standalone loader and a pinned Suite composition.
set -euo pipefail
[[ $# == 6 ]] || { echo 'Usage: package_artifacts.sh NAME PAYLOAD SETUP_EXE SOURCE_TGZ BUILD_INFO DIST' >&2; exit 2; }
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
name=$1 payload=$(realpath -- "$2") setup=$(realpath -- "$3") sources=$(realpath -- "$4") info=$(realpath -- "$5")
[[ $name =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ && -f $payload/bundle-manifest.json && -f $payload/dinput8.dll && -f $setup && -f $sources && -f $info ]] || exit 2
[[ -f $setup.installer-info ]] || { echo 'Missing installer build receipt' >&2; exit 1; }
product=$(sed -n 's/^product=//p' "$setup.installer-info")
version=$(sed -n 's/^version=//p' "$setup.installer-info")
payload_hash=$(sed -n 's/^payload_sha256=//p' "$setup.installer-info")
setup_hash=$(sed -n 's/^setup_sha256=//p' "$setup.installer-info")
[[ $product =~ ^kw-(suite|modloader)$ && $version =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ && $name == "$product-$version-"* && \
   $payload_hash =~ ^[0-9a-f]{64}$ && $setup_hash =~ ^[0-9a-f]{64}$ ]] || { echo 'Invalid installer build receipt' >&2; exit 1; }
[[ -z $(find "$payload" -type l -print -quit) ]] || { echo 'Payload symlink refused' >&2; exit 1; }
"${KWMOD_INSTALL_VERIFIER:-$root/build/host/kw_install}" verify --payload "$payload"
mkdir -p -- "$6"
dist=$(realpath -- "$6")
lock=$dist/.$name.lock
mkdir -- "$lock" || { echo 'Artifact writer already active' >&2; exit 1; }
work=''
cleanup() { [[ -z $work ]] || rm -rf -- "$work"; rmdir -- "$lock"; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
for suffix in windows-x86.zip setup.exe sources.tar.gz build-info.txt SHA256SUMS; do
    [[ ! -e $dist/$name-$suffix ]] || { echo "Artifact already exists: $name-$suffix" >&2; exit 1; }
done
work=$(mktemp -d "$dist/.$name.XXXXXXXX")
mkdir -p "$work/archive/runtime"
cp -a -- "$payload/." "$work/archive/runtime/"
cp -- "$setup" "$work/archive/$product-setup.exe"
cp -- "$setup.installer-info" "$work/archive/INSTALLER-INFO.txt"
"${KWMOD_INSTALL_VERIFIER:-$root/build/host/kw_install}" verify --payload "$work/archive/runtime"
[[ $(sha256sum "$work/archive/runtime/bundle-manifest.json" | cut -d' ' -f1) == "$payload_hash" && \
   $(sha256sum "$work/archive/$product-setup.exe" | cut -d' ' -f1) == "$setup_hash" ]] || { echo 'Installer and runtime payload do not match' >&2; exit 1; }
cp -- "$info" "$work/archive/BUILD-INFO.txt"
cat > "$work/archive/README-install.txt" <<'EOF'
Run the enclosed kw-suite-setup.exe or kw-modloader-setup.exe to detect/select
the game and install or upgrade this release. The identical installer is also
available as a standalone release asset.

Manual installation: copy runtime/ contents into the directory containing
cnc3ep1.dat (normally RetailExe/1.2). Preserve customized plugin INIs/manifests.
Do not overwrite an unrelated dinput8.dll. Under Wine, native-first dinput8
loading must be enabled for the game; setup can configure it in that prefix.

The installer uninstaller is stored under RetailExe/1.2/.kw-install/ and is
also registered in Windows Installed Apps for the user who ran setup.
Do not delete the installation receipt if you want managed upgrades/uninstall.
Uninstall keeps edited settings, unowned files and other installed components.
No game executables, maps, assets, SDK headers or import libraries are included.
EOF
(cd "$work/archive" && zip -q -r "$work/$name-windows-x86.zip" .)
cp -- "$work/archive/$product-setup.exe" "$work/$name-setup.exe"
cp -- "$sources" "$work/$name-sources.tar.gz"
cp -- "$info" "$work/$name-build-info.txt"
(cd "$work" && sha256sum "$name-windows-x86.zip" "$name-setup.exe" "$name-sources.tar.gz" "$name-build-info.txt" > "$name-SHA256SUMS")
for suffix in windows-x86.zip setup.exe sources.tar.gz build-info.txt SHA256SUMS; do
    mv -- "$work/$name-$suffix" "$dist/$name-$suffix"
done
echo "ARTIFACTS $dist/$name"
