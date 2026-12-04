# 小狼毫 · 万象的资源包

在仓库根目录用 PowerShell 运行：

```powershell
$shared = & .\tools\wanxiang\Prepare.ps1
# 某次构建已准备资源后可完全离线：
$shared = & .\tools\wanxiang\Prepare.ps1 -Offline
```

把返回的绝对路径传给 NSIS 的 `/DWEASEL_PERSONAL_DATA=<path>`。资源根为 `build/wanxiang/v<资源包编号>/shared`，同级 `Payload.nsh` 列出安装和卸载的文件。不要把个人文件放进资源根。只取模型时用 `Prepare.ps1 -ModelOnly`。

前端皮肤源文件是 `tools/wanxiang/personal-style.yaml`。每次准备资源都会同步到共享目录，不重新解压 Base。共享 `weasel.yaml` 先应用其中的 `defaults`（浅色 `paper`、深色 `ink`），随后用户可通过自己的 `weasel.custom.yaml` 覆盖这些设置。

## 离线交付

在仓库根目录用 `xmake dist` 制作 x86、x64 安装套件，或用 `xmake dist --data-only` 只制作资源更新包，不编译程序。两种用法都可加 `--offline`，只使用本地缓存。成品在 `output/archives`；准备共享目录供隔离试打时，用上面的 `Prepare.ps1` 即可。

同一目录交付程序安装包 `weasel-wanxiang-<程序版本>-installer.exe` 和 `wanxiang-lts-zh-hans.gram`。模型取自 `$shared\wanxiang-lts-zh-hans.gram`，不压入 EXE。安装器先核对长度（390,786,092 字节）和固定的 SHA-256，再复制到安装目录的 `data` 下；验证不通过就不开始升级。换皮肤、改键位和添加个人词条均不用重新下载模型。

发布源：[万象 Base v18.2.1](https://github.com/amzxyz/rime-wanxiang/releases/tag/v18.2.1)。模型署名：[万象拼音语法模型](https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS) — amzxyz（发布资产 ID `763629573`）。详见[维护者的再分发与署名答复](https://github.com/amzxyz/rime-wanxiang-data/issues/61#issuecomment-5674524850)和共享目录的 `wanxiang-attribution.txt`。OpenCC 直接使用 Base 自带的转换配置和字典。

上游的 LTS 同名文件会替换，准备脚本按资产 ID 下载。如果旧资产已经下架，用交付时留存的同版 `.gram` 填入 `build/wanxiang/cache`，再运行准备脚本，不要用内容不同的新模型冒充旧版本。

资源编号来自 [PersonalRelease.props](../../PersonalRelease.props)。`version.txt` 保留万象上游版本，`resource-version.txt` 记录实际装入的资源包。当前程序为 `0.2.0`，上游 Base 为 `18.2.1`，资源包 `18.2.1-r1` 增加了 librime 1.18.0 的预编译索引。完整 `xmake dist` 使用已准备好的 x64 SDK 与 C++ 工具链生成缺少的索引，保存到 `build/wanxiang/cache/base-18.2.1-r1-rime-1.18.0.7z`。单独运行 `Prepare.ps1` 或 `xmake dist --data-only` 都不会编译程序：缓存存在时解压索引，缺失时输出 source-only 提示，只打包原生源数据，由输入法部署时编译。可随离线构建输入一起留存此缓存，无需将它提交到 Git。

## 更新个人文件

Base 默认全拼，满页 6 个候选。初次选择双拼时，可在中文输入状态下输入 `/flypy`（小鹤）或 `/zrm`（自然码），再重新部署。上游命令在用户根目录没有对应补丁时，会使用共享目录 `custom/` 下的主方案、混输、反查、简码和短语五份模板创建补丁。共享模板不会作为用户补丁自动生效。

把已有设置写成 Rime 原生文件，放在资源缓存之外。以小鹤双拼为例（它不是预设键位），用户目录的 `wanxiang.custom.yaml` 可以包含：

```yaml
patch:
  speller/algebra:
    __patch:
      - wanxiang_algebra:/base/小鹤双拼
      - wanxiang_algebra:/26jian
  custom_phrase/dictionary: personal_phrase
```

如需置顶短语，在 `wanxiang_phrase.custom.yaml` 中把 `translator/dictionary` 一并指向 `personal_phrase`。在 `personal_phrase.dict.yaml` 中使用同名 Rime 字典头，词条按「短语、实际输入码、权重」用 Tab 分隔。纯双拼选择 `/base/` 下实际使用的布局即可，不挂辅助码词库。

```powershell
& .\tools\wanxiang\Update-UserData.ps1 -UserDir $userDir -Files $personalFiles
```

默认拒绝覆盖；要更新已有文件，先合并该文件中的其他个人补丁，再显式加 `-Replace`。原文件留有同目录的 `.bak` 副本。该入口只处理指定的 `*.custom.yaml` 和 `personal_*.dict.yaml`，不修改学习库。完成后由使用者重新部署。

## 隔离验证

安装 NSIS 3 和 C++ 工具链后，首次用 `xmake deps --offline` 准备 SDK。若尚未生成预编译索引缓存，在仓库根目录运行 `pwsh -NoProfile -File tools/wanxiang/Prepare.ps1 -Offline -BuildIndex`。准备完成后，用当前 Xmake 架构运行：

```powershell
xmake test WanxiangProbe/integration
xmake test WanxiangResourceTests/update
```

Xmake 会构建测试程序并汇总结果。第一项检查 `/flypy` 生成文件、小鹤键位、Base 的 6 候选满页、自定义 4 候选满页、短语、学习库及预编译索引；第二项检查资源更新、回滚及重新部署。两项均使用隔离目录，不启动已安装的小狼毫或输入法服务。成功后删除本次临时目录，失败时保留打印出的工作目录供排查。

原有的 `xmake verify --suite=wanxiang` 仍可用；它默认测试 x64，也可传 `--arch=x86`，并会在缺少索引缓存时尝试生成。
