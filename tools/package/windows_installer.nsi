; Installer for one packaged app. windows_cross.sh runs it inside build/windows/dist with
; NAME (folder and program), TITLE, VERSION and optionally ICON.
Unicode true
!include "MUI2.nsh"
Name "${TITLE}"
OutFile "${NAME}-windows-x64-setup.exe"
RequestExecutionLevel user
; The folder is fixed, so removing it whole on uninstall takes nothing of the user's.
InstallDir "$LOCALAPPDATA\Programs\${TITLE}"
SetCompressor /SOLID lzma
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
SectionEnd

; Settings and history live in the user's AppData folder and stay.
Section "Uninstall"
    Delete "$SMPROGRAMS\${TITLE}.lnk"
    RMDir /r "$INSTDIR"
    DeleteRegKey HKCU "${UNINSTALL}"
SectionEnd
