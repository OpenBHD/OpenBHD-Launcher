Unicode true
ManifestDPIAware true
RequestExecutionLevel user
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!include "x64.nsh"

Name "OpenBHD Launcher"
OutFile "OpenBHD-Setup-x64.exe"
InstallDir "$LOCALAPPDATA\Programs\OpenBHD-Launcher"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenBHD-Launcher"

!insertmacro MUI_PAGE_LICENSE "OpenBHD-Launcher\LICENSE"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "This launcher requires 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

Section "Launcher"
  SetShellVarContext current
  SetRegView 64
  SetOutPath "$INSTDIR"
  File "OpenBHD-Launcher\OpenBHD.exe"
  File "OpenBHD-Launcher\Borderless.exe"
  File "OpenBHD-Launcher\README.md"
  File "OpenBHD-Launcher\PACKAGING.md"
  File "OpenBHD-Launcher\LICENSE"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\OpenBHD Launcher.lnk" "$INSTDIR\OpenBHD.exe"
  WriteRegStr HKCU "${KEY}" "DisplayName" "OpenBHD Launcher"
  WriteRegStr HKCU "${KEY}" "Publisher" "OpenBHD"
  WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\OpenBHD.exe"
  WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  SetRegView 64
  Delete "$SMPROGRAMS\OpenBHD Launcher.lnk"
  Delete "$INSTDIR\OpenBHD.exe"
  Delete "$INSTDIR\Borderless.exe"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\PACKAGING.md"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${KEY}"
SectionEnd
