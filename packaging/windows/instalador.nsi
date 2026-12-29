; Instalador de DonArt Comics Maker. Lo llama scripts/instalador-windows.sh.
; Se instala para el usuario actual: no pide permisos de administrador.
Unicode true
!include MUI2.nsh
!include FileFunc.nsh
!define NOMBRE "DonArt Comics Maker"
!define EXE "donart-comics-maker.exe"
!define CLAVE "Software\Microsoft\Windows\CurrentVersion\Uninstall\DonArtComicsMaker"
Name "${NOMBRE}"
OutFile "${SALIDA}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\${NOMBRE}"
InstallDirRegKey HKCU "Software\Donatellatech\${NOMBRE}" "Carpeta"
SetCompressor /SOLID lzma
ManifestDPIAware true
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${NOMBRE}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "${NOMBRE}"
VIAddVersionKey "CompanyName" "Donatellatech"
VIAddVersionKey "LegalCopyright" "(c) 2026 Carlos N. Perez Montenegro (Donatellatech). MIT"
!define MUI_ICON "${ICONO}"
!define MUI_UNICON "${ICONO}"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${ORIGEN}\LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Spanish"
!insertmacro MUI_LANGUAGE "Italian"
LangString TIPO ${LANG_ENGLISH} "DonArt comic"
LangString TIPO ${LANG_SPANISH} "Cómic de DonArt"
LangString TIPO ${LANG_ITALIAN} "Fumetto di DonArt"
LangString ABIERTO ${LANG_ENGLISH} "${NOMBRE} is open. Close it and try again."
LangString ABIERTO ${LANG_SPANISH} "${NOMBRE} está abierto. Ciérralo y vuelve a intentarlo."
LangString ABIERTO ${LANG_ITALIAN} "${NOMBRE} è aperto. Chiudilo e riprova."
LangString OCUPADA ${LANG_ENGLISH} "That folder has other files. Choose an empty folder or a new one."
LangString OCUPADA ${LANG_SPANISH} "Esa carpeta tiene otros archivos. Elige una vacía o una nueva."
LangString OCUPADA ${LANG_ITALIAN} "Quella cartella contiene altri file. Scegline una vuota o nuova."

; Un ejecutable abierto no se puede abrir para escribir.
!macro CERRADO
  ${If} ${FileExists} "$INSTDIR\${EXE}"
    ClearErrors
    FileOpen $0 "$INSTDIR\${EXE}" a
    ${If} ${Errors}
      MessageBox MB_OK|MB_ICONEXCLAMATION "$(ABIERTO)" /SD IDOK
      Abort
    ${EndIf}
    FileClose $0
  ${EndIf}
!macroend
; Solo lo que pone el instalador; si en la carpeta hay algo más, se queda.
!macro QUITAR
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\donart-comics-maker.exe"
  Delete "$INSTDIR\donart-cli.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\*.md"
  RMDir /r "$INSTDIR\library"
  RMDir /r "$INSTDIR\lib"
  RMDir /r "$INSTDIR\share"
!macroend

Section
  ; Al quitar una versión se borran carpetas: nunca en una que no sea del programa.
  ${IfNot} ${FileExists} "$INSTDIR\${EXE}"
    ${DirState} "$INSTDIR" $1
    ${If} $1 == 1
      MessageBox MB_OK|MB_ICONEXCLAMATION "$(OCUPADA)" /SD IDOK
      Abort
    ${EndIf}
  ${EndIf}
  !insertmacro CERRADO
  !insertmacro QUITAR
  SetOutPath "$INSTDIR"
  File /r "${ORIGEN}\*.*"
  WriteUninstaller "$INSTDIR\desinstalar.exe"
  CreateShortcut "$SMPROGRAMS\${NOMBRE}.lnk" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "Software\Donatellatech\${NOMBRE}" "Carpeta" "$INSTDIR"
  WriteRegStr HKCU "Software\Classes\.comic\OpenWithProgids" "DonArt.Comic" ""
  WriteRegStr HKCU "Software\Classes\DonArt.Comic" "" "$(TIPO)"
  WriteRegStr HKCU "Software\Classes\DonArt.Comic\DefaultIcon" "" "$INSTDIR\${EXE},0"
  WriteRegStr HKCU "Software\Classes\DonArt.Comic\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
  WriteRegStr HKCU "${CLAVE}" "DisplayName" "${NOMBRE}"
  WriteRegStr HKCU "${CLAVE}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${CLAVE}" "Publisher" "Donatellatech"
  WriteRegStr HKCU "${CLAVE}" "URLInfoAbout" "https://donatellatech.com/DonArtComics"
  WriteRegStr HKCU "${CLAVE}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${CLAVE}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${CLAVE}" "UninstallString" '"$INSTDIR\desinstalar.exe"'
  WriteRegStr HKCU "${CLAVE}" "QuietUninstallString" '"$INSTDIR\desinstalar.exe" /S'
  WriteRegDWORD HKCU "${CLAVE}" "NoModify" 1
  WriteRegDWORD HKCU "${CLAVE}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${CLAVE}" "EstimatedSize" $0
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

; Los cómics y la biblioteca propia del usuario no se tocan.
Section "Uninstall"
  !insertmacro CERRADO
  !insertmacro QUITAR
  Delete "$INSTDIR\desinstalar.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${NOMBRE}.lnk"
  DeleteRegKey HKCU "${CLAVE}"
  DeleteRegKey HKCU "Software\Classes\DonArt.Comic"
  DeleteRegValue HKCU "Software\Classes\.comic\OpenWithProgids" "DonArt.Comic"
  DeleteRegKey HKCU "Software\Donatellatech\${NOMBRE}"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
