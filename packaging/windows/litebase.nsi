!include "MUI2.nsh"
!include "EnvVarUpdate.nsh"

!ifndef PRODUCT_VERSION
!define PRODUCT_VERSION "0.1.0"
!endif

!ifndef OUTPUT
!define OUTPUT "litebase-setup.exe"
!endif

!define PRODUCT_NAME "Litebase"
!define PRODUCT_PUBLISHER "Litebase"
!define PRODUCT_WEB_SITE "https://github.com/Iitebase/Litebase"

Name "${PRODUCT_NAME}"
OutFile "${OUTPUT}"
InstallDir "$PROGRAMFILES64\Litebase"
RequestExecutionLevel admin

!define MUI_ICON "assets\litebase-icon.ico"
!define MUI_UNICON "assets\litebase-icon.ico"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "assets\litebase-banner.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP "assets\litebase-dialog.bmp"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "Core" SEC01
  SetOutPath "$INSTDIR"
  File "litebase.exe"
  File "README.md"

  CreateDirectory "$INSTDIR\docs"
  SetOutPath "$INSTDIR\docs"
  File /r "docs\*.*"

  CreateDirectory "$INSTDIR\assets"
  SetOutPath "$INSTDIR\assets"
  File "assets\litebase-logo.png"
  File "assets\litebase-logo-bg.png"
  File "assets\litebase-icon.ico"
  File "assets\litebase-banner.bmp"
  File "assets\litebase-dialog.bmp"

  CreateDirectory "$SMPROGRAMS\Litebase"
  CreateShortCut "$SMPROGRAMS\Litebase\Litebase CLI.lnk" "$INSTDIR\litebase.exe"

  WriteUninstaller "$INSTDIR\Uninstall.exe"

  ${EnvVarUpdate} $0 "PATH" "A" "HKLM" "$INSTDIR"
SectionEnd

Section "Uninstall"
  Delete "$INSTDIR\litebase.exe"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\Uninstall.exe"

  RMDir /r "$INSTDIR\docs"
  RMDir /r "$INSTDIR\assets"

  Delete "$SMPROGRAMS\Litebase\Litebase CLI.lnk"
  RMDir "$SMPROGRAMS\Litebase"

  ${EnvVarUpdate} $0 "PATH" "R" "HKLM" "$INSTDIR"

  RMDir "$INSTDIR"
SectionEnd
