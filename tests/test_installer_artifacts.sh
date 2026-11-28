#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Modloader
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
scratch=$(mktemp -d "${TMPDIR:-/tmp}/kw-loader-artifacts.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
fixture=$scratch/loader
mkdir -p "$fixture/tools" "$fixture/build/host" "$fixture/build/payload" "$scratch/bin"
cp "$root/tools/release.sh" "$root/tools/package_artifacts.sh" "$root/tools/publish_release.sh" "$fixture/tools/"
printf '/build/\n/dist/\n' > "$fixture/.gitignore"
printf 'fixture source\n' > "$fixture/README.md"
git init -q -b main "$fixture"
git -C "$fixture" config user.name Fixture
git -C "$fixture" config user.email fixture@example.invalid
git -C "$fixture" add .
git -C "$fixture" commit -qm Fixture
printf '#!/bin/sh\nexit 0\n' > "$fixture/build/host/kw_install"
chmod +x "$fixture/build/host/kw_install"
printf 'MZ fixture\n' > "$fixture/build/setup.exe"
printf 'runtime\n' > "$fixture/build/payload/winmm.dll"
printf '{}\n' > "$fixture/build/payload/bundle-manifest.json"
{
    printf 'format=kw-installer-build-v1\nproduct=kw-modloader\nversion=v0.1.0-test\n'
    printf 'payload_sha256=%s\n' "$(sha256sum "$fixture/build/payload/bundle-manifest.json" | cut -d' ' -f1)"
    printf 'setup_sha256=%s\n' "$(sha256sum "$fixture/build/setup.exe" | cut -d' ' -f1)"
} > "$fixture/build/setup.exe.installer-info"
run() { bash "$fixture/tools/release.sh" package v0.1.0-test 202611131600 "$fixture/build/payload" "$fixture/build/setup.exe" "$fixture/dist"; }
reject() { if "$@" > "$scratch/refusal.log" 2>&1; then echo 'Expected artifact refusal' >&2; exit 1; fi; }
printf 'dirty\n' >> "$fixture/README.md"
reject run
git -C "$fixture" show HEAD:README.md > "$fixture/README.md"
printf 'tampered setup\n' >> "$fixture/build/setup.exe"
reject run
printf 'MZ fixture\n' > "$fixture/build/setup.exe"
printf '{"changed":true}\n' > "$fixture/build/payload/bundle-manifest.json"
reject run
printf '{}\n' > "$fixture/build/payload/bundle-manifest.json"
run
name=kw-modloader-v0.1.0-test-202611131600
(cd "$fixture/dist" && sha256sum -c "$name-SHA256SUMS")
cmp "$fixture/build/setup.exe" "$fixture/dist/$name-setup.exe"
unzip -Z1 "$fixture/dist/$name-windows-x86.zip" > "$scratch/list"
grep -qx runtime/winmm.dll "$scratch/list"
! grep -Eq '(^|/)(kw-suite-setup\.exe|kw-modloader-setup\.exe|INSTALLER-INFO\.txt)$' "$scratch/list"
unzip -p "$fixture/dist/$name-windows-x86.zip" runtime/winmm.dll | cmp - "$fixture/build/payload/winmm.dll"
unzip -p "$fixture/dist/$name-windows-x86.zip" README-install.txt | grep -q 'separate'
! grep -Eq '^runtime/(include|lib)/|\.a$' "$scratch/list"
reject run
cat > "$scratch/bin/gh" <<'EOF'
#!/bin/sh
echo "$*" >> "$PUBLISH_LOG"
if [ "${FAIL_CREATE:-0}" = 1 ] && [ "$2" = create ]; then exit 1; fi
EOF
chmod +x "$scratch/bin/gh"
export PATH="$scratch/bin:$PATH" GH_TOKEN=fixture GH_REPO=fixture/loader PUBLISH_LOG="$scratch/publish"
bash "$fixture/tools/publish_release.sh" v0.1.0-test "$fixture/dist"
grep -q -- '--draft --generate-notes' "$PUBLISH_LOG"
grep -q -- '--prerelease --latest=false' "$PUBLISH_LOG"
grep -qx 'release edit v0.1.0-test --draft=false' "$PUBLISH_LOG"
: > "$PUBLISH_LOG"
reject env FAIL_CREATE=1 bash "$fixture/tools/publish_release.sh" v0.1.0-test "$fixture/dist"
! grep -q 'release edit' "$PUBLISH_LOG"
echo 'PASS standalone artifacts: source cleanliness, payload/setup binding, separate runtime/installer/sources, checksums, overwrite refusal, mocked publication'
