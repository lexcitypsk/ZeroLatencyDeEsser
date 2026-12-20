; ---------------------------------------------------------------------------
; Zero Latency De-Esser — Windows installer (VST3 x64)
;
; Installs ZeroLatencyDeEsser.vst3 into the system VST3 folder
;   C:\Program Files\Common Files\VST3
; (the location every Windows DAW scans by default), registers the plug-in in
; "Apps & features" and ships a proper uninstaller.
;
; Build:
;   makensis -DPLUGIN_SRC=<path to ZeroLatencyDeEsser.vst3> ZeroLatencyDeEsser.nsi
; ---------------------------------------------------------------------------

Unicode true

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"

!define APP_NAME      "Zero Latency De-Esser"
!define APP_VERSION   "1.0.0"
!define APP_PUBLISHER "CDXXXVI"
!define APP_URL       "https://github.com/lexcitypsk/ZeroLatencyDeEsser"
!define PLUGIN_DLL    "ZeroLatencyDeEsser.vst3"
!define UNINST_KEY    "Software\Microsoft\Windows\CurrentVersion\Uninstall\ZeroLatencyDeEsser"
!define UNINST_EXE    "Uninstall ZeroLatencyDeEsser.exe"

; Path to the built plug-in (a plain DLL named *.vst3).
!ifndef PLUGIN_SRC
  !define PLUGIN_SRC "..\..\build-win\VST3\ZeroLatencyDeEsser.vst3"
!endif

!ifndef OUT_FILE
  !define OUT_FILE "..\dist\ZeroLatencyDeEsser-${APP_VERSION}-windows-x64-setup.exe"
!endif

!ifndef LICENSE_FILE
  !define LICENSE_FILE "..\..\LICENSE"
!endif

Name "${APP_NAME} ${APP_VERSION}"
OutFile "${OUT_FILE}"
InstallDir "$COMMONFILES64\VST3"
InstallDirRegKey HKLM "${UNINST_KEY}" "InstallLocation"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "${APP_NAME} ${APP_VERSION} — ${APP_PUBLISHER}"

VIProductVersion "${APP_VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName"     "${APP_NAME}"
VIAddVersionKey /LANG=1033 "ProductVersion"  "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "CompanyName"     "${APP_PUBLISHER}"
VIAddVersionKey /LANG=1033 "FileDescription" "${APP_NAME} for Windows (VST3 x64) - installer"
VIAddVersionKey /LANG=1033 "FileVersion"     "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright"  "GPL-3.0"

; ---------------------------------------------------------------------------
; Look and feel
; ---------------------------------------------------------------------------
!define MUI_ICON "..\icon\CDXXXVI.ico"
!define MUI_UNICON "..\icon\CDXXXVI.ico"
!define MUI_ABORTWARNING
!define MUI_LICENSEPAGE_CHECKBOX
!define MUI_WELCOMEPAGE_TEXT "$(ZDES_WELCOME)"

!define MUI_FINISHPAGE_RUN "$WINDIR\explorer.exe"
!define MUI_FINISHPAGE_RUN_PARAMETERS "$INSTDIR"
!define MUI_FINISHPAGE_RUN_TEXT "$(ZDES_OPEN_FOLDER)"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!define MUI_FINISHPAGE_TEXT "$(ZDES_FINISH_HINT)"
!define MUI_FINISHPAGE_NOAUTOCLOSE

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${LICENSE_FILE}"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

; ---------------------------------------------------------------------------
; Languages
; ---------------------------------------------------------------------------
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Russian"

LangString ZDES_WELCOME      ${LANG_ENGLISH} "This will install ${APP_NAME} ${APP_VERSION} (VST3, 64-bit) into the shared VST3 plug-in folder, so every DAW on this computer can load it."
LangString ZDES_WELCOME      ${LANG_RUSSIAN} "Будет установлен ${APP_NAME} ${APP_VERSION} (VST3, 64-бит) в общую папку плагинов VST3 — плагин станет доступен во всех DAW на этом компьютере."

LangString ZDES_OPEN_FOLDER  ${LANG_ENGLISH} "Open the VST3 plug-in folder"
LangString ZDES_OPEN_FOLDER  ${LANG_RUSSIAN} "Открыть папку с плагином VST3"

LangString ZDES_NEED_X64     ${LANG_ENGLISH} "This plug-in is 64-bit only and requires 64-bit Windows."
LangString ZDES_NEED_X64     ${LANG_RUSSIAN} "Плагин выпускается только для 64-битной Windows."

LangString ZDES_DAWS_RUNNING ${LANG_ENGLISH} "These programs are running and can keep the plug-in file locked:"
LangString ZDES_DAWS_RUNNING ${LANG_RUSSIAN} "Запущены программы, которые могут блокировать файл плагина:"

LangString ZDES_CLOSE_HINT   ${LANG_ENGLISH} "Close them before continuing, otherwise the installer may fail. Continue anyway?"
LangString ZDES_CLOSE_HINT   ${LANG_RUSSIAN} "Закройте их перед продолжением, иначе установка может не удаться. Продолжить?"

LangString ZDES_WRITE_FAIL   ${LANG_ENGLISH} "Could not write the plug-in to:$\r$\n$INSTDIR$\r$\n$\r$\nClose your DAW and any plug-in scanner, then run the installer again. You can also choose another VST3 folder."
LangString ZDES_WRITE_FAIL   ${LANG_RUSSIAN} "Не удалось записать плагин в:$\r$\n$INSTDIR$\r$\n$\r$\nЗакройте DAW и сканер плагинов и запустите установщик снова. Можно также выбрать другую папку VST3."

LangString ZDES_FINISH_HINT  ${LANG_ENGLISH} "Done. Restart your DAW and rescan VST3 plug-ins. The plug-in is called “Zero-Latency De-Esser” (vendor: CDXXXVI) and lives in:$\r$\n$INSTDIR"
LangString ZDES_FINISH_HINT  ${LANG_RUSSIAN} "Готово. Перезапустите DAW и выполните повторное сканирование VST3. Плагин называется «Zero-Latency De-Esser» (разработчик: CDXXXVI) и находится в:$\r$\n$INSTDIR"

; ---------------------------------------------------------------------------
; Substring search: $R0 = haystack, $R1 = needle -> $R2 = 1 when found
; ---------------------------------------------------------------------------
Function SubstringFound
  StrCpy $R2 0
  StrCpy $R5 0
  StrLen $R3 $R1
  ${If} $R3 == 0
    StrCpy $R2 1
    Return
  ${EndIf}
  zdes_scan:
    StrCpy $R4 $R0 $R3 $R5
    StrCmp $R4 "" zdes_scan_done
    StrCmp $R4 $R1 zdes_scan_found
    IntOp $R5 $R5 + 1
    Goto zdes_scan
  zdes_scan_found:
    StrCpy $R2 1
  zdes_scan_done:
FunctionEnd

!macro DAW_CHECK TOKEN LABEL
  StrCpy $R1 "${TOKEN}"
  Call SubstringFound
  ${If} $R2 == 1
    StrCpy $R9 "$R9  • ${LABEL}$\r$\n"
  ${EndIf}
!macroend

; Fills $R9 with hosts that may lock the plug-in while it is installed.
Function CheckRunningDaws
  StrCpy $R9 ""
  nsExec::ExecToStack 'cmd /C tasklist /NH 2>NUL'
  Pop $0
  Pop $R0
  ${If} $R0 == ""
    Return
  ${EndIf}

  !insertmacro DAW_CHECK "Ableton Live.exe"     "Ableton Live"
  !insertmacro DAW_CHECK "Cubase"               "Steinberg Cubase"
  !insertmacro DAW_CHECK "Nuendo"               "Steinberg Nuendo"
  !insertmacro DAW_CHECK "WaveLab"              "Steinberg WaveLab"
  !insertmacro DAW_CHECK "Studio One"           "PreSonus Studio One"
  !insertmacro DAW_CHECK "reaper.exe"           "REAPER"
  !insertmacro DAW_CHECK "Bitwig"               "Bitwig Studio"
  !insertmacro DAW_CHECK "FL64.exe"             "FL Studio"
  !insertmacro DAW_CHECK "FL.exe"               "FL Studio"
  !insertmacro DAW_CHECK "audition.exe"         "Adobe Audition"
  !insertmacro DAW_CHECK "Resolve.exe"          "DaVinci Resolve"
  !insertmacro DAW_CHECK "Samplitude"           "MAGIX Samplitude"
  !insertmacro DAW_CHECK "Renoise.exe"          "Renoise"

  ${If} $R9 != ""
    MessageBox MB_YESNO|MB_ICONEXCLAMATION "$(ZDES_DAWS_RUNNING)$\r$\n$R9$\r$\n$(ZDES_CLOSE_HINT)" IDYES zdes_daw_ok
    Abort
    zdes_daw_ok:
  ${EndIf}
FunctionEnd

; ---------------------------------------------------------------------------
Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "$(ZDES_NEED_X64)"
    Abort
  ${EndIf}

  ; Language selection (skipped for silent installs).
  IfSilent zdes_init_silent
    !insertmacro MUI_LANGDLL_DISPLAY
    Goto zdes_init_done
  zdes_init_silent:
    StrCpy $LANGUAGE 1033
  zdes_init_done:
FunctionEnd

Function un.onInit
  !insertmacro MUI_UNGETLANGUAGE
FunctionEnd

; ---------------------------------------------------------------------------
Section "-ZeroLatencyDeEsser"
  Call CheckRunningDaws

  SetOutPath "$INSTDIR"
  ClearErrors
  File "/oname=${PLUGIN_DLL}" "${PLUGIN_SRC}"
  IfErrors zdes_write_failed zdes_write_ok

  zdes_write_failed:
    MessageBox MB_ICONSTOP "$(ZDES_WRITE_FAIL)"
    Abort

  zdes_write_ok:
    WriteUninstaller "$INSTDIR\${UNINST_EXE}"

    WriteRegStr   HKLM "${UNINST_KEY}" "DisplayName"     "${APP_NAME}"
    WriteRegStr   HKLM "${UNINST_KEY}" "DisplayVersion"  "${APP_VERSION}"
    WriteRegStr   HKLM "${UNINST_KEY}" "Publisher"       "${APP_PUBLISHER}"
    WriteRegStr   HKLM "${UNINST_KEY}" "URLInfoAbout"    "${APP_URL}"
    WriteRegStr   HKLM "${UNINST_KEY}" "DisplayIcon"     "$INSTDIR\${UNINST_EXE}"
    WriteRegStr   HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr   HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\${UNINST_EXE}"'
    WriteRegStr   HKLM "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\${UNINST_EXE}" /S'
    WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1

    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    IntFmt $0 "0x%08X" $0
    WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

; ---------------------------------------------------------------------------
Section "Uninstall"
  Delete "$INSTDIR\${PLUGIN_DLL}"
  Delete "$INSTDIR\${UNINST_EXE}"
  ; Removes the folder only when it is empty, so other plug-ins survive.
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "${UNINST_KEY}"
SectionEnd
