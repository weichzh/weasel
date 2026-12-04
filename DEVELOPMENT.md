# 小狼毫 · 万象开发流程

改设置页上的一个按钮，从 `xmake build WeaselSettings` 开始；涉及部署或试打时，用 `xmake`（等同于 `xmake build`）增量编译当前架构，再用隔离目录试用改动。准备把输入法装到另一台电脑时，用 `xmake dist` 制作双架构安装套件。这样可以验证真正的候选窗和部署器，又不必拿日常输入法、配置和词库做实验。

## 开工前，先确定改哪一层

这次从上游小狼毫 `78ca35b` 起步。目标是做一套自己日用的 Windows 双拼输入法：保留 librime 的输入能力，把开发精力放在万象配置、设置中心、候选窗和安装体验上。下次有需求时，先找负责这件事的组件：

- **键位、词库和模型**：先看万象固定发行版的实际方案。双拼键位和辅助码是两件事；这次因为使用双拼、不用辅助码，选了 Base，不需要换引擎。核对源码还发现，开启上下文学习后，下一次敲码时已有候选可能提前，并不会在上屏后凭空弹出下一词。这两种体验要分别验收。
- **设置、皮肤和候选交互**：设置中心管理草稿和应用，候选窗负责显示，TSF 负责与当前输入文档交互。比如改候选文字的视觉缩写，应验证上屏的仍是完整原文；只看截图无法发现选错词或写进另一个窗口的问题。
- **工具链与交付**：构建交给 Xmake，Windows 程序仍用 MSVC 和 Windows SDK 编译，安装包仍用 NSIS。librime 使用固定版本的预编译 SDK。具体版本集中在 [PersonalRelease.props](PersonalRelease.props)。

需要分工时，本次用 Sol 子智能体分别负责原生目标、依赖准备和验收工具。先约定两个架构的程序输出目录、谁提供 SDK、谁维护根构建文件，再并行实现；最后由一人从干净源码打包并安装验证。各模块单独编译通过，不能代替这一步。

## 在自己的 fork 开短分支

`origin` 是自己的 `weichzh/weasel`，`upstream` 是 `rime/weasel`。日常改动从自己的 `master` 开分支，例如：

```powershell
git switch master
git switch -c feat/settings-preview
```

一次提交解决一件能独立验证和撤回的事，用「类型 (范围): 中文说明」。本次先用 `402927d` 分离候选界面数据与 IPC 序列化，再用 `a4b6fd5` 接入设置中心构建。这样既能单独验证旧 IPC 数据仍可读取，也容易定位构建问题。需要上游某项修复时，先 `git fetch upstream`，再用 `git cherry-pick -x <提交>` 保留出处。

## 先跑最小目标，再走真实使用路径

在仓库根目录打开普通 PowerShell。工具安装和离线缓存位置见[构建说明](PERSONAL.md#从源代码构建)。首次编译自动准备当前架构的编译依赖。

| 改动 | 开发时运行 | 验收时观察 |
| --- | --- | --- |
| 设置页面或候选窗 | `xmake build WeaselSettings` | 用[隔离预览](WeaselSettings/README.md#构建与验收)看实际窗口；改一个按钮后，只应重编受影响的源文件并重新链接。 |
| 设置保存、部署或试打 | `xmake test SettingsTests/integration` | 在新的测试用户目录点「应用」，确认设置能部署，词条能打出来。要检查真实窗口的翻页、鼠选和试打，用[桌面测试](WeaselSettings/README.md#构建与验收)。 |
| 万象方案、词库或模型 | `xmake dist --data-only`；[准备 SDK 和预编译索引](tools/wanxiang/README.md#隔离验证)后运行 `xmake test WanxiangProbe/integration` | 用实际双拼码试首选、翻页和个人短语；重新部署后再试。模型文件存在和整句碰巧命中，都不能单独证明模型已加载。 |
| 安装包、架构或版本 | `xmake dist`，再运行 `xmake f --package_tests=y` 和 `xmake test ReleaseTests/versions` | 核对 x86、x64 程序与两个安装包的版本，再在 Windows Sandbox 中实际安装。 |

隔离试打需要共享资源和同架构的部署器、librime DLL。单独编译设置中心不会下载模型或安装输入法。测试用户目录必须与共享目录、日用用户目录分开；不要把 `%APPDATA%\Rime` 传给 `/workspace`。

## 构建和安装改动，怎样算验收通过

这次迁移有三个容易得到假阳性的地方，分别用了不同的验证办法：

1. **排除旧产物。** 在新的源码目录里只放原始依赖压缩包、万象 Base 压缩包和模型，不复制 `msbuild/`、旧 EXE、LIB 或已编译的 Boost。运行 `xmake dist --offline`，从头编译两套 Boost 和两种架构的前端。这个检查证明新构建不依赖 MSBuild 留下的文件。**新目录**比清空日常工作区安全，也更容易看出缺了什么。
2. **安装刚打出来的包。** 把安装 EXE 和同版模型并排放进沙盒的只读测试包目录。安装后用小鹤输入 `nihc`，按空格应上屏「你好」；再翻到第二页，分别用键盘和接管候选列表的宿主选词。这样验证的是注册后的 Windows 输入法，而不只是能启动的设置窗口。
3. **从旧版本升级，再回退资源。** 改显示名称时，同时保留旧安装包和新安装包，用[沙盒安装测试](test/TestPersonalInstalled.ps1)的 `-PreviousInstaller` 参数指定旧包。先装旧版并放入用户配置，再覆盖安装，检查 Windows 应用列表已显示「小狼毫 · 万象」，安装位置和用户配置仍保留。最后运行资源更新包和它的 `/restore`，两次操作后都再试输入。

本次三项都已实际通过。对应的历史提交是 `ef5644a`（完整 Xmake 构建与验收）和 `cc83edb`（默认构建及更名）。[CI](.github/workflows/ci.yml) 的 `settings` 作业用 `xmake build WeaselSettings` 独立编译设置中心；`release-kit` 作业显式用 `xmake dist` 打包，再用 `xmake test ReleaseTests/versions SettingsTests/integration` 验收版本与隔离部署。桌面输入、覆盖安装和回退在 Windows Sandbox 中另验。用 `xmake build SandboxImeSmoke` 构建带进沙盒的试打程序。

## 合入和发布分开做

功能验收后合回自己的 `master`。普通提交不必升版本；准备发布时，按[版本维护约定](PERSONAL.md#版本维护)分别确定程序版本和万象资源编号。只换词库或模型，可以只发资源更新包。历史标签如 `personal-v0.1.0` 保留，显示名称变化不需要重打旧标签。

发布前在 `output/archives/` 核对交付物：首次安装需要 `weasel-wanxiang-<程序版本>-installer.exe` 和 `wanxiang-lts-zh-hans.gram`；已有安装只更新公共资源时使用 `wanxiang-base-<资源编号>-data.exe`。源码提交不夹带模型、安装包或个人词库。打包只生成本地产物。合入本地、推送到 fork、打标签和创建 Git 发布都按当次明确授权进行。
