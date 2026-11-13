#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Modloader
# Explicit isolated prefix only. No real game, default prefix or network use.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
[[ $# == 1 && -n ${DISPLAY:-} ]] || { echo 'Usage: xvfb-run -a bash tests/test_installer_wine.sh NEW_TEST_PREFIX' >&2; exit 2; }
export WINEPREFIX=$(realpath -m -- "$1") WINEDEBUG=-all
[[ ! -e $WINEPREFIX || -f $WINEPREFIX/.kw-installer-test-prefix ]] || { echo 'Refusing an existing non-test Wine prefix' >&2; exit 2; }
mkdir -p "$WINEPREFIX"
touch "$WINEPREFIX/.kw-installer-test-prefix"
work=$(mktemp -d "${TMPDIR:-/tmp}/kw-install-wine.XXXXXXXX")
cleanup() { wineserver -k >/dev/null 2>&1 || true; echo "Wine fixture retained: $work"; }
trap cleanup EXIT
wineboot -u > "$work/wineboot.log" 2>&1
game="$work/Game space-Игра" engine="$work/Game space-Игра/RetailExe/1.2"
mkdir -p "$engine" "$work/source"
printf 'int main(void) { return 0; }\n' > "$work/stub.c"
"${WINDOWS_CC:-i686-w64-mingw32-gcc}" -static "$work/stub.c" -o "$engine/cnc3ep1.dat"
printf 'runtime\n' > "$work/source/runtime"
printf 'setting=1\n' > "$work/source/config"
printf 'loader-one\n' > "$work/source/loader"
stage() {
    "$root/build/host/kw_stage_bundle" --output "$work/payload" --component fixture \
        --file "$work/source/loader=dinput8.dll" --file "$work/source/runtime=kw_runtime.dll" \
        --file "$work/source/runtime=kw_engine.dll" --file "$work/source/runtime=plugins/test.dll" \
        --file "$work/source/config=plugins/test.ini"
}
stage
bash "$root/tools/build_installer.sh" kw-suite fixture-one "$work/payload" "$work/suite-one.exe"
game_win=$(winepath -w "$game")
engine_win=$(winepath -w "$engine")
wine reg add 'HKLM\Software\Electronic Arts\Electronic Arts\Command and Conquer 3 Kanes Wrath' /v InstallPath /t REG_SZ /d "$game_win" /f /reg:32
wine reg add 'HKCU\Software\Wine\AppDefaults\cnc3ep1.dat\DllOverrides' /v dinput8 /t REG_SZ /d builtin /f
mkdir "$work/inaccessible-steam"
steam_win=$(winepath -w "$work/inaccessible-steam")
chmod 000 "$work/inaccessible-steam"
wine reg add 'HKCU\Software\Valve\Steam' /v SteamPath /t REG_SZ /d "$steam_win" /f
wine "$root/build/installer/kw_install.exe" discover --output "$(winepath -w "$work/discovery.ini")"
chmod 700 "$work/inaccessible-steam"
iconv -f UTF-16 -t UTF-8 "$work/discovery.ini" > "$work/discovery.txt"
grep -q 'count=1' "$work/discovery.txt"
wine "$work/suite-one.exe" /S "/D=$game_win"
[[ $(cat "$engine/dinput8.dll") == loader-one && -f $engine/.kw-install/uninstall-kw-suite.exe ]]
printf 'setting=custom\n' > "$engine/plugins/test.ini"
printf 'foreign plugin\n' > "$engine/plugins/unowned.dll"
printf 'loader-two\n' > "$work/source/loader"
printf 'setting=2\n' > "$work/source/config"
stage
bash "$root/tools/build_installer.sh" kw-suite fixture-two "$work/payload" "$work/suite-two.exe"
wine "$work/suite-two.exe" /S "/D=$game_win"
[[ $(cat "$engine/dinput8.dll") == loader-two && $(cat "$engine/plugins/test.ini") == setting=custom && -f $engine/plugins/test.ini.defaults ]]
"$root/build/host/kw_stage_bundle" --output "$work/loader-payload" --component fixture \
    --file "$work/source/loader=dinput8.dll" --file "$work/source/runtime=kw_runtime.dll" --file "$work/source/runtime=kw_engine.dll"
bash "$root/tools/build_installer.sh" kw-modloader fixture-two "$work/loader-payload" "$work/loader-two.exe"
wine "$work/loader-two.exe" /S "/D=$game_win"
wait_uninstall() {
    local product=$1
    for ((attempt=0; attempt<300; ++attempt)); do
        if ! grep -q "\"$product\":" "$engine/.kw-install/receipt.json" && [[ ! -f $engine/.kw-install/uninstall-$product.exe ]]; then return 0; fi
        sleep 0.1
    done
    echo "Uninstaller did not finish: $product" >&2
    return 1
}
wine "$engine/.kw-install/uninstall-kw-suite.exe" /S
wait_uninstall kw-suite
[[ -f $engine/dinput8.dll && ! -f $engine/plugins/test.dll && -f $engine/plugins/test.ini && -f $engine/plugins/unowned.dll ]]
wine "$engine/.kw-install/uninstall-kw-modloader.exe" /S
wait_uninstall kw-modloader
[[ ! -f $engine/dinput8.dll && ! -f $engine/kw_runtime.dll && -f $engine/cnc3ep1.dat ]]
wine reg query 'HKCU\Software\Wine\AppDefaults\cnc3ep1.dat\DllOverrides' /v dinput8 > "$work/restored-override.txt"
grep -Eq 'REG_SZ[[:space:]]+builtin' "$work/restored-override.txt"
printf 'foreign loader\n' > "$engine/dinput8.dll"
if wine "$work/loader-two.exe" /S "/D=$game_win"; then echo 'FAIL foreign loader was accepted' >&2; exit 1; fi
[[ $(cat "$engine/dinput8.dll") == 'foreign loader' ]]
echo 'PASS Wine executable installer: discovery, Unicode, fresh install, upgrade/configs, shared loader, both uninstallers, override restoration, foreign-file refusal'
