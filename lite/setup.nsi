; The setup file of Subdio Lite. It installs for the signed-in user only, so it
; needs no administrator, and it asks nothing.

Unicode true
SetCompressor /SOLID lzma
Name "Subdio Lite"
OutFile "build\Subdio_Lite_${VERSION}_setup.exe"
InstallDir "$LOCALAPPDATA\Subdio Lite"
RequestExecutionLevel user
ManifestSupportedOS all
ManifestDPIAware true
Icon "app.ico"
UninstallIcon "app.ico"
BrandingText " "
ShowInstDetails nevershow
ShowUninstDetails nevershow
AutoCloseWindow true
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Subdio Lite"
VIAddVersionKey "FileDescription" "Subdio Lite setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" " "

!define LISTED "Software\Microsoft\Windows\CurrentVersion\Uninstall\Subdio Lite"

Page instfiles
UninstPage instfiles

; Asks a running copy to close and waits until it has.
!macro CLOSE_APP
    IfFileExists "$INSTDIR\subdio-lite.exe" 0 +2
    ExecWait '"$INSTDIR\subdio-lite.exe" --quit'
!macroend

Section
    !insertmacro CLOSE_APP
    SetOutPath "$INSTDIR"
    File "build\subdio-lite.exe"
    WriteUninstaller "$INSTDIR\uninstall.exe"
    CreateShortcut "$SMPROGRAMS\Subdio Lite.lnk" "$INSTDIR\subdio-lite.exe"
    CreateShortcut "$DESKTOP\Subdio Lite.lnk" "$INSTDIR\subdio-lite.exe"
    WriteRegStr HKCU "${LISTED}" "DisplayName" "Subdio Lite"
    WriteRegStr HKCU "${LISTED}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${LISTED}" "DisplayIcon" "$INSTDIR\subdio-lite.exe"
    WriteRegStr HKCU "${LISTED}" "Publisher" "Subdio"
    WriteRegStr HKCU "${LISTED}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${LISTED}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
    WriteRegDWORD HKCU "${LISTED}" "EstimatedSize" 260
    WriteRegDWORD HKCU "${LISTED}" "NoModify" 1
    WriteRegDWORD HKCU "${LISTED}" "NoRepair" 1
    IfSilent +2
    Exec '"$INSTDIR\subdio-lite.exe"'
SectionEnd

Section Uninstall
    !insertmacro CLOSE_APP
    Delete "$INSTDIR\subdio-lite.exe"
    Delete "$INSTDIR\uninstall.exe"
    RMDir "$INSTDIR"
    Delete "$SMPROGRAMS\Subdio Lite.lnk"
    Delete "$DESKTOP\Subdio Lite.lnk"
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Subdio Lite"
    DeleteRegKey HKCU "${LISTED}"
    MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "Also remove your name, weather key and saved readings?" /SD IDNO IDNO kept
    Delete "$APPDATA\app.subdio.lite\*.txt"
    Delete "$APPDATA\app.subdio.lite\new.tmp"
    RMDir "$APPDATA\app.subdio.lite"
    kept:
SectionEnd
