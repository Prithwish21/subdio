; Makes the setup files of Subdio and, with /DLITE, of Subdio Lite. It installs for the
; signed-in user only, so it needs no administrator. window.dll shows what happens; /S keeps
; it out of sight, and /D=folder at the end chooses another folder.

Unicode true
SetCompressor /SOLID lzma
!addplugindir /x86-unicode "build"
!include "LogicLib.nsh"

!ifdef LITE
    !define /ifndef NAME "Subdio Lite"
    !define EXE "subdio-lite.exe"
    !define /ifndef DATA "app.subdio.lite"
    !define /ifndef FILES "..\lite\build"
    !define TAKES "0.2 MB"
    !define ICON "..\lite\app.ico"
!else
    !define /ifndef NAME "Subdio"
    !define EXE "subdio.exe"
    !define /ifndef DATA "app.subdio.desktop"
    !define /ifndef FILES "..\src-tauri\target\release"
    !define TAKES "4 MB"
    !define ICON "..\src-tauri\icons\icon.ico"
    !include "WinVer.nsh"
    !include "x64.nsh"
    !include "Win\COM.nsh"
    !include "Win\Propkey.nsh"
!endif

!getdllversion "${FILES}\${EXE}" V
!define VERSION "${V1}.${V2}.${V3}"
!define LISTED "Software\Microsoft\Windows\CurrentVersion\Uninstall\${NAME}"
!define AT_SIGN_IN "Software\Microsoft\Windows\CurrentVersion\Run"

Name "${NAME}"
!searchreplace FILE_NAME "${NAME}" " " "_"
OutFile "build\${FILE_NAME}_setup.exe" ; Without the version, so that links to the latest one keep working.
InstallDir "$LOCALAPPDATA\${NAME}"
InstallDirRegKey HKCU "${LISTED}" "InstallLocation" ; Where it is already.
RequestExecutionLevel user
ManifestSupportedOS all
ManifestDPIAware true
Icon "${ICON}"
UninstallIcon "${ICON}"
BrandingText " "
ShowInstDetails nevershow
ShowUninstDetails nevershow
AutoCloseWindow true
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${NAME}"
VIAddVersionKey "FileDescription" "${NAME} setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" " "

Var Old  ; The version that is installed already, or nothing.
Var Icon ; Whether to put an icon on the desktop.
Var Data ; Whether to remove the user's data as well.

!macro CLOSE_APP
    !ifdef LITE
        ${If} ${FileExists} "$INSTDIR\${EXE}"
            ExecWait '"$INSTDIR\${EXE}" --quit' ; Returns once the running one has ended.
        ${EndIf}
    !else
        window::quit "$INSTDIR\${EXE}"
    !endif
!macroend

; Windows shows notifications only for programs whose icon in the Start menu carries a name.
; The steps come from Tauri's installer (MIT or Apache-2.0).
!macro NAME_SHORTCUT file name
    !insertmacro ComHlpr_CreateInProcInstance ${CLSID_ShellLink} ${IID_IShellLink} r0 ""
    ${If} $0 P<> 0
        ${IUnknown::QueryInterface} $0 '("${IID_IPersistFile}",.r1)'
        ${If} $1 P<> 0
            Push "${file}"
            ${IPersistFile::Load} $1 '(s, ${STGM_READWRITE})'
            ${IUnknown::QueryInterface} $0 '("${IID_IPropertyStore}",.r2)'
            ${If} $2 P<> 0
                System::Call 'Oleaut32::SysAllocString(w "${name}") p.r3'
                System::Call '*${SYSSTRUCT_PROPERTYKEY}(${PKEY_AppUserModel_ID})p.r4'
                System::Call '*${SYSSTRUCT_PROPVARIANT}(${VT_BSTR},,&i${NSIS_PTR_SIZE} $3)p.r5'
                ${IPropertyStore::SetValue} $2 '($4,$5)'
                System::Call 'Oleaut32::SysFreeString(p r3)'
                System::Free $4
                System::Free $5
                ${IPropertyStore::Commit} $2 ""
                ${IUnknown::Release} $2 ""
                Push "${file}"
                ${IPersistFile::Save} $1 '(s,1)'
            ${EndIf}
            ${IUnknown::Release} $1 ""
        ${EndIf}
        ${IUnknown::Release} $0 ""
    ${EndIf}
!macroend

Function .onInit
    ReadRegStr $Old HKCU "${LISTED}" "DisplayVersion"
    StrCpy $Icon 1
    ${If} $Old != ""
    ${AndIfNot} ${FileExists} "$DESKTOP\${NAME}.lnk"
        StrCpy $Icon 0 ; Whoever has removed the icon doesn't want it back.
    ${EndIf}
    ${If} ${Silent}
        Return
    ${EndIf}

    window::open "${NAME} setup" 42 100
    !ifndef LITE
        ${IfNot} ${AtLeastWin10}
        ${OrIfNot} ${RunningX64}
            window::ask "Not for this PC" "Subdio needs 64-bit Windows 10 or 11. Subdio Lite runs on this one." "" 0 "Close"
            window::close
            Quit
        ${EndIf}
    !endif
    ${If} $Old == ""
        window::ask "${NAME}" "Version ${VERSION}, ${TAKES}, installed just for you." "Icon on the desktop" $Icon "Install"
    ${ElseIf} $Old == "${VERSION}"
        window::ask "${NAME}" "Version ${VERSION} is already here. Installing it again repairs it, and your settings stay." "Icon on the desktop" $Icon "Install again"
    ${Else}
        window::ask "${NAME} ${VERSION}" "You have version $Old. Your settings and readings stay." "Icon on the desktop" $Icon "Update"
    ${EndIf}
    Pop $Icon
    ${If} $Icon == "closed"
        window::close
        Quit
    ${EndIf}
    window::work "Installing"
    SetSilent silent ; From here on the window shows how far it is.
FunctionEnd

!ifndef LITE
; Windows 11 always has WebView2, and almost every Windows 10 does.
Section
    ReadRegStr $0 HKLM "SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}" "pv"
    ReadRegStr $1 HKCU "SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}" "pv"
    ${DoWhile} "$0$1" == ""
        window::work "Getting WebView2 from Microsoft, which Windows is missing. This can take some minutes."
        window::progress 5
        StrCpy $0 failed
        window::fetch "https://go.microsoft.com/fwlink/p/?LinkId=2124703" "$PLUGINSDIR\webview2.exe"
        Pop $1
        ${If} $1 == "ok"
            window::progress 15
            ExecWait '"$PLUGINSDIR\webview2.exe" /silent /install' $0
        ${EndIf}
        ${If} $0 == 0
            window::work "Installing"
            ${ExitDo}
        ${EndIf}
        window::progress 0
        window::ask "WebView2 is missing" "Subdio needs this part of Windows, and downloading it didn't work. Check your internet connection." "" 0 "Try again"
        Pop $0
        ${If} $0 == "closed"
            window::close
            SetErrorLevel 1
            Quit
        ${EndIf}
        StrCpy $0 ""
        StrCpy $1 ""
    ${Loop}
SectionEnd
!endif

Section "Files" FILES_SECTION
    ${Do}
        window::progress 20
        !insertmacro CLOSE_APP
        SetOutPath "$INSTDIR"
        SetOverwrite try
        ClearErrors
        File "${FILES}\${EXE}"
        !if /FileExists "${FILES}\WebView2Loader.dll"
            File "${FILES}\WebView2Loader.dll" ; Only some compilers need it.
        !endif
        ${IfNot} ${Errors}
            ${ExitDo}
        ${EndIf}
        window::progress 0
        window::ask "That didn't work" "A file in $INSTDIR couldn't be replaced. Close ${NAME} and try again." "" 0 "Try again"
        Pop $0
        ${If} $0 == "closed"
            window::close
            SetErrorLevel 1
            Quit
        ${EndIf}
        window::work "Installing"
    ${Loop}
    window::progress 60
    WriteUninstaller "$INSTDIR\uninstall.exe"
    CreateShortcut "$SMPROGRAMS\${NAME}.lnk" "$INSTDIR\${EXE}"
    ${If} $Icon == 1
        CreateShortcut "$DESKTOP\${NAME}.lnk" "$INSTDIR\${EXE}"
    ${EndIf}
    !ifndef LITE
        !insertmacro NAME_SHORTCUT "$SMPROGRAMS\${NAME}.lnk" "${DATA}"
        ; What the setup before 0.3.1 has left.
        DeleteRegKey HKCU "Software\subdio\${NAME}"
        DeleteRegKey /ifempty HKCU "Software\subdio"
        DeleteRegValue HKCU "${LISTED}" "MainBinaryName"
    !endif
    window::progress 80
    WriteRegStr HKCU "${LISTED}" "DisplayName" "${NAME}"
    WriteRegStr HKCU "${LISTED}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${LISTED}" "DisplayIcon" "$INSTDIR\${EXE}"
    WriteRegStr HKCU "${LISTED}" "Publisher" "Subdio"
    WriteRegStr HKCU "${LISTED}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${LISTED}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${LISTED}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
    SectionGetSize ${FILES_SECTION} $0
    WriteRegDWORD HKCU "${LISTED}" "EstimatedSize" $0
    WriteRegDWORD HKCU "${LISTED}" "NoModify" 1
    WriteRegDWORD HKCU "${LISTED}" "NoRepair" 1
    window::progress 100
    window::ask "${NAME} is ready" "You also find it in the Start menu." "" 0 "Open ${NAME}"
    Pop $0
    window::close
    ${If} $0 != "closed"
        SetOutPath "$INSTDIR"
        Exec '"$INSTDIR\${EXE}"'
    ${EndIf}
SectionEnd

Function un.onInit
    StrCpy $Data 0
    ${If} ${Silent}
        Return
    ${EndIf}
    window::open "Remove ${NAME}" 100 0
    window::ask "Remove ${NAME}?" "The program and its icons will be removed." "My name, key and readings too" 0 "Remove"
    Pop $Data
    ${If} $Data == "closed"
        window::close
        Quit
    ${EndIf}
    window::work "Removing"
    SetSilent silent
FunctionEnd

Section Uninstall
    window::progress 20
    !insertmacro CLOSE_APP
    Delete "$INSTDIR\${EXE}"
    !ifndef LITE
        Delete "$INSTDIR\WebView2Loader.dll"
        RMDir /r "$LOCALAPPDATA\${DATA}" ; What WebView2 keeps for itself.
    !endif
    Delete "$INSTDIR\uninstall.exe"
    RMDir "$INSTDIR"
    window::progress 60
    Delete "$SMPROGRAMS\${NAME}.lnk"
    Delete "$DESKTOP\${NAME}.lnk"
    DeleteRegValue HKCU "${AT_SIGN_IN}" "${NAME}"
    DeleteRegKey HKCU "${LISTED}"
    ${If} $Data == 1
        !ifdef LITE
            Delete "$APPDATA\${DATA}\*.txt"
            Delete "$APPDATA\${DATA}\new.tmp"
            RMDir "$APPDATA\${DATA}"
        !else
            RMDir /r "$APPDATA\${DATA}"
        !endif
        StrCpy $1 "Nothing of it is left on this PC."
    ${Else}
        StrCpy $1 "Your settings are still here, in case you come back."
    ${EndIf}
    window::progress 100
    window::ask "${NAME} is gone" $1 "" 0 "Close"
    Pop $0
    window::close
SectionEnd
