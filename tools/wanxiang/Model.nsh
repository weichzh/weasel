; The pinned asset is distributed next to the installer, not compressed into it.
!include "${WEASEL_PERSONAL_DATA}\..\Payload.nsh"
!include StrFunc.nsh
${StrCase}
${StrRep}
${StrStr}
!define WANXIANG_MODEL "wanxiang-lts-zh-hans.gram"

!macro CheckWanxiangModelAt source
  Push $R8
  Push $R9
  StrCpy $R9 -1
  ClearErrors
  FileOpen $R8 "${source}" r
  ${IfNot} ${Errors}
    FileSeek $R8 0 END $R9
    FileClose $R8
  ${EndIf}
  ${If} $R9 != ${WANXIANG_MODEL_BYTES}
    SetErrorLevel 2
    MessageBox MB_OK|MB_ICONSTOP "请将完整的 ${WANXIANG_MODEL} 放在安装程序旁边。" /SD IDOK
    Abort
  ${EndIf}
  nsExec::ExecToStack '"$SYSDIR\certutil.exe" -hashfile "${source}" SHA256'
  Pop $R8
  Pop $R9
  ${StrCase} $R9 $R9 "L"
  ${StrRep} $R9 $R9 " " ""
  ${StrStr} $R9 $R9 "${WANXIANG_MODEL_SHA256}"
  ${If} $R8 != 0
  ${OrIf} $R9 == ""
    SetErrorLevel 2
    MessageBox MB_OK|MB_ICONSTOP "语法模型校验失败，请使用此版本配套的离线文件。" /SD IDOK
    Abort
  ${EndIf}
  Pop $R9
  Pop $R8
!macroend

!macro CheckWanxiangModel
  !insertmacro CheckWanxiangModelAt "$EXEDIR\${WANXIANG_MODEL}"
!macroend

!macro InstallWanxiangModelFrom source
  Push $R8
  ; CopyFileW + same-directory atomic replacement. Keep the old model on copy failure.
  System::Call 'kernel32::CopyFileW(w "${source}", w "$OUTDIR\${WANXIANG_MODEL}.pending", i 0) i .s'
  Pop $R8
  ${If} $R8 != 0
    System::Call 'kernel32::MoveFileExW(w "$OUTDIR\${WANXIANG_MODEL}.pending", w "$OUTDIR\${WANXIANG_MODEL}", i 9) i .s'
    Pop $R8
  ${EndIf}
  ${If} $R8 == 0
    Delete "$OUTDIR\${WANXIANG_MODEL}.pending"
    SetErrorLevel 3
    MessageBox MB_OK|MB_ICONSTOP "无法写入语法模型：$OUTDIR\${WANXIANG_MODEL}" /SD IDOK
    Abort
  ${EndIf}
  Pop $R8
!macroend

!macro InstallWanxiangSharedFrom source
  SetOutPath "$INSTDIR\data"
  !insertmacro InstallWanxiangFiles
  SetOutPath "$INSTDIR\data"
  !insertmacro InstallWanxiangModelFrom "${source}"
!macroend

!macro InstallWanxiangShared
  !insertmacro InstallWanxiangSharedFrom "$EXEDIR\${WANXIANG_MODEL}"
!macroend
