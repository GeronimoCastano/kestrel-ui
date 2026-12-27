; Installer for one packaged app. windows_cross.sh runs it inside build/windows/dist with
; NAME (folder and program), TITLE, VERSION, ASSOCIATIONS (the macros associations.py wrote) and
; optionally ICON and SIGN, a command that signs the file named last.
Unicode true
; Sharp text on high-resolution displays, where Windows would otherwise stretch the window.
ManifestDPIAware true
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "${ASSOCIATIONS}"
Name "${TITLE}"
OutFile "${NAME}-windows-x64-setup.exe"
RequestExecutionLevel user
; The folder is fixed, so removing it whole on uninstall takes nothing of the user's.
InstallDir "$LOCALAPPDATA\Programs\${TITLE}"
SetCompressor /SOLID lzma
!ifdef SIGN
!uninstfinalize '${SIGN} "%1"'
!finalize '${SIGN} "%1"'
!endif
!ifdef ICON
!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!endif
!define MUI_FINISHPAGE_RUN "$INSTDIR\${NAME}.exe"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!define UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\${TITLE}"

; An app that updates itself runs this installer with /S /UPDATE and exits. Windows locks a running
; program, so wait until its file can be written, for 60 seconds at most.
Var Tries
Function .onInit
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/UPDATE" $1
    IfErrors ready
    StrCpy $Tries 0
wait:
    IfFileExists "$INSTDIR\${NAME}.exe" 0 ready
    ClearErrors
    FileOpen $2 "$INSTDIR\${NAME}.exe" a
    IfErrors busy
    FileClose $2
    Goto ready
busy:
    IntOp $Tries $Tries + 1
    IntCmp $Tries 240 0 +2 0
    Quit
    Sleep 250
    Goto wait
ready:
    ClearErrors
FunctionEnd

Function .onInstSuccess
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/RELAUNCH" $1
    IfErrors done
    Exec '"$INSTDIR\${NAME}.exe"'
done:
FunctionEnd

Section
    SetOutPath "$INSTDIR"
    File /r "${NAME}\*"
    WriteUninstaller "$INSTDIR\uninstall.exe"
    CreateShortcut "$SMPROGRAMS\${TITLE}.lnk" "$INSTDIR\${NAME}.exe"
    WriteRegStr HKCU "${UNINSTALL}" "DisplayName" "${TITLE}"
    WriteRegStr HKCU "${UNINSTALL}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${UNINSTALL}" "DisplayIcon" "$INSTDIR\${NAME}.exe"
    WriteRegStr HKCU "${UNINSTALL}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegDWORD HKCU "${UNINSTALL}" "NoModify" 1
    WriteRegDWORD HKCU "${UNINSTALL}" "NoRepair" 1
    !insertmacro REGISTER
SectionEnd

; Settings and history live in the user's AppData folder and stay.
Section "Uninstall"
    Delete "$SMPROGRAMS\${TITLE}.lnk"
    RMDir /r "$INSTDIR"
    !insertmacro UNREGISTER
    DeleteRegKey HKCU "${UNINSTALL}"
SectionEnd
