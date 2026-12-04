# 小狼毫 · 万象

## 第一次用：选自己的双拼键位

把程序安装包 `weasel-wanxiang-<程序版本>-installer.exe` 和 `wanxiang-lts-zh-hans.gram` 放在同一文件夹，双击安装程序。两个文件配套使用，安装时无需联网。适用于 Windows 10 1809 或更新版本的 x64、x86 电脑。

小狼毫 · 万象沿用小狼毫的 Windows 输入法身份。已有小狼毫时，安装会替换现有输入法，不会在语言栏添加第二个小狼毫选项。旧版 `weasel-personal-*-installer.exe` 装好的万象可用新包原地升级，原安装目录和用户目录继续使用。如有手写配置和积累多年的词库，可先从托盘打开用户文件夹，退出输入服务，再复制一份备份。

打开托盘「设置」，在「输入方案 → 万象键位与学习」中选平时使用的键位，例如小鹤双拼、自然码或微软双拼，点击「应用」。这里使用万象 Base，不需要辅助码。按 **Win + 空格** 切到小狼毫；小鹤键位可以用 `nihc` 试打「你好」。默认一页六项，`7/8/9/0` 留给万象筛声调。

从旧版迁移时，如果以前勾选的方案在新包里找不到，设置中心会列出缺少哪些方案。确认后才停用这些项，并在用户目录备份原清单；其他可用方案仍保留。若当前仍在用原方案，在中文输入状态按 **Ctrl + 反引号**，选「万象拼音」。

## 调成顺手的样子

- **外观**：可随 Windows 切换浅色「纸白」和深色「墨夜」，或固定使用其中一种。在试打框输入双拼，再调整字号、横竖排或候选间距，看到的就是日用的候选窗。按空格或点击候选即可试上屏；试打不写入日常学习词库。
- **词与短语**：要用 `yx` 打出自己的邮箱地址，选「固定短语」，填入地址和 `yx`；要按读音打人名，选「按读音输入」，例如给「李小明」填 `li xiao ming`。多个词可以从本地词表导入。已有词条可以搜索，选中后按 **F2** 修改。点「应用」才写入并部署。
- **上下文学习**：开启后，万象会根据本机相邻词的用法，在你下次敲码时调整候选顺序。整句输入另由离线语法模型打分；两者都不用上传输入内容，也不会在你上屏后自动弹出下一个词。

只改外观时，点击「应用」会刷新候选窗，不重新部署输入方案。资源包附带公共词表和内置键位的拼写索引；选择小鹤等内置键位时，小狼毫会复用匹配的索引。修改了词典或拼写规则也可以照常应用，不匹配的索引由 librime 重新编译。

方案、公共词库和模型在程序的 `data` 目录。个人补丁、个人词表和学习库在托盘「用户文件夹」指向的位置，默认是 `%APPDATA%\Rime`。不要用整包方案覆盖这个目录，尤其要保留 `wanxiang.userdb` 和 `context_reorder.userdb`。

## 只更新万象，不重装输入法

退出设置里的试打，运行 `wanxiang-base-18.2.1-r1-data.exe`。已安装的模型版本匹配时，不必再下载；采用不同版本的模型时，把新模型放在更新包旁边。更新包会短暂停止输入服务，把原来的公共资源完整保留为程序目录里的 `data.previous-1`（以后编号递增），切到新资源，再为当前桌面用户部署。程序和个人词库不随之替换。

需要撤回这次更新时，在更新包所在目录运行以下命令；恢复时不需要模型文件。

```powershell
.\wanxiang-base-18.2.1-r1-data.exe /restore
```

## 从源代码构建

建议把仓库放在较短的路径，例如 `E:\Code\weasel`，然后在仓库根目录运行。路径过深可能导致 Boost 在生成链接响应文件时失败。编译需要 Xmake、带 v143 C++ 工具集和 ATL 的 Visual Studio 或 Build Tools、Windows SDK，以及 PowerShell 7；制作安装包还需要 NSIS 3。

```powershell
xmake                      # 增量编译当前配置的架构，等同于 xmake build
xmake build WeaselSettings  # 只编译设置中心及其构建依赖
xmake test -g unit         # 运行无需万象资源的单元测试
xmake test SettingsTests/integration # 验证隔离部署与设置
xmake dist                 # 编译 x86、x64，制作离线安装套件
xmake dist --offline       # 用本地依赖和万象资源缓存制作完整套件
xmake dist --data-only     # 只制作资源更新包，不编译程序；可与 --offline 合用
```

日常构建首次自动准备当前架构的 Boost 1.84.0 和预编译 librime SDK，不准备万象数据，也不制作安装包。用 `xmake f -a x86` 或 `xmake f -a x64` 切换架构。只编译设置中心不需要 Boost、librime DLL 或万象模型；改完后重复运行同一命令即可。[隔离预览与试打](WeaselSettings/README.md#构建与验收)另行启动。

旧脚本的 `xmake dist --compile-only` 保留兼容，不作为日常入口。

Release 程序按架构输出到 `build/windows/x64/release` 或 `build/windows/x86/release`；完整打包的安装包、独立资源更新包和配套模型在 `output/archives`。要在断网电脑首次打完整包，把 `boost_1_84_0.7z`、`rime-1.18.0-Windows-msvc-x86.7z` 和 `rime-1.18.0-Windows-msvc-x64.7z` 放到 `deps/`，把万象 Base 压缩包 `rime-wanxiang-base.zip` 和模型放到 `build/wanxiang/cache/`，再运行 `xmake dist --offline`。

设置和资源测试使用当前 Xmake 架构；测试 x86 前运行 `xmake f -a x86`。完整打包后，运行 `xmake f --package_tests=y` 和 `xmake test ReleaseTests/versions`，核对两种架构和两个安装包的版本。需要核对其他目录的安装包时，先设置 `WEASEL_TEST_ARCHIVES`。原有的 `xmake verify` 和 `xmake personal-test` 仍可用。

想先试设置而不安装，可在完成构建后启动隔离工作区。「应用」只会部署到指定的测试目录；不要把它指向自己的 Rime 用户目录。

```powershell
$data = & .\tools\wanxiang\Prepare.ps1 -Offline
.\build\windows\x64\release\WeaselSettings.exe /first-run /workspace "$data" "$PWD\build\my-trial"
```

配置来自 [amzxyz 等维护的万象 Base v18.2.1](https://github.com/amzxyz/rime-wanxiang/releases/tag/v18.2.1)。[万象拼音语法模型](https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS) 作者为 amzxyz。资源版本、署名和再分发说明随数据放在 `data/wanxiang-attribution.txt`；资源准备与隔离测试见[资源指南](tools/wanxiang/README.md)。

完整开发过程见[开发流程与本次迁移记录](DEVELOPMENT.md)，包括短分支、隔离试打、干净构建和沙盒升级验收。

## 版本维护

**程序和资源分别编号。** 设置窗口标题和 Windows 应用列表显示程序版本，首版为 `0.1.0`。只修复问题时升补丁号（如 `0.1.1`），增加功能时升次版本号（如 `0.2.0`）。无需每个提交都改版本。

只改方案、词库或模型时，更新资源包，不改程序版本。「配置与诊断」显示当前资源包编号：本版为 `18.2.1-r1`。万象 Base 仍为 `18.2.1`；同一 Base 的后续资源修订递增编号。换到新 Base 时从新 Base 的版本号开始。构建时从 [PersonalRelease.props](PersonalRelease.props) 读取版本、上游小狼毫提交和 librime 版本；安装目录也有这份文件，可用来核对程序来源。

**日常开发在自己的 fork。** 从 `master` 开短分支，实现一个功能，验证后合回。需要上游修复时先 `git fetch upstream`，单项修复用 `git cherry-pick -x <提交>` 保留出处；整批更新在集成分支测试后再合入。构建和打包只生成本地产物。发布时另行明确授权 Git 操作；程序版本标签用 `personal-v0.1.0` 这样的名字，发布目标为自己的 `origin`。

提交格式是 `类型(范围): 中文说明`，例如 `fix(tsf): 修复应用接管候选窗后选词不上屏`。一个提交解决一件能独立验证和撤回的事，包含相关实现、测试和用法。改动影响旧配置时，在正文写清原因和迁移办法。跟踪源码、构建脚本和资源来源，不把安装包、模型二进制或个人词库提交到 Git。
