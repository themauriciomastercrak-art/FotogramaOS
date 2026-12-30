; Instalador de Fotograma: por usuario, sin permisos de administrador.
; makensis -DORIGEN=<carpeta del programa> -DSALIDA=<Fotograma-Instalar.exe> -DVERSION=0.3.0 fotograma.nsi
Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"
Name "Fotograma"
OutFile "${SALIDA}"
InstallDir "$LOCALAPPDATA\Programs\Fotograma"
InstallDirRegKey HKCU "Software\Fotograma\Instalador" "Carpeta"
RequestExecutionLevel user
SetCompressor /SOLID lzma
BrandingText "Fotograma ${VERSION}"
!define UN "Software\Microsoft\Windows\CurrentVersion\Uninstall\Fotograma"
!define MUI_ICON "..\src\app\fotograma.ico"
!define MUI_UNICON "..\src\app\fotograma.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\Fotograma.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Abrir Fotograma"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Spanish"
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=0 "ProductName" "Fotograma"
VIAddVersionKey /LANG=0 "FileDescription" "Instalador de Fotograma"
VIAddVersionKey /LANG=0 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=0 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=0 "LegalCopyright" "GPL v3"
Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Fotograma necesita Windows de 64 bits."
    Abort
  ${EndIf}
FunctionEnd
!macro Cerrado un
Function ${un}Cerrado
  repetir:
  ClearErrors
  IfFileExists "$INSTDIR\Fotograma.exe" 0 listo
  FileOpen $0 "$INSTDIR\Fotograma.exe" a
  IfErrors 0 cerrar
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Fotograma está abierto. Guarda tu proyecto, ciérralo y pulsa Reintentar." /SD IDCANCEL IDRETRY repetir
  Abort
  cerrar:
  FileClose $0
  listo:
FunctionEnd
!macroend
!insertmacro Cerrado ""
!insertmacro Cerrado "un."
Section
  Call Cerrado
  ; Solo se borran las carpetas propias, nunca $INSTDIR entero: el usuario pudo elegir una carpeta con otras cosas.
  RMDir /r "$INSTDIR\motor"
  RMDir /r "$INSTDIR\recursos"
  SetOutPath "$INSTDIR"
  File /r "${ORIGEN}\*.*"
  WriteUninstaller "$INSTDIR\Desinstalar.exe"
  CreateShortcut "$SMPROGRAMS\Fotograma.lnk" "$INSTDIR\Fotograma.exe"
  CreateShortcut "$DESKTOP\Fotograma.lnk" "$INSTDIR\Fotograma.exe"
  WriteRegStr HKCU "Software\Fotograma\Instalador" "Carpeta" "$INSTDIR"
  WriteRegStr HKCU "Software\Classes\.fgproj" "" "Fotograma.Proyecto"
  WriteRegStr HKCU "Software\Classes\Fotograma.Proyecto" "" "Proyecto de Fotograma"
  WriteRegStr HKCU "Software\Classes\Fotograma.Proyecto\DefaultIcon" "" "$INSTDIR\Fotograma.exe,0"
  WriteRegStr HKCU "Software\Classes\Fotograma.Proyecto\shell\open\command" "" '"$INSTDIR\Fotograma.exe" "%1"'
  WriteRegStr HKCU "${UN}" "DisplayName" "Fotograma"
  WriteRegStr HKCU "${UN}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UN}" "DisplayIcon" "$INSTDIR\Fotograma.exe"
  WriteRegStr HKCU "${UN}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UN}" "UninstallString" '"$INSTDIR\Desinstalar.exe"'
  WriteRegStr HKCU "${UN}" "QuietUninstallString" '"$INSTDIR\Desinstalar.exe" /S'
  WriteRegDWORD HKCU "${UN}" "NoModify" 1
  WriteRegDWORD HKCU "${UN}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UN}" "EstimatedSize" $0
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
Section "Uninstall"
  Call un.Cerrado
  !include "${LISTA}"
  Delete "$INSTDIR\Desinstalar.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\Fotograma.lnk"
  Delete "$DESKTOP\Fotograma.lnk"
  DeleteRegKey HKCU "${UN}"
  DeleteRegKey HKCU "Software\Fotograma\Instalador"
  DeleteRegKey HKCU "Software\Classes\Fotograma.Proyecto"
  DeleteRegKey HKCU "Software\Classes\.fgproj"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
  MessageBox MB_YESNO|MB_ICONQUESTION "¿Borrar también los modelos de voz descargados? Tus proyectos y grabaciones no se tocan." /SD IDNO IDNO fin
  RMDir /r "$LOCALAPPDATA\Fotograma\Fotograma\modelos"
  fin:
SectionEnd
