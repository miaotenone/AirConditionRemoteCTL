# 开发指南

## 环境与命令

在仓库根目录使用 Python 3.10+、C++17 编译器以及虚拟环境。下列命令只操作主机与构建目录，无需设备、broker 或真实凭据：

```sh
python -m pip install -r requirements-dev.txt
python scripts/check.py --build
python scripts/check.py
```

`--build` 在主机检查后编译主固件 `esp32dev` 和硬件自检固件 `selftest`，不会烧录。首次构建会安装 `platformio.ini` 固定的库；再次运行检查，确认使用真实 ArduinoJson 的主程序与网络测试没有因缺库跳过。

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
| 按键和显示 | `src/buttons.*` 和 `src/ui_navigation.*` 处理按键与导航；`src/display.*` 绘制快照。 |
| 持久化与版本 | `src/config_store.*`、`src/state_store.*` 保存配置和影子；`scripts/git_version.py` 注入版本标记。 |

## 回归策略

优先测试可观察行为：首次连接、精确超时与计时回绕、同值命令、断开与恢复、旧版持久数据。主机替身可验证保存、红外及发布的调用顺序；电源中断、Wi-Fi 时序和空调是否响应须按[硬件验收](hardware-validation.md)另行检查。改协议前先对照[MQTT 契约](rpi-feishu-interface-spec.md)和[红外帧](protocol.md)。

依赖升级单独提交理由、固定版本及两环境构建结果。`docs/superpowers/` 内的早期方案仅供追溯；现行行为见[运行时约定](runtime.md)。
