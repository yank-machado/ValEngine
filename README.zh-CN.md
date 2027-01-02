# ValEngine 简体中文指南

[English](README.md) · [项目主页](https://github.com/koalabrezo/ValEngine) · [反馈问题](https://github.com/koalabrezo/ValEngine/issues) · [Translating](docs/TRANSLATING.md)

ValEngine 是一款面向 Windows 的瞄准训练和武器皮肤预览工具，使用 C++ 和 Direct3D 11 开发。它从本机安装的《无畏契约》（VALORANT）读取模型、音效和武器数据，无需启动或修改游戏。

本项目由玩家制作，免费提供，与 Riot Games 没有关联，也未获得其背书。VALORANT 及从游戏中读取的内容归 Riot Games 所有。

## 切换语言

ValEngine 默认使用英文，不会根据 Windows 显示语言自动切换。在主菜单选择 **GENERAL → Language → Simplified Chinese**。训练时可先按 **Esc** 打开菜单。要切回英文，请选择 **常规 → 界面语言 → English**。

语言切换立即生效，正常退出后会保存。如果选中简体中文后仍显示英文，请在 Windows 中安装简体中文字体后重启 ValEngine。

界面翻译不会改动游戏语音、外部工具日志、皮肤文件标识或玩家自定义名称。

### 查找武器皮肤

在「收藏」中选择一把枪或「近战武器」。如果本机《无畏契约》安装了简体中文文本，英文和中文界面都能用汉字、英文名、拼音或首字母搜索。用空格分开系列名和颜色可以指定炫彩。比如名称含「月光」时，可以搜 `月光`、`yueguang` 或 `yg`，也可以搜 `月光 蓝色`。

程序在后台读取本机名称，首次使用时可能需要几秒。没有中文译名时会保留原名。拼音由读取工具调用 Windows 自带的 ICU 生成，若系统不支持，仍可用已有的中文和英文名称查询。多音字的拼音可能与习惯读法不同。

悬停在缩略图上可查看名称。搜索只切换预览，点击「装备」或双击缩略图才会更换装备。点击搜索框旁的 × 可清空搜索。

## 安装与首次运行

如果只想试用多语言界面，运行 `play\ValEngine.exe --preview`（开发版为 `build\Release\ValEngine.exe --preview`）。打开后会显示常规设置。按 **Esc** 进入内置训练房，使用 **WASD** 移动，再按 **Esc** 返回菜单。预览模式不读取游戏资源，无法使用真实地图、武器、皮肤和机器人。设置单独保存在程序旁的 `preview/settings.ini`。

### 完整模式

需要 64 位 Windows 10 或 11，并已安装 VALORANT。

1. 从[发行页面](https://github.com/koalabrezo/ValEngine/releases/latest)下载 ZIP 压缩包，解压到独立文件夹。尚未包含中文适配的发行版需要等待上游发布，或从包含此改动的源码构建。
2. 在 `ValEngine.exe` 所在目录，将 `.env.example` 复制为 `.env`。按文件中的说明填写与本机游戏版本对应的密钥，并将同一版本的类型映射文件放在 `local/valorant.usmap`。项目不提供这两项内容。游戏更新后可能需要重新配置。
3. 打开 `ValEngine.exe`。首次读取地图、武器和音效可能需要几分钟。进入游戏后，英雄、语音和击杀徽章会继续在后台加载。若初始化失败，请先查看屏幕提示和 `data/` 目录下的日志，修正后按 **Enter** 重试。

主菜单和暂停菜单会提示新版本。点击更新后，程序会下载并检查更新包，保留个人设置、训练、歌曲和皮肤选择。程序未签名，下载后可在 PowerShell 中计算 SHA-256，并与发行页面列出的值核对。

```powershell
Get-FileHash ValEngine-*.zip
```

## 开始练习

| 想做什么 | 操作 |
| --- | --- |
| 熟悉地图 | 进入“开始 → 地图”，选中地图后点击“自由探索”。 |
| 创建训练 | 自由探索时按 Esc，在“对局”中选择进攻或防守，创建训练并标记机器人点位或路线。 |
| 重练或分享 | 按 F5 重新开始。点击“分享”复制训练代码，其他玩家可通过“导入训练代码”添加。 |
| 练习爆能器 | 在编辑器中对准爆破点按 G 安装爆能器。防守训练中按住 4 拆除。 |
| 试用武器和皮肤 | 从“模式”进入“皮肤靶场”。按 B 购买武器，在“收藏”中选择皮肤。 |
| 练习节奏 | 在“节奏模式”中选择 MP4 视频创建歌曲并编辑光球。谱面保存在 `beatmaps/`，详见[谱面格式](docs/BEATMAPS.md)。 |
| 查看消息 | 按 Enter 打开聊天，滚动鼠标滚轮查看记录。消息也保存在 `data/chat.log`。 |

以上为默认键位，可在“控制”中修改。“常规”页面可导入本机上次使用的 VALORANT 账号设置，确认前请留意将被覆盖的项目。

## 构建与贡献

准备 Git、带有 C++ 桌面开发工具和 CMake 的 Visual Studio，以及 .NET 10 SDK。在项目根目录运行以下命令。

```powershell
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 setup
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 build
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 test
```

开发版程序位于 `build/Release/`。运行游戏仍需按上文准备本机配置。项目结构见[架构说明](docs/ARCHITECTURE.md)，测试方法见[测试指南](docs/TESTING.md)。

修改简体中文翻译时请编辑 [zh-CN.inc](src/game/ui/locales/zh-CN.inc)，保留格式占位符的顺序和 `##` 后的控件标识。新增界面文案时，用 `tr("English label")` 获取译文。文件路径、资源标识、配置键和玩家输入应保留原值。可用 `$env:VAL_LANGUAGE = "zh-CN"` 让测试模式使用中文。

欢迎通过 Pull Request 提交改动。提交前请运行 `tools/check_clean.ps1`。**不要在提交、截图或 Issue 中公开密钥、类型映射文件或从游戏读取的数据。**

本项目采用 [GNU GPL 3.0](LICENSE) 许可。第三方组件见 [THIRD_PARTY.md](THIRD_PARTY.md)。
