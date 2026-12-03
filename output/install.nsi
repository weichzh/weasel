; weasel installation script
!include FileFunc.nsh
!include LogicLib.nsh
!include MUI2.nsh
!include x64.nsh
!include winVer.nsh

Unicode true
SetCompressor /SOLID lzma

!ifdef WEASEL_PERSONAL_DATA
!include "..\tools\wanxiang\Model.nsh"
!endif

;--------------------------------
; General

!ifndef WEASEL_VERSION
!define WEASEL_VERSION 0.1.0
!endif

!ifndef WEASEL_BUILD
!define WEASEL_BUILD 0
!endif

!ifdef WEASEL_PERSONAL_DATA
!define WEASEL_ROOT $INSTDIR\weasel-personal
!else
!define WEASEL_ROOT $INSTDIR\weasel-${WEASEL_VERSION}
!endif
!define REG_UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Weasel"

; The name of the installer
!ifdef WEASEL_PERSONAL_DATA
!define WANXIANG_PRODUCT_NAME "小狼毫 · 万象"
Name "${WANXIANG_PRODUCT_NAME} ${WEASEL_VERSION}"
!ifndef PERSONAL_INSTALLER_OUT
!define PERSONAL_INSTALLER_OUT "archives\weasel-wanxiang-${PRODUCT_VERSION}-installer.exe"
!endif
OutFile "${PERSONAL_INSTALLER_OUT}"
!else
Name "小狼毫 ${WEASEL_VERSION}"
OutFile "archives\weasel-${PRODUCT_VERSION}-installer.exe"
!endif

VIProductVersion "${WEASEL_VERSION}.${WEASEL_BUILD}"
!ifdef WEASEL_PERSONAL_DATA
VIAddVersionKey /LANG=2052 "ProductName" "${WANXIANG_PRODUCT_NAME}"
VIAddVersionKey /LANG=2052 "FileDescription" "${WANXIANG_PRODUCT_NAME}"
VIAddVersionKey /LANG=2052 "ProductVersion" "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=2052 "FileVersion" "${WEASEL_VERSION}.${WEASEL_BUILD}"
!else
VIAddVersionKey /LANG=2052 "ProductName" "小狼毫"
VIAddVersionKey /LANG=2052 "FileVersion" "${WEASEL_VERSION}"
VIAddVersionKey /LANG=2052 "FileDescription" "小狼毫輸入法"
!endif
VIAddVersionKey /LANG=2052 "Comments" "Powered by RIME | 中州韻輸入法引擎"
VIAddVersionKey /LANG=2052 "CompanyName" "式恕堂"
VIAddVersionKey /LANG=2052 "LegalCopyright" "Copyleft RIME Developers"

!define MUI_ICON ..\resource\weasel.ico


; Request application privileges for Windows Vista
RequestExecutionLevel admin

;--------------------------------

; Pages

!insertmacro MUI_PAGE_LICENSE "..\LICENSE.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

;--------------------------------

; Languages

!insertmacro MUI_LANGUAGE "TradChinese"
LangString DISPLAYNAME ${LANG_TRADCHINESE} "小狼毫輸入法"
LangString LNKFORMANUAL ${LANG_TRADCHINESE} "【小狼毫】說明書"
LangString LNKFORSETTING ${LANG_TRADCHINESE} "【小狼毫】輸入法設定"
LangString LNKFORDICT ${LANG_TRADCHINESE} "【小狼毫】用戶詞典管理"
LangString LNKFORSYNC ${LANG_TRADCHINESE} "【小狼毫】用戶資料同步"
LangString LNKFORDEPLOY ${LANG_TRADCHINESE} "【小狼毫】重新部署"
LangString LNKFORSERVER ${LANG_TRADCHINESE} "小狼毫算法服務"
LangString LNKFORUSERFOLDER ${LANG_TRADCHINESE} "【小狼毫】用戶文件夾"
LangString LNKFORAPPFOLDER ${LANG_TRADCHINESE} "【小狼毫】程序文件夾"
LangString LNKFORUPDATER ${LANG_TRADCHINESE} "【小狼毫】檢查新版本"
LangString LNKFORSETUP ${LANG_TRADCHINESE} "【小狼毫】安裝選項"
LangString LNKFORUNINSTALL ${LANG_TRADCHINESE} "卸載小狼毫"
LangString CONFIRMATION ${LANG_TRADCHINESE} "安裝前，請先卸載舊版本的小狼毫。$\n$\n按下「確定」移除舊版本，按下「取消」放棄本次安裝。"
LangString SYSTEMVERSIONNOTOK ${LANG_TRADCHINESE} "您的系统不被支持，最低系統要求:Windows 8.1!"
LangString AUTOCHKUPDATE ${LANG_TRADCHINESE} "自動檢查版本更新？"

!insertmacro MUI_LANGUAGE "SimpChinese"
LangString DISPLAYNAME ${LANG_SIMPCHINESE} "小狼毫输入法"
LangString LNKFORMANUAL ${LANG_SIMPCHINESE} "【小狼毫】说明书"
LangString LNKFORSETTING ${LANG_SIMPCHINESE} "【小狼毫】输入法设定"
LangString LNKFORDICT ${LANG_SIMPCHINESE} "【小狼毫】用户词典管理"
LangString LNKFORSYNC ${LANG_SIMPCHINESE} "【小狼毫】用户资料同步"
LangString LNKFORDEPLOY ${LANG_SIMPCHINESE} "【小狼毫】重新部署"
LangString LNKFORSERVER ${LANG_SIMPCHINESE} "小狼毫算法服务"
LangString LNKFORUSERFOLDER ${LANG_SIMPCHINESE} "【小狼毫】用户文件夹"
LangString LNKFORAPPFOLDER ${LANG_SIMPCHINESE} "【小狼毫】程序文件夹"
LangString LNKFORUPDATER ${LANG_SIMPCHINESE} "【小狼毫】检查新版本"
LangString LNKFORSETUP ${LANG_SIMPCHINESE} "【小狼毫】安装选项"
LangString LNKFORUNINSTALL ${LANG_SIMPCHINESE} "卸载小狼毫"
LangString CONFIRMATION ${LANG_SIMPCHINESE} '安装前，请先卸载旧版本的小狼毫。$\n$\n点击 "确定" 移除旧版本，或点击 "取消" 放弃本次安装。'
LangString SYSTEMVERSIONNOTOK ${LANG_SIMPCHINESE} "您的系統不被支持，最低系统要求:Windows 8.1!"
LangString AUTOCHKUPDATE ${LANG_SIMPCHINESE} "自动检查版本更新？"

!insertmacro MUI_LANGUAGE "English"
LangString DISPLAYNAME ${LANG_ENGLISH} "Weasel"
LangString LNKFORMANUAL ${LANG_ENGLISH} "Weasel Manual"
LangString LNKFORSETTING ${LANG_ENGLISH} "Weasel Settings"
LangString LNKFORDICT ${LANG_ENGLISH} "Weasel Dictionary Manager"
LangString LNKFORSYNC ${LANG_ENGLISH} "Weasel Sync User Profile"
LangString LNKFORDEPLOY ${LANG_ENGLISH} "Weasel Deploy"
LangString LNKFORSERVER ${LANG_ENGLISH} "Weasel Server"
LangString LNKFORUSERFOLDER ${LANG_ENGLISH} "Weasel User Folder"
LangString LNKFORAPPFOLDER ${LANG_ENGLISH} "Weasel App Folder"
LangString LNKFORUPDATER ${LANG_ENGLISH} "Weasel Check for Updates"
LangString LNKFORSETUP ${LANG_ENGLISH} "Weasel Installation Preference"
LangString LNKFORUNINSTALL ${LANG_ENGLISH} "Uninstall Weasel"
LangString CONFIRMATION ${LANG_ENGLISH} "Before installation, please uninstall the old version of Weasel.$\n$\nPress 'OK' to remove the old version, or 'Cancel' to abort installation."
LangString SYSTEMVERSIONNOTOK ${LANG_ENGLISH} "Your system not supported, minimium system required: Windows 8.1!"
LangString AUTOCHKUPDATE ${LANG_ENGLISH} "Automatically check for updates?"

;--------------------------------

Function .onInit
!ifdef WEASEL_PERSONAL_DATA
  ; Validate the offline bundle before touching any earlier installation.
  ${IfNot} ${AtLeastBuild} 17763
    SetErrorLevel 2
    MessageBox MB_OK|MB_ICONSTOP "${WANXIANG_PRODUCT_NAME}需要 Windows 10 1809 或更高版本。" /SD IDOK
    Abort
  ${EndIf}
  !insertmacro CheckWanxiangModel
  ${If} ${IsNativeARM64}
    SetErrorLevel 2
    MessageBox MB_OK|MB_ICONSTOP "此安装包仅包含 x86 和 x64 输入法组件。" /SD IDOK
    Abort
  ${EndIf}
!endif
  ; if not version >= 8.1, quit and MessageBox(if not silent)
  ${IfNot} ${AtLeastWin8.1}
    IfSilent toquit
    MessageBox MB_OK '$(SYSTEMVERSIONNOTOK)'
toquit:
    Quit
  ${EndIf}

  ReadRegStr $R0 HKLM "Software\Rime\Weasel" "InstallDir"
  StrCmp $R0 "" 0 skip
  ; The default installation directory
  ; install x64 build for NativeARM64_WINDOWS11 and NativeAMD64_WINDOWS11
  ${If} ${AtLeastWin11} ; Windows 11 and above
    ${If} ${IsNativeARM64}
      StrCpy $INSTDIR "$PROGRAMFILES64\Rime"
    ${ElseIf} ${IsNativeAMD64}
      StrCpy $INSTDIR "$PROGRAMFILES64\Rime"
    ${Else}
      StrCpy $INSTDIR "$PROGRAMFILES\Rime"
    ${Endif}
  ; install x64 build for NativeAMD64_BELLOW_WINDOWS11
  ${Else} ; Windows 10 or bellow
    ${If} ${IsNativeAMD64}
      StrCpy $INSTDIR "$PROGRAMFILES64\Rime"
    ${Else}
      StrCpy $INSTDIR "$PROGRAMFILES\Rime"
    ${Endif}
  ${Endif}
skip:
  ReadRegStr $R0 HKLM \
  "Software\Microsoft\Windows\CurrentVersion\Uninstall\Weasel" \
  "UninstallString"
  StrCmp $R0 "" done

  StrCpy $0 "Upgrade"
  IfSilent uninst 0
!ifdef WEASEL_PERSONAL_DATA
  MessageBox MB_OKCANCEL|MB_ICONINFORMATION "继续安装${WANXIANG_PRODUCT_NAME}？当前输入服务将暂时停止。原用户目录和词库会保留。" IDOK uninst
!else
  MessageBox MB_OKCANCEL|MB_ICONINFORMATION "$(CONFIRMATION)" IDOK uninst
!endif
  Abort

uninst:
  ; Backup data directory from previous installation, user files may exist
  ReadRegStr $R1 HKLM SOFTWARE\Rime\Weasel "WeaselRoot"
  StrCmp $R1 "" invalid_previous_install
  IfFileExists "$R1\WeaselServer.exe" 0 invalid_previous_install
!ifdef WEASEL_PERSONAL_DATA
  ; Do not stop the active IME while the wizard can still be cancelled.
  GoTo done
!else
  IfFileExists $R1\data\*.* 0 call_uninstaller
  CreateDirectory $TEMP\weasel-backup
  CopyFiles $R1\data\*.* $TEMP\weasel-backup

call_uninstaller:
  ExecWait '"$R1\WeaselServer.exe" /quit'
  ; Keep TSF profiles during upgrades so Windows does not add a default IME.
  ; Remove registry keys
  DeleteRegKey HKLM SOFTWARE\Rime
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Weasel"
  ; don't redirect on 64 bit system for auto run setting
  ${If} ${IsNativeARM64}
    SetRegView 64
  ${ElseIf} ${IsNativeAMD64}
    SetRegView 64
  ${Endif}
  DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "WeaselServer"
  ; recover back to 32bit view
  SetRegView 32
  ; Remove files and uninstaller
  Delete  "$R1\data\opencc\*.*"
  Delete  "$R1\data\*.*"
  Delete  "$R1\*.*"
  RMDir   "$R1\data\opencc"
  RMDir   "$R1\data"
  RMDir   "$R1"
  SetShellVarContext all
  Delete  "$SMPROGRAMS\$(DISPLAYNAME)\*.*"
  RMDir  "$SMPROGRAMS\$(DISPLAYNAME)"
  ; Prompt reboot
  SetRebootFlag true
  Sleep 800
  GoTo done
!endif

invalid_previous_install:
  SetErrorLevel 1
  MessageBox MB_OK|MB_ICONSTOP "找不到原安装目录或服务程序，已停止升级。" /SD IDOK
  Abort
done:
FunctionEnd

; Registry key to check for directory (so if you install again, it will
; overwrite the old one automatically)
InstallDirRegKey HKLM "Software\Rime\Weasel" "InstallDir"

; The stuff to install
!ifdef PERSONAL_BIN64
!define FRONT64 "${PERSONAL_BIN64}\"
!define FRONT32 "${PERSONAL_BIN32}\"
!define SETUPDIR "${PERSONAL_BIN32}\"
!else
!define FRONT64 ""
!define FRONT32 "Win32\"
!define SETUPDIR ""
!endif

!macro FrontendFiles prefix
  File "${prefix}WeaselDeployer.exe"
  File "${prefix}WeaselServer.exe"
  File "${prefix}rime.dll"
!ifdef WEASEL_PERSONAL_DATA
  File "${prefix}WeaselSettings.exe"
!else
  File "${prefix}WinSparkle.dll"
!endif
!macroend

Section "Weasel"

  SectionIn RO

!ifdef WEASEL_PERSONAL_DATA
  ${If} $0 == "Upgrade"
    ReadRegStr $R1 HKLM SOFTWARE\Rime\Weasel "WeaselRoot"
    IfFileExists "$R1\WeaselServer.exe" +2 0
    Abort "找不到原输入服务，未开始升级。"
    ExecWait '"$R1\WeaselServer.exe" /quit'
    SetShellVarContext all
    Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORUPDATER).lnk"
  ${EndIf}
!endif

  ; Write the new installation path into the registry
  ; redirect on 64 bit system
  ; HKLM SOFTWARE\WOW6432Node\Rime\Weasel "InstallDir" "$INSTDIR"
  WriteRegStr HKLM SOFTWARE\Rime\Weasel "InstallDir" "$INSTDIR"

  ; Reset INSTDIR for the new version
  StrCpy $INSTDIR "${WEASEL_ROOT}"
!ifdef WEASEL_PERSONAL_DATA
  ; Early personal builds used a versioned directory. Keep using it, including
  ; its data.previous-* history, across the change to independent versioning.
  ${If} $0 == "Upgrade"
  ${AndIf} ${FileExists} "$R1\WeaselSettings.exe"
  ${AndIf} ${FileExists} "$R1\data\wanxiang-attribution.txt"
    StrCpy $INSTDIR "$R1"
  ${EndIf}
!endif

  ; Do not launch the old server again after removing its dependencies.
  ${If} $0 != "Upgrade"
    IfFileExists "$INSTDIR\WeaselServer.exe" 0 +2
    ExecWait '"$INSTDIR\WeaselServer.exe" /quit'
  ${EndIf}

!ifdef WEASEL_PERSONAL_DATA
  SetOverwrite on
!else
  SetOverwrite try
!endif
  ; Set output path to the installation directory.
  SetOutPath $INSTDIR

!ifndef WEASEL_PERSONAL_DATA
  IfFileExists $TEMP\weasel-backup\*.* 0 program_files
  CreateDirectory $INSTDIR\data
  CopyFiles $TEMP\weasel-backup\*.* $INSTDIR\data
  RMDir /r $TEMP\weasel-backup

program_files:
!endif
  File "..\LICENSE.txt"
!ifdef WEASEL_PERSONAL_DATA
  File /oname=README.txt "..\PERSONAL.md"
  File "..\PersonalRelease.props"
  File /oname=LICENSE-libyaml.txt "..\WeaselSettings\vendor\libyaml\License"
!else
  File "README.txt"
  File "7-zip-license.txt"
  File "7z.dll"
  File "7z.exe"
  File "COPYING-curl.txt"
  File "curl.exe"
  File "curl-ca-bundle.crt"
  File "rime-install.bat"
  File "rime-install-config.bat"
!endif
  File "start_service.bat"
  File "stop_service.bat"
  File "${SETUPDIR}weasel.dll"
  ${If} ${RunningX64}
    File "${FRONT64}weaselx64.dll"
  ${EndIf}
!ifndef WEASEL_PERSONAL_DATA
  ${If} ${IsNativeARM64}
    File /nonfatal "weaselARM.dll"
    File /nonfatal "weaselARM64.dll"
    File /nonfatal "weaselARM64X.dll"
  ${EndIf}
!endif
  ; install x64 build for NativeARM64_WINDOWS11 and NativeAMD64_WINDOWS11
  ${If} ${AtLeastWin11} ; Windows 11 and above
    ${If} ${IsNativeARM64}
      !insertmacro FrontendFiles "${FRONT64}"
    ${ElseIf} ${IsNativeAMD64}
      !insertmacro FrontendFiles "${FRONT64}"
    ${Else}
      !insertmacro FrontendFiles "${FRONT32}"
    ${Endif}
  ; install x64 build for NativeAMD64_BELLOW_WINDOWS11
  ${Else} ; Windows 10 or bellow
    ${If} ${IsNativeAMD64}
      !insertmacro FrontendFiles "${FRONT64}"
    ${Else}
      !insertmacro FrontendFiles "${FRONT32}"
    ${Endif}
  ${Endif}

  File "${SETUPDIR}WeaselSetup.exe"
  File "${SETUPDIR}WeaselLanguageProfile.ps1"
  ; shared data files
!ifdef WEASEL_PERSONAL_DATA
  !insertmacro InstallWanxiangShared
!else
  SetOutPath $INSTDIR\data
  File "data\*.yaml"
  File /nonfatal "data\*.txt"
  File /nonfatal "data\*.gram"
  ; opencc data files
  SetOutPath $INSTDIR\data\opencc
  File "data\opencc\*.json"
  File "data\opencc\*.ocd*"
!endif

  SetOutPath $INSTDIR

  ; test /T flag for zh_TW locale
  StrCpy $R2 "/i"
  ${GetParameters} $R0
  ClearErrors
  ${GetOptions} $R0 "/S" $R1
  IfErrors +2 0
  StrCpy $R2 "/s"
  ${GetOptions} $R0 "/T" $R1
  IfErrors +2 0
  StrCpy $R2 "/t"

  ExecWait '"$INSTDIR\WeaselSetup.exe" $R2' $R3
!ifdef WEASEL_PERSONAL_DATA
  ${If} $R3 != 0
    SetErrorLevel 1
    Abort "Windows 输入法注册失败。"
  ${EndIf}
!endif

  ; Write the uninstall keys for Windows
!ifdef WEASEL_PERSONAL_DATA
  WriteRegStr HKLM "${REG_UNINST_KEY}" "DisplayName" "${WANXIANG_PRODUCT_NAME}"
  WriteRegStr HKLM "${REG_UNINST_KEY}" "Publisher" "个人构建"
  WriteRegStr HKLM "${REG_UNINST_KEY}" "DisplayVersion" "${PRODUCT_VERSION}"
!else
  WriteRegStr HKLM "${REG_UNINST_KEY}" "DisplayName" "$(DISPLAYNAME)"
  WriteRegStr HKLM "${REG_UNINST_KEY}" "Publisher" "式恕堂"
  WriteRegStr HKLM "${REG_UNINST_KEY}" "DisplayVersion" "${WEASEL_VERSION}.${WEASEL_BUILD}"
!endif
  WriteRegStr HKLM "${REG_UNINST_KEY}" "DisplayIcon" '"$INSTDIR\WeaselServer.exe"'
  WriteRegStr HKLM "${REG_UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${REG_UNINST_KEY}" "URLInfoAbout" "https://rime.im/"
  WriteRegStr HKLM "${REG_UNINST_KEY}" "HelpLink" "https://rime.im/docs/"
  WriteRegDWORD HKLM "${REG_UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${REG_UNINST_KEY}" "NoRepair" 1
  WriteUninstaller "$INSTDIR\uninstall.exe"

!ifndef WEASEL_PERSONAL_DATA
  IfSilent deploy_silently
  ExecWait "$INSTDIR\WeaselDeployer.exe /install"
  GoTo deploy_done

  deploy_silently:
  ExecWait "$INSTDIR\WeaselDeployer.exe /deploy"
  deploy_done:
!endif

  ; don't redirect on 64 bit system for auto run setting
  ${If} ${IsNativeARM64}
    SetRegView 64
  ${ElseIf} ${IsNativeAMD64}
    SetRegView 64
  ${Endif}
  ; Write autorun key
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "WeaselServer" "$INSTDIR\WeaselServer.exe"
!ifdef WEASEL_PERSONAL_DATA
  StrCpy $R2 "/finish"
  IfSilent 0 +2
  StrCpy $R2 "/finish-quiet"
  ExecWait '"$INSTDIR\WeaselSetup.exe" $R2' $R3
  ${If} $R3 != 0
    DetailPrint "未能在桌面用户的会话中启动输入法。"
    IfSilent +2
    MessageBox MB_OK|MB_ICONEXCLAMATION "程序已安装。请用你的 Windows 帐号从开始菜单打开小狼毫服务和输入法设置。"
  ${EndIf}
!else
  Exec '"$INSTDIR\WeaselServer.exe"'
  IfSilent DisableAutoCheckUpdate
  MessageBox MB_YESNO|MB_ICONINFORMATION "$(AUTOCHKUPDATE)" IDYES EnableAutoCheckUpdate
  DisableAutoCheckUpdate:
  WriteRegStr HKCU "Software\Rime\Weasel\Updates" "CheckForUpdates" "0"
  GoTo end
  EnableAutoCheckUpdate:
  WriteRegStr HKCU "Software\Rime\Weasel\Updates" "CheckForUpdates" "1"
  end:
!endif

  ; Prompt reboot
  StrCmp $0 "Upgrade" 0 +2
  SetRebootFlag true

SectionEnd

; Optional section (can be disabled by the user)
Section "Start Menu Shortcuts"
  SetShellVarContext all
  CreateDirectory "$SMPROGRAMS\$(DISPLAYNAME)"
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORMANUAL).lnk" "$INSTDIR\README.txt"
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSETTING).lnk" "$INSTDIR\WeaselDeployer.exe" "" "$SYSDIR\shell32.dll" 21
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORDICT).lnk" "$INSTDIR\WeaselDeployer.exe" "/dict" "$SYSDIR\shell32.dll" 6
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSYNC).lnk" "$INSTDIR\WeaselDeployer.exe" "/sync" "$SYSDIR\shell32.dll" 26
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORDEPLOY).lnk" "$INSTDIR\WeaselDeployer.exe" "/deploy" "$SYSDIR\shell32.dll" 144
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSERVER).lnk" "$INSTDIR\WeaselServer.exe" "" "$INSTDIR\WeaselServer.exe" 0
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORUSERFOLDER).lnk" "$INSTDIR\WeaselServer.exe" "/userdir" "$SYSDIR\shell32.dll" 126
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORAPPFOLDER).lnk" "$INSTDIR\WeaselServer.exe" "/weaseldir" "$SYSDIR\shell32.dll" 19
!ifndef WEASEL_PERSONAL_DATA
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORUPDATER).lnk" "$INSTDIR\WeaselServer.exe" "/update" "$SYSDIR\shell32.dll" 13
!endif
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSETUP).lnk" "$INSTDIR\WeaselSetup.exe" "" "$SYSDIR\shell32.dll" 162
  CreateShortCut "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORUNINSTALL).lnk" "$INSTDIR\uninstall.exe" "" "$INSTDIR\uninstall.exe" 0

SectionEnd

;--------------------------------

; Uninstaller

Section "Uninstall"

!ifdef WEASEL_PERSONAL_DATA
  ReadRegStr $R1 HKLM SOFTWARE\Rime\Weasel "WeaselRoot"
  ${If} $R1 != $INSTDIR
    MessageBox MB_OK|MB_ICONEXCLAMATION "Windows 当前使用另一个小狼毫安装目录。请在系统的应用列表中管理当前版本。" /SD IDOK
    SetErrorLevel 1
    Abort
  ${EndIf}
!endif
  ExecWait '"$INSTDIR\WeaselServer.exe" /quit'

  ExecWait '"$INSTDIR\WeaselSetup.exe" /u'

  ; Remove registry keys
  DeleteRegKey HKLM SOFTWARE\Rime\Weasel
  DeleteRegKey /ifempty HKLM SOFTWARE\Rime
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Weasel"
  ; don't redirect on 64 bit system for auto run setting
  ${If} ${IsNativeARM64}
    SetRegView 64
  ${ElseIf} ${IsNativeAMD64}
    SetRegView 64
  ${Endif}
  DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "WeaselServer"

  ; Remove files and uninstaller
  SetOutPath $TEMP
!ifdef WEASEL_PERSONAL_DATA
  !insertmacro RemoveWanxiangFiles "$INSTDIR\data"
  Delete "$INSTDIR\weasel.dll"
  Delete "$INSTDIR\weaselx64.dll"
  Delete "$INSTDIR\rime.dll"
  Delete "$INSTDIR\WeaselServer.exe"
  Delete "$INSTDIR\WeaselDeployer.exe"
  Delete "$INSTDIR\WeaselSettings.exe"
  Delete "$INSTDIR\WeaselSetup.exe"
  Delete "$INSTDIR\WeaselLanguageProfile.ps1"
  Delete "$INSTDIR\start_service.bat"
  Delete "$INSTDIR\stop_service.bat"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\LICENSE-libyaml.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\PersonalRelease.props"
  Delete "$INSTDIR\uninstall.exe"
!else
  Delete  "$INSTDIR\data\opencc\*.*"
  Delete  "$INSTDIR\data\*.*"
  Delete  "$INSTDIR\*.*"
  RMDir  "$INSTDIR\data\opencc"
!endif
  RMDir  "$INSTDIR\data"
  RMDir  "$INSTDIR"
  SetShellVarContext all
!ifdef WEASEL_PERSONAL_DATA
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORMANUAL).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSETTING).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORDICT).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSYNC).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORDEPLOY).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSERVER).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORUSERFOLDER).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORAPPFOLDER).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORSETUP).lnk"
  Delete "$SMPROGRAMS\$(DISPLAYNAME)\$(LNKFORUNINSTALL).lnk"
!else
  Delete  "$SMPROGRAMS\$(DISPLAYNAME)\*.*"
!endif
  RMDir  "$SMPROGRAMS\$(DISPLAYNAME)"

  ; Prompt reboot
  SetRebootFlag true

SectionEnd
