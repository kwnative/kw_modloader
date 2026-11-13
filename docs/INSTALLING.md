# Install, upgrade and uninstall

Release packages are for end users. Download either the setup EXE or the ZIP
containing the same product-named `*-setup.exe` and a `runtime/` directory. No SDK archive,
headers, import libraries, game binaries or maps are included. Matching source
archives are supplied separately. Developers can clone a tagged repository and
build its SDK normally; see [BUILDING.md](BUILDING.md).

## Setup

Close the game, run setup, select a detected installation or browse to its game
folder. You may also select the folder containing `cnc3ep1.dat`, normally
`RetailExe/1.2`. Setup validates the x86 executable layout without requiring an
exact engine or SkuDef hash. It does not change game assets, launchers, maps,
network hooks, Tacitus or graphics wrappers.

Detection uses the registered EA game location and Steam library manifests.
Portable copies use the folder chooser. Multiple detected copies require a
selection. Setup requests administrator access only if writing the selected
directory fails for permission reasons. Silent installs return an error instead
of prompting for elevation; launch them with the required permissions.

```bat
kw-modloader-setup.exe /S /D=C:\Games\KanesWrath
```

NSIS requires `/D=` to be the last argument; do not add quotation marks inside
that argument. An explicit path is required in silent mode when discovery does
not identify one game.

Custom `.ini` and `.kwplugin` files are preserved. New defaults are written as
`.defaults` siblings when existing settings have been edited. Compare/merge any
new options yourself. Unowned or edited binaries are not silently replaced.
Before migrating a different manual installation, back up and remove its known
KWNative files; setup deliberately refuses an unrecognized `dinput8.dll` rather
than guessing whether it is another loader. Unrelated plugins/files are kept.
Identical pre-existing manual files remain unowned and are left by uninstall.

Suite and standalone loader installations share ownership of common files.
Uninstalling Suite keeps a separately installed loader; upgrading the loader
keeps Suite plugins. A loader upgrade does not select additional plugins.

## Wine and Proton

Run the Windows installer in the same prefix used by the game:

```sh
WINEPREFIX=/path/to/prefix wine kw-modloader-setup.exe
```

Under Wine setup can enable `dinput8` native-first loading for `cnc3ep1.dat`.
This is scoped to that application name in the selected prefix, so copies using
the same executable name in one prefix share the setting. Its previous value
is recorded, with ownership shared across installed game directories. It is
restored when the last managed installation is removed, unless the user changed
the value afterward. No global override or unrelated application key is edited.
Use Proton's own prefix/tools to invoke setup; automatic Linux-wide prefix
discovery is not provided. Proton-specific invocation needs platform acceptance
testing and is not implied by the Wine fixtures.
The selected game directory must also be writable by the Linux user; Windows
elevation cannot grant permissions on host files under Wine.

## Manual copy and uninstall

For manual installation, copy the ZIP's `runtime/` contents into the engine
directory, preserving custom configurations and any unrelated proxy DLLs.
That copy does not register managed ownership or an automatic uninstaller.

Managed installations appear in Windows Installed Apps for the user running
setup. Their uninstallers are also stored in the engine's `.kw-install/`
directory. Close the game before uninstalling. Only owned, unchanged files are
removed; user-modified configurations and unowned files remain. The small
receipt/lock directory may remain for recovery and ownership history.

Setup journals file changes and publishes the installation receipt last.
An interrupted file transaction is recovered before the next install/uninstall.
Do not remove `.kw-install/` while an operation or recovery is pending. If an
external program edits files during recovery, the installer stops instead of
overwriting those edits. Existing-file refusal is intentional; no process is
forcibly terminated.

Windows uninstall registration and optional Wine activation follow the runtime
file commit. If those final steps fail, files can already be installed; rerun
setup to finish registration. The file transaction does not pretend to be an
atomic filesystem-and-registry transaction.

## Build the artifacts

Linux prerequisites add `nsis`, `zip`, GNU tar and gzip to the normal C++/MinGW
toolchain. NSIS is needed on the build machine only. All installed helper code
links compiler runtime libraries statically; Windows system DLLs remain required.

```sh
make -j2 test-bundle test-installer
make -j2 installer VERSION=v0.1.0
# A committed clean source tree is required for release artifacts:
make -j2 artifacts VERSION=v0.1.0
```

`MAKENSIS` can select the compiler. `BUILD_TIMESTAMP` uses UTC `YYYYMMDDHHmm`.
`SETUP_EXE`, `BUNDLE_DIR` and `DIST_DIR` choose generated output paths; none is
an installation destination. GitHub builds on new `v*` tags or manual invocation
only. New-tag builds publish ZIP, standalone setup, matching sources, build info
and checksums; manual runs upload artifacts without publishing a release.

The optional Wine executable fixture uses an explicitly isolated test prefix
and harmless fake game files:

```sh
xvfb-run -a bash tests/test_installer_wine.sh /tmp/kw-installer-test-prefix
```

It requires Wine, Xvfb, iconv and built staging/installer tools. It never starts
a real game or uses the default Wine prefix. Native Windows UI acceptance is a
separate release qualification step.
