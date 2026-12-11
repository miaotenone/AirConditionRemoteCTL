# 开发指南

## 环境与命令

在仓库根目录准备 Python 3.10+ 虚拟环境和 C++17 编译器。以下检查无需设备或 broker。

```sh
python -m pip install -r requirements-dev.txt
python scripts/check.py --build
```

`--build` 先运行格式检查和主机测试，再编译 `esp32dev` 与 `selftest`。若首次检查因缺少 ArduinoJson 跳过主程序或网络测试，待 PlatformIO 安装依赖后再运行 `python scripts/check.py`。

| 按需运行 | 命令 |
| --- | --- |
| 只修格式 | `python scripts/check.py --fix --format-only` |
| 只跑原生 C++ 套件 | `python scripts/run_native_tests.py` |
| 指定原生编译器与参数 | `python scripts/run_native_tests.py --compiler clang++ --compiler-arg=-O2` |
| 只跑 Python 测试 | `python -m unittest discover -s tests/python -v` |
| 可选：在模拟门户测试浏览器交互 | `python -m pip install playwright`，`python -m playwright install chromium`，`python scripts/test_portal_browser.py` |

`CXX` 或 `--compiler` 接受单个编译器可执行文件，额外选项用 `--compiler-arg` 逐项传入。`scripts/run_native_tests.ps1` 是兼容包装，转发参数及退出码。新原生套件注册在 `scripts/run_native_tests.py`。

## 从哪里改

| 问题 | 入口与职责 |
| --- | --- |
| 空调状态或红外帧 | `src/ac_state.*` 夹取字段，`src/ac_encoder.*` 编码，`src/ir_module.*` 收发 UART。先用主机测试核对字节。 |
| 命令及失联保护 | `src/main.cpp` 编排，`src/control_policy.*`、`src/ac_control.*`、`src/failsafe.*` 决策或提交；保护保存 → 红外 → MQTT 的顺序。 |
| 网络与配网 | `src/net_mqtt.*` 管理网络任务、消息和快照；`src/network_policy.*`、`src/network_config.*` 处理独立重连和配置提交；`src/wifi_scan.*`、`src/portal_page.*` 提供扫描和离线页面。 |
| 按键和显示 | `src/buttons.*` 负责去抖和长短按判定，`src/ui_navigation.*` 将按键事件转成页面变化或操作意图。`src/display.*` 读取快照绘制诊断，保护状态由控制逻辑提供。 |
| 持久化与版本 | `src/config_store.*`、`src/state_store.*` 保存配置和影子；`scripts/git_version.py` 注入版本标记。 |

## OLED 中文排版

128×64 单色屏的一帧占 1,024 字节。首页和控制页共用一套七段数字，每个数字用直线和矩形绘成，占 18×25 像素。中文采用 12 像素的文泉驿字形，每行约容纳 10 个全宽汉字。首页底部三个入口各用两字，选中项反白。[像素预览](../README.md#oled-三键操作)

固定中文文案用 U8g2 的 `drawUTF8` 绘制，所用字形及字节数见 `home_font.h`。新增界面文案或红外厂商名称时，按字库头部的 `bdfconv` 参数重新生成子集，再运行显示回归。实物字号需在日常操作距离下目检。U8g2 自带的完整 12 像素 GB2312 字库需要 202,690 字节 Flash，也不能覆盖任意 Unicode 网络名。当前诊断页对非 ASCII 的 SSID 使用十六进制表示，协议字段和错误码保留原值。[字库](../src/home_font.h) · [红外厂商表](../src/ir_brands.h) · [字体许可](../LICENSES/WenQuanYi.txt)

## 回归策略

缺陷先用可观察的行为复现。主机测试覆盖首次连接、精确超时与计时回绕、同值命令、断开与恢复、旧版持久数据，以及保存、红外和发布的顺序。断电持久性、UART 与 Wi-Fi 的真实时序、空调动作须在现场验证。[运行时约定](runtime.md) · [硬件验收](hardware-validation.md)

## 贡献与提交

从最新主分支建立短期分支。变更接口、计时边界或持久化格式时，在 PR 中说明兼容性，涉及服务端的改动须协调。依赖升级单独提交，写明理由、固定版本及两个固件环境的构建结果。[MQTT 契约](rpi-feishu-interface-spec.md) · [红外帧](protocol.md)

提交前运行上述构建检查和 `git diff --check`，审阅差异。PR 写明动机、行为变化、已执行的检查和尚待验证的项目。日志和截图先移除凭据、网络配置及设备标识，构建产物留在本地。[漏洞报告方式](../SECURITY.md#报告问题)

每个提交包含一项可单独审查的变更及相关测试、文档。标题采用英文 Conventional Commits 格式 `type(scope): description`，用祈使句，最长 72 字符，末尾不加句号。常用类型有 `feat`、`fix`、`docs`、`refactor`、`test`、`perf`、`build`、`ci`、`chore`、`revert`。

正文与标题间留空行，每行不超过 72 字符，说明原因和兼容性。破坏性变更用 `!` 和 `BREAKING CHANGE:` 说明迁移方式。撤销时注明原提交与原因。日常合并保留公开历史。确需改写时，须另行授权、保留可恢复的备份并防止覆盖并发更新。
