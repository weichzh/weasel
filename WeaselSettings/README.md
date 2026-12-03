# 小狼毫设置中心

首次打开时，先选你实际使用的双拼键位，再点「应用」。设置中心会启用万象，保留仍有源文件的已选方案及其顺序。日常可用 Ctrl+Tab 切换「输入与键位」「外观」「词与短语」。

如果旧安装启用了新共享包没有提供的方案，应用前会列出将停用和将保留的方案。拒绝迁移不会写盘。确认后，设置中心在用户目录保存原清单 `schema-list.weasel-settings-1.bak.yaml`；已有 `default.custom.yaml` 时，还会按字节备份到 `default.custom.yaml.weasel-settings-1.bak`（编号按需递增）。要恢复旧方案，先补齐方案及其依赖，再参照备份合并 `schema_list`，避免覆盖迁移后修改的其他设置。

## 更新个人词表

在「词与短语」页，可以按词条或编码的一部分搜索，读音也可以不输声调。选中一行后点击「编辑所选」，或按 F2，即可修改词条、编码或读音、权重。按 Enter 或点击「存入草稿」保留修改，按 Esc 或点击「取消编辑」放弃本次编辑。草稿在点击窗口下方的「应用」后才会写入并重新部署。

添加时先选词类，新词的默认权重为 100。需要批量添加时，先选词类再导入。导入接受 UTF-8 的 `.tsv` 或带 `---`、`...` 词库头的独立 Rime `.dict.yaml`。每行三列，用 Tab 分隔：**词条、编码、整数权重**（1–9999999）。不要写 TSV 列标题。Rime 词库头须有 `name`；若声明 `columns`，顺序须为 `text, code, weight`。导入只读取当前文件中的词条，不追踪 `import_tables`。

- **固定短语**：例如 `邮箱<Tab>yx<Tab>100`，编码是实际按下的键，只接受小写字母和分号。
- **按读音输入**：例如 `李小明<Tab>li xiao ming<Tab>1000`，用空格分隔全拼音节。接受带调拼音；无调拼音按万象字表补齐。使用时仍按所选双拼键位输入。

添加或导入时，同一词类下词条和编码都相同才更新权重。编辑若与另一条记录重复，设置中心会提示冲突并保留两条原记录。导入遇到格式或音节错误会指出行号，整次导入不进入草稿。移除所选只编辑个人词表，不替换上游短语或学习库。

## 构建与验收

改设置页面时，在普通 PowerShell 进入仓库根目录。安装 Xmake 和带 C++ 工具集、ATL、Windows SDK 的 Visual Studio 或 Build Tools 后，直接运行：

```powershell
xmake build WeaselSettings
```

x64 电脑默认生成 `build/windows/x64/release/WeaselSettings.exe`。要编译 32 位，先运行 `xmake f -a x86`，再运行同一条构建命令；用 `xmake f -a x64` 切回。构建只需要仓库内的代码，包括 [librime 的公共 C API 头文件](https://github.com/rime/librime/blob/1.18.0/src/rime_api.h)，不需要下载引擎或模型。

**只看设置界面**，给新程序传入已经准备好的万象共享目录和一个独立的测试用户目录。例如，已有个人版构建缓存时：

```powershell
$shared = & .\tools\wanxiang\Prepare.ps1 -Offline
xmake run WeaselSettings /workspace "$shared" "$PWD\build\my-trial"
```

**要点「应用」并试打**，还需同架构的个人版部署器和 librime。已有完整个人版构建时，可将它们放在新程序旁，再运行上述预览命令：

```powershell
Copy-Item .\output\WeaselDeployer.exe, .\output\rime.dll .\build\windows\x64\release
```

32 位用 `output/Win32` 中的两个文件，放到 `build/windows/x86/release`。隔离模式只向指定的测试用户目录部署；不要指向日用用户目录。

**随安装包构建**时仍使用 MSBuild。开发者 PowerShell 中的对应命令如下，产物分别是 `output/WeaselSettings.exe` 和 `output/Win32/WeaselSettings.exe`：

```powershell
msbuild weasel.sln /t:WeaselSettings /p:Configuration=Release /p:Platform=x64
msbuild weasel.sln /t:WeaselSettings /p:Configuration=Release /p:Platform=Win32
```

日用安装读取同目录的 `data` 和小狼毫用户目录，应用时调用同目录的 `WeaselDeployer.exe /deploy`。隔离验收使用 `/workspace` 时只调用 `/deploy-to`。

`test/TestWeaselSettings.ps1 -Platform x64` 和 `-Platform Win32` 用同架构的部署器、librime 1.18.0 验证迁移、词表、上下文调频和编译后的外观。`test/TestWeaselSettingsGui.ps1` 驱动设置窗口，验证取消、拒绝迁移及确认迁移后的真实部署，截图在脚本打印的隔离目录中。脚本还会验证筛选后编辑和移除、重开后读取已保存的词条，以及取消后词库原文不变。

部署失败时草稿保留，窗口显示失败原因并提供「重试」。设置中心会尝试还原本次写入的源配置；方案、外观编译或服务重连失败时，部署器可能已部分更新缓存。隔离模式的部署日志位于用户目录的 `logs`。

## 在「外观」里试打

首次先在「输入与键位」选择双拼并应用。日常设置中心留在窗口中，可以直接切到「外观」；交互安装中的首次向导应用成功后会关闭。未部署万象时试打框不可用。

点击试打框，输入你已应用的双拼码。例如用小鹤输入 `nihc`，按空格上屏「你好」。按候选标签对应的键或点击候选，上屏结果会保留完整原文；万象默认用 `-`、`=` 翻页，按 Esc 取消当次输入。候选保持打开时可以修改配色、字号、间距或排列，方便直接对比。

试打读取已部署的万象方案和编译词表，使用独立的 Rime 会话和小狼毫正式候选窗口。会话不读取或写入日常 UserDB，临时学习不带回日常输入。切页、关闭或开始应用时结束会话并清空上屏结果。试打不会把文字发送到其他程序。

在可交互的 Windows 桌面上运行 `test/TestWeaselSettingsGui.ps1 -Trial`，可在新隔离目录验收小鹤、编辑后的固定短语、第二页选词、改肤和长短语上屏。如需整窗截图，构建时加上 `/p:WeaselTrialCapture=true`，运行脚本时再加 `-TrialCapture`。截图保留实际像素尺寸，日志中的 DPI 192 对应 200% 缩放。

YAML 编辑使用静态编入的 [LibYAML 0.2.5](https://github.com/yaml/libyaml/releases/tag/0.2.5) 定位语法节点，保留未修改片段的原文。许可证位于 `vendor/libyaml/License`。
