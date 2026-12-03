# 搜狗输入法设置界面参考

采集自 Windows 上的搜狗输入法 `16.11.0.6387`。截图反映采集时的实际界面和选项状态，并非产品默认值。主窗口截图为 1200 × 800；输入法管理器为单独窗口。个人主页的输入统计和同步时间已遮盖。

采集双拼方案下拉菜单时，按 Escape 意外选中了 `智能ABC`；随后已切回原来的“小鹤双拼”，并在界面确认。

## 页面索引

| 页面 | 分组与控件 | 截图 |
| --- | --- | --- |
| 输入 | 默认中英文、简繁、全半角；拼音方案；候选设置与推荐开关；自定义短语、词库、标点、英文和辅助输入。 | [顶部](01-input-top.png)、[候选推荐](08-input-recommendations.png)、[短语与词库](11-input-phrases-dictionaries.png)、[标点](15-input-punctuation.png)、[底部](23-input-bottom.png) |
| 输入 → 双拼方案 | 方案下拉框、键位图、双拼提示和全拼兼容开关。 | [方案](02-input-double-pinyin.png)、[下拉选项](03-input-double-pinyin-options.png) |
| 输入 → 纠错、模糊音、更多候选 | 纠错总开关及依赖项、模糊音复选列表、候选编辑和搜索服务选择。 | [纠错](04-input-correction.png)、[模糊音](05-input-fuzzy.png)、[更多候选](06-input-candidates.png) |
| 输入 → 自定义短语 | 默认短语开关、查看入口、批量操作、分页表格；默认短语在独立弹窗中滚动。 | [短语设置](09-input-custom-phrases.png)、[默认短语弹窗](10-input-default-phrases.png)；`41`–`54` 为额外的列表滚动截图。 |
| 输入 → 词库 | 中文和英文词库、网址邮箱、找回和下载入口；细胞词库开关、更新和已下载词库列表。 | [我的词库](12-input-my-dictionary.png)、[细胞词库顶部](13-input-cell-dictionaries-top.png)、[底部](14-input-cell-dictionaries-bottom.png) |
| 输入 → 自定义标点、英文输入法、数字小键盘 | 按键到全半角标点的映射表；英文候选上屏方式；小键盘输入开关。 | [标点表顶部](16-input-custom-punctuation-top.png)、[中段](18-input-custom-punctuation-shift.png)、[底部](20-input-custom-punctuation-bottom.png)、[英文](22-input-english.png)、[小键盘](24-input-numpad.png) |
| 外观 | 效果预览、颜色模式、字体和字号；候选栏排列与跟随光标；状态栏显示及透明度。 | [顶部](25-appearance-top.png)、[中段](26-appearance-middle.png)、[底部](27-appearance-bottom.png) |
| 快捷键 | 输入切换、候选翻页和上屏、常用工具、辅助输入及智能服务快捷键。 | [顶部](28-shortcuts-top.png)、[中段](29-shortcuts-middle.png)、[下段](32-shortcuts-bottom.png)、[底部](34-shortcuts-tail.png) |
| 快捷键 → 更多、辅助输入 | 系统功能复选框与按键下拉框；输入时的辅助功能按键。 | [系统功能顶部](30-shortcuts-system-top.png)、[底部](31-shortcuts-system-bottom.png)、[辅助输入](33-shortcuts-auxiliary.png) |
| 快捷键 → 系统切换设置 | 中英文切换的说明弹窗，以及切换默认输入法时打开的输入法管理器。 | [修改说明](39-shortcuts-system-switch-help.png)、[输入法管理器](40-shortcuts-input-manager.png) |
| 个人主页 → 设置 | 配置同步、词库同步、账户升级提示；主页下段还列出安全、设备与账户管理入口。 | [主页下段（脱敏）](38-home-settings-redacted.png)、[配置同步（脱敏）](35-home-config-sync.png)、[词库同步（脱敏）](36-home-dictionary-sync.png)、[升级提示](37-home-level-notices.png) |

同目录中其余编号图片保留了长页滚动时的衔接画面。

## 可借鉴的交互

- 侧栏固定分类，设置项按语义分组；常用开关直接放在行尾，复杂设置通过带箭头的行进入二级页。
- 选项行在名称下方提供简短解释或示例；关闭总开关时，依赖项以禁用状态呈现。
- 外观页把效果预览与相关设置放在同一页面；双拼页用键位图辅助理解当前方案。
- 快捷键将修饰键和可选按键并列展示，复杂系统操作先显示图文说明，再提供跳转入口。
- 表格型设置保留列标题、分页或内部滚动；多数二级页提供返回入口和恢复默认设置。

## 未覆盖项

- 按要求未进入装扮商城，以及侧栏“跨设备”及其后的分类。
- 个人主页的账户身份和使用统计未保存；同步时间已遮盖。设备管理入口会跳转账户网页，未继续采集；账户绑定和注销相关页面也未进入。
- 细胞词库中的“管理我的细胞词库”入口点击后未出现可采集的设置页。导入、导出、下载、更新、清空、新建和恢复默认操作未执行。
- 系统默认短语弹窗只作为界面和滚动方式参考，未逐项核对全部短语内容。
