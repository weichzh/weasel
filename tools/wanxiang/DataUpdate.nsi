; Data-only update. The Windows input profile, frontend binaries and personal
; dictionaries are not part of either directory swap.
Unicode true
SetCompressor /SOLID lzma
!include LogicLib.nsh
!include FileFunc.nsh
!include "Model.nsh"
!ifndef UPDATE_OUT
!define UPDATE_OUT "..\..\output\archives\wanxiang-base-${WANXIANG_PACKAGE_VERSION}-data.exe"
!endif
Name "万象 ${WANXIANG_PACKAGE_VERSION} · 资源更新"
OutFile "${UPDATE_OUT}"
VIProductVersion "${WANXIANG_FILE_VERSION}"
VIAddVersionKey /LANG=2052 "ProductName" "万象 Base 资源包"
VIAddVersionKey /LANG=2052 "ProductVersion" "${WANXIANG_PACKAGE_VERSION}"
VIAddVersionKey /LANG=2052 "FileVersion" "${WANXIANG_FILE_VERSION}"
VIAddVersionKey /LANG=2052 "FileDescription" "小狼毫个人版 · 万象资源更新"
VIAddVersionKey /LANG=2052 "LegalCopyright" "万象方案与模型：amzxyz 等，详见资源署名。"
Icon "..\..\resource\weasel.ico"
ShowInstDetails show
!ifdef TEST_APP_ROOT
RequestExecutionLevel user
!else
RequestExecutionLevel admin
!endif
Page instfiles

Var App
Var Stage
Var Previous
Var Restore
Var Restart
Var Model
Var MoveError

; /quit posts WM_QUIT. Its caller can return before an in-use model is
; unmapped, so wait for the actual directory operation, not a fixed pause.
!macro MoveResourceDirectory source target failure
  StrCpy $4 0
  ${Do}
    System::Call 'kernel32::MoveFileExW(w "${source}", w "${target}", i 0) i .r3 ?e'
    Pop $MoveError
    ${If} $3 != 0
      ${ExitDo}
    ${EndIf}
    ${If} $MoveError != 32
    ${AndIf} $MoveError != 5
      GoTo ${failure}
    ${EndIf}
    IntOp $4 $4 + 1
    ${If} $4 >= 80
      GoTo ${failure}
    ${EndIf}
    Sleep 100
  ${Loop}
!macroend

Function .onInit
!ifdef TEST_APP_ROOT
  StrCpy $App "${TEST_APP_ROOT}"
!else
  ReadRegStr $App HKLM SOFTWARE\Rime\Weasel "WeaselRoot"
  IfFileExists "$App\WeaselSettings.exe" 0 not_personal
  IfFileExists "$App\WeaselSetup.exe" 0 not_personal
  IfFileExists "$App\WeaselServer.exe" 0 not_personal
!endif
  StrCmp $App "" not_personal
  IfFileExists "$App\data\wanxiang-attribution.txt" 0 not_personal
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/restore" $1
  IfErrors update
  StrCpy $Restore 1
  GoTo confirmed
update:
  StrCpy $Model "$EXEDIR\${WANXIANG_MODEL}"
  IfFileExists "$Model" +2 0
  StrCpy $Model "$App\data\${WANXIANG_MODEL}"
  !insertmacro CheckWanxiangModelAt "$Model"
confirmed:
  Return
not_personal:
  SetErrorLevel 2
  MessageBox MB_OK|MB_ICONSTOP "找不到已安装的万象个人版。首次使用请运行个人版程序安装包。" /SD IDOK
  Abort
FunctionEnd

Function FinishService
!ifndef TEST_APP_ROOT
  ${If} $Restart == 1
    StrCpy $Restart 0
    StrCpy $0 "/finish-resources"
    IfSilent 0 +2
    StrCpy $0 "/finish-quiet"
    ExecWait '"$App\WeaselSetup.exe" $0' $1
    ${If} $1 != 0
      MessageBox MB_OK|MB_ICONEXCLAMATION "请在当前用户的开始菜单中打开小狼毫服务，并重新部署。" /SD IDOK
    ${EndIf}
  ${EndIf}
!endif
FunctionEnd

Function CleanStage
  ${If} $Stage != ""
    SetOutPath "$App"
    !insertmacro RemoveWanxiangFiles "$Stage\data"
    RMDir "$Stage\data"
    RMDir "$Stage"
  ${EndIf}
FunctionEnd

Function .onInstFailed
  Call CleanStage
  Call FinishService
FunctionEnd

Section
  StrCpy $0 0
  FindFirst $2 $1 "$App\data.previous-*"
  ${While} $1 != ""
    StrCpy $3 $1 "" 14
    IntOp $3 $3 + 0
    ${If} $1 == "data.previous-$3"
    ${AndIf} $3 > $0
      StrCpy $0 $3
    ${EndIf}
    FindNext $2 $1
  ${EndWhile}
  FindClose $2
  ${If} $Restore == 1
    StrCpy $Previous "$App\data.previous-$0"
    IfFileExists "$Previous\wanxiang-attribution.txt" +3 0
    SetErrorLevel 2
    Abort "没有可恢复的上一版公共资源。"
    MessageBox MB_OKCANCEL|MB_ICONQUESTION "恢复上一版万象资源并重新部署？个人词表不会被替换。" /SD IDOK IDOK proceed
  ${Else}
    IntOp $0 $0 + 1
    StrCpy $Previous "$App\data.previous-$0"
    MessageBox MB_OKCANCEL|MB_ICONQUESTION "更新万象方案、公共词库和模型？输入服务将短暂停止。当前资源会完整保留，个人配置和学习库不变。" /SD IDOK IDOK proceed
  ${EndIf}
  SetErrorLevel 1
  Abort
proceed:
  ClearErrors
  GetTempFileName $Stage "$App"
  IfErrors stage_failed
  Delete "$Stage"
  ClearErrors
  CreateDirectory "$Stage"
  IfErrors stage_failed
  ${If} $Restore != 1
    StrCpy $INSTDIR $Stage
    !insertmacro InstallWanxiangSharedFrom "$Model"
  ${EndIf}
  SetOutPath "$App"
!ifndef TEST_APP_ROOT
  ExecWait '"$App\WeaselServer.exe" /quit' $1
  StrCpy $Restart 1
!endif
  ${If} $Restore == 1
    ; Keep both versions: a second restore can reverse this choice.
    ClearErrors
    !insertmacro MoveResourceDirectory "$App\data" "$Stage\current" swap_failed
    !insertmacro MoveResourceDirectory "$Previous" "$App\data" restore_current
    !insertmacro MoveResourceDirectory "$Stage\current" "$Previous" preserved
  ${Else}
    ClearErrors
    !insertmacro MoveResourceDirectory "$App\data" "$Previous" swap_failed
    !insertmacro MoveResourceDirectory "$Stage\data" "$App\data" restore_previous
  ${EndIf}
  RMDir "$Stage"
  StrCpy $Stage ""
  DetailPrint "公共资源：$App\data"
  DetailPrint "上一版：$Previous"
  Call FinishService
  GoTo done
restore_current:
  ClearErrors
  Rename "$Stage\current" "$App\data"
  IfErrors preserved
  GoTo swap_failed
restore_previous:
  ClearErrors
  Rename "$Previous" "$App\data"
  IfErrors preserved
swap_failed:
  DetailPrint "切换公共资源失败（Windows 错误 $MoveError）。"
  FileOpen $1 "$TEMP\wanxiang-data-update.log" w
  FileWrite $1 "Windows error $MoveError: $App\data / $Previous$\r$\n"
  FileClose $1
  SetErrorLevel 3
  Abort "未完成切换（Windows 错误 $MoveError）。请关闭仍在使用公共资源的窗口，再重试。"
preserved:
  SetErrorLevel 4
  MessageBox MB_OK|MB_ICONSTOP "无法完成目录重命名。请保留下列目录以便恢复：$\n$App\data$\n$Previous$\n$Stage" /SD IDOK
  ; Do not discard either version or start a service against missing data.
  StrCpy $Stage ""
  StrCpy $Restart 0
  Abort
stage_failed:
  SetErrorLevel 3
  Abort "无法创建新的公共资源目录。"
done:
SectionEnd
