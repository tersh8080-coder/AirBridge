; AirBridge PC - NSIS Installer Script
; Target: Windows 10 / 11 (x64)

!define PRODUCT_NAME "AirBridge PC"
!define PRODUCT_VERSION "1.1.0"
!define PRODUCT_PUBLISHER "AirBridge"
!define PRODUCT_DIR_REGKEY "Software\Microsoft\Windows\CurrentVersion\App Paths\AirBridge.exe"
!define PRODUCT_UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${PRODUCT_NAME}"

RequestExecutionLevel user
SetCompressor /SOLID lzma

Name "${PRODUCT_NAME} ${PRODUCT_VERSION}"
OutFile "dist\AirBridge_Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\AirBridge"
InstallDirRegKey HKCU "${PRODUCT_DIR_REGKEY}" ""
ShowInstDetails show
ShowUnInstDetails show

Icon "airbridge.ico"
UninstallIcon "airbridge.ico"

Section "MainSection" SEC01
  SetOutPath "$INSTDIR"
  SetOverwrite ifnewer
  File "/oname=AirBridge.exe" "dist\AirBridge_Portable.exe"
  File "airbridge.ico"
  File "README_WINDOWS.txt"

  CreateDirectory "$SMPROGRAMS\AirBridge"
  CreateShortcut "$SMPROGRAMS\AirBridge\AirBridge PC.lnk" "$INSTDIR\AirBridge.exe" "" "$INSTDIR\airbridge.ico" 0
  CreateShortcut "$SMPROGRAMS\AirBridge\Uninstall AirBridge.lnk" "$INSTDIR\Uninstall.exe" "" "$INSTDIR\Uninstall.exe" 0
  CreateShortcut "$DESKTOP\AirBridge PC.lnk" "$INSTDIR\AirBridge.exe" "" "$INSTDIR\airbridge.ico" 0

  WriteUninstaller "$INSTDIR\Uninstall.exe"

  WriteRegStr HKCU "${PRODUCT_DIR_REGKEY}" "" "$INSTDIR\AirBridge.exe"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "DisplayName" "$(^Name)"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "UninstallString" "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "DisplayIcon" "$INSTDIR\airbridge.ico"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "DisplayVersion" "${PRODUCT_VERSION}"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "Publisher" "${PRODUCT_PUBLISHER}"
SectionEnd

Section "Uninstall"
  Delete "$DESKTOP\AirBridge PC.lnk"
  Delete "$SMPROGRAMS\AirBridge\AirBridge PC.lnk"
  Delete "$SMPROGRAMS\AirBridge\Uninstall AirBridge.lnk"
  RMDir "$SMPROGRAMS\AirBridge"

  Delete "$INSTDIR\AirBridge.exe"
  Delete "$INSTDIR\airbridge.ico"
  Delete "$INSTDIR\README_WINDOWS.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"

  DeleteRegKey HKCU "${PRODUCT_UNINST_KEY}"
  DeleteRegKey HKCU "${PRODUCT_DIR_REGKEY}"
SectionEnd
