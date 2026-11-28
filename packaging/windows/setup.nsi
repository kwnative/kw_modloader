; SPDX-FileCopyrightText: 2026 N.Leiten
; SPDX-License-Identifier: LicenseRef-KW-Modloader
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "nsDialogs.nsh"
Name "${TITLE} ${VERSION}"
InstallDir ""
OutFile "${OUTPUT_EXE}"
RequestExecutionLevel user
SetCompressor /SOLID zlib
SetOverwrite on
ShowInstDetails show
ShowUninstDetails show
!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_LICENSE "${LICENSE_FILE}"
Page custom ChooseGame ChooseGameLeave
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ResolveGame
!insertmacro MUI_PAGE_DIRECTORY
Page custom ConfirmGame ConfirmGameLeave
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
Var Detected
Var Choice
Var GameList
Var Wine
Var WineBox
Var Activate
Var InstallID

Function .onInit
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File /oname=kw_install.exe "${HELPER_EXE}"
  SetOutPath "$PLUGINSDIR\runtime"
  File /r "${PAYLOAD_DIR}/*"
  nsExec::ExecToStack '"$PLUGINSDIR\kw_install.exe" discover --output "$PLUGINSDIR\detected.ini"'
  Pop $0
  Pop $3
  DetailPrint "$3"
  ${If} $0 != 0
    MessageBox MB_ICONSTOP|MB_OK "Game discovery failed. Setup cannot continue."
    SetErrorLevel 1
    Quit
  ${EndIf}
  ReadINIStr $Detected "$PLUGINSDIR\detected.ini" Result count
  ReadINIStr $Wine "$PLUGINSDIR\detected.ini" Result wine
  ${If} $Detected == 1
  ${AndIf} $INSTDIR == ""
    ReadINIStr $INSTDIR "$PLUGINSDIR\detected.ini" Result path0
  ${EndIf}
FunctionEnd

Function ChooseGame
  nsDialogs::Create 1018
  Pop $0
  ${NSD_CreateLabel} 0 0 100% 35u "Select a detected Kane's Wrath installation, or choose a folder on the next page. Portable and nonstandard installations are supported."
  Pop $0
  ${NSD_CreateDropList} 0 42u 100% 120u ""
  Pop $GameList
  ${NSD_CB_AddString} $GameList "Choose a folder manually"
  StrCpy $1 0
  ${DoWhile} $1 < $Detected
    ReadINIStr $2 "$PLUGINSDIR\detected.ini" Result path$1
    ${NSD_CB_AddString} $GameList "$2"
    IntOp $1 $1 + 1
  ${Loop}
  ${NSD_CB_SelectString} $GameList "Choose a folder manually"
  ${If} $Detected == 1
    ${NSD_CB_SelectString} $GameList "$INSTDIR"
  ${EndIf}
  nsDialogs::Show
FunctionEnd

Function ChooseGameLeave
  ${NSD_GetText} $GameList $Choice
  ${If} $Choice != "Choose a folder manually"
  ${AndIf} $Choice != ""
    StrCpy $INSTDIR $Choice
  ${EndIf}
FunctionEnd

Function ResolveGame
  nsExec::ExecToStack '"$PLUGINSDIR\kw_install.exe" resolve --target "$INSTDIR" --output "$PLUGINSDIR\result.ini"'
  Pop $0
  Pop $3
  DetailPrint "$3"
  ${If} $0 != 0
    ReadINIStr $1 "$PLUGINSDIR\result.ini" Result error
    ${IfNot} ${Silent}
      MessageBox MB_ICONSTOP|MB_OK "$1"
    ${EndIf}
    SetErrorLevel 1
    Abort
  ${EndIf}
  ReadINIStr $INSTDIR "$PLUGINSDIR\result.ini" Result engine
  ReadINIStr $InstallID "$PLUGINSDIR\result.ini" Result id
FunctionEnd

Function ConfirmGame
  nsDialogs::Create 1018
  Pop $0
  ${NSD_CreateLabel} 0 0 100% 80u "${TITLE} will be installed into:$\r$\n$INSTDIR$\r$\n$\r$\nPrevious managed files will be updated or retired. Customized settings will be kept; edited retired files will be backed up. Close the game before continuing."
  Pop $0
  StrCpy $WineBox ""
  ${If} $Wine == 1
    ${NSD_CreateCheckbox} 0 85u 100% 30u "Enable the loader for Kane's Wrath in this Wine prefix"
    Pop $WineBox
    ${NSD_Check} $WineBox
  ${EndIf}
  nsDialogs::Show
FunctionEnd

Function ConfirmGameLeave
  StrCpy $Activate ""
  ${If} $WineBox != ""
    ${NSD_GetState} $WineBox $0
    ${If} $0 == ${BST_CHECKED}
      StrCpy $Activate "--wine-activate"
    ${EndIf}
  ${EndIf}
  nsExec::ExecToStack '"$PLUGINSDIR\kw_install.exe" plan --payload "$PLUGINSDIR\runtime" --target "$INSTDIR" --product "${PRODUCT}" --version "${VERSION}" --output "$PLUGINSDIR\result.ini"'
  Pop $0
  Pop $3
  DetailPrint "$3"
  ${If} $0 != 0
    ReadINIStr $1 "$PLUGINSDIR\result.ini" Result error
    MessageBox MB_ICONSTOP|MB_OK "$1"
    Abort
  ${EndIf}
FunctionEnd

Section "Install"
  ; Silent setup skips pages, so resolve and validate its explicit /D target.
  Call ResolveGame
  ${If} ${Silent}
  ${AndIf} $Wine == 1
    StrCpy $Activate "--wine-activate"
  ${EndIf}
  nsExec::ExecToStack '"$PLUGINSDIR\kw_install.exe" install --payload "$PLUGINSDIR\runtime" --target "$INSTDIR" --product "${PRODUCT}" --version "${VERSION}" $Activate --output "$PLUGINSDIR\result.ini"'
  Pop $0
  Pop $3
  DetailPrint "$3"
  ${If} $0 == 5
    IfSilent install_failed
    UserInfo::GetAccountType
    Pop $2
    ${If} $2 == "Admin"
      Goto install_failed
    ${EndIf}
    MessageBox MB_ICONQUESTION|MB_YESNO "This game directory requires administrator access. Restart setup with administrator permissions?" IDNO install_failed
    ExecShellWait "runas" "$EXEPATH" '/D=$INSTDIR' SW_SHOWNORMAL $0
    SetErrorLevel $0
    Quit
  ${EndIf}
  ${If} $0 != 0
    Goto install_failed
  ${EndIf}
  ClearErrors
  WriteUninstaller "$INSTDIR\.kw-install\uninstall-${PRODUCT}.exe"
  ${If} ${Errors}
    MessageBox MB_ICONSTOP|MB_OK "Runtime files were installed, but the uninstaller could not be written. Rerun setup to finish installation."
    SetErrorLevel 1
    Abort
  ${EndIf}
  SetFileAttributes "$INSTDIR\.kw-install" HIDDEN
  ClearErrors
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID" DisplayName "${TITLE}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID" DisplayVersion "${VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID" InstallLocation "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID" UninstallString '"$INSTDIR\.kw-install\uninstall-${PRODUCT}.exe"'
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID" QuietUninstallString '"$INSTDIR\.kw-install\uninstall-${PRODUCT}.exe" /S'
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID" NoModify 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID" NoRepair 1
  ${If} ${Errors}
    IfSilent +2
      MessageBox MB_ICONSTOP|MB_OK "Files were installed, but Windows uninstall registration failed. Rerun setup to finish registration."
    SetErrorLevel 1
    Abort
  ${EndIf}
  SetErrorLevel 0
  Goto install_done
install_failed:
  ReadINIStr $1 "$PLUGINSDIR\result.ini" Result error
  IfSilent +2
    MessageBox MB_ICONSTOP|MB_OK "$1"
  SetErrorLevel $0
  Abort
install_done:
SectionEnd

Function un.onInit
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File /oname=kw_install.exe "${HELPER_EXE}"
  nsExec::ExecToStack '"$PLUGINSDIR\kw_install.exe" resolve --target "$INSTDIR" --output "$PLUGINSDIR\result.ini"'
  Pop $0
  Pop $3
  DetailPrint "$3"
  ${If} $0 != 0
    ${GetParent} "$INSTDIR" $INSTDIR
    nsExec::ExecToStack '"$PLUGINSDIR\kw_install.exe" resolve --target "$INSTDIR" --output "$PLUGINSDIR\result.ini"'
    Pop $0
  Pop $3
  DetailPrint "$3"
  ${EndIf}
  ${If} $0 != 0
    SetErrorLevel 1
    Quit
  ${EndIf}
  ReadINIStr $INSTDIR "$PLUGINSDIR\result.ini" Result engine
  ReadINIStr $InstallID "$PLUGINSDIR\result.ini" Result id
FunctionEnd

Section "Uninstall"
  nsExec::ExecToStack '"$PLUGINSDIR\kw_install.exe" uninstall --target "$INSTDIR" --product "${PRODUCT}" --output "$PLUGINSDIR\result.ini"'
  Pop $0
  Pop $3
  DetailPrint "$3"
  ${If} $0 == 5
    IfSilent uninstall_failed
    UserInfo::GetAccountType
    Pop $2
    ${If} $2 != "Admin"
      MessageBox MB_ICONQUESTION|MB_YESNO "This game directory requires administrator access. Restart uninstall with administrator permissions?" IDNO uninstall_failed
      ExecShellWait "runas" "$INSTDIR\.kw-install\uninstall-${PRODUCT}.exe" "" SW_SHOWNORMAL $0
      SetErrorLevel $0
      Quit
    ${EndIf}
  ${EndIf}
  ${If} $0 != 0
uninstall_failed:
    ReadINIStr $1 "$PLUGINSDIR\result.ini" Result error
    IfSilent +2
      MessageBox MB_ICONSTOP|MB_OK "$1"
    SetErrorLevel $0
    Abort
  ${EndIf}
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\KWNative-${PRODUCT}-$InstallID"
  Delete "$INSTDIR\.kw-install\uninstall-${PRODUCT}.exe"
  SetErrorLevel 0
SectionEnd
