# AirConditionRemoteCTL

这是一个用 MQTT 控制空调的 ESP32 红外网关。它通过 UART 红外模块发码，用 DHT11 测量室温和湿度，在 OLED 上显示当前设定与连接状态。定时、温控策略和消息平台接入由外部服务负责。

## 设计思路

- **发一次完整设定。** 远程命令可以只改温度；网关把它和记住的电源、模式、风速合成完整红外帧。上报的 `state` 是网关保存的**影子状态**：空调是否收到、原装遥控器是否改过设置，都需要另行确认。普通重启恢复影子，不主动发码。
- **没网也能操作。** 网络重连和配网在后台运行，三键仍可操作。确认 `Control` 接管后，网关只接受本地控制；重连或普通重启仍保持 `LOCAL`。要交还远程，需 Wi-Fi、MQTT 和服务心跳均正常，再确认 `Resume remote`。
- **用心跳判断上游服务是否可用。** 远程模式下，Wi-Fi 与 MQTT 已连接且收到服务心跳后才启用失联保护。健康联系中断满 5 分钟，网关发一次关机；恢复联系后不自行开机。打开配网热点（AP）不会切换控制权。[运行时约定](docs/runtime.md) 说明心跳超时和恢复事件。

## 快速开始

### 1. 在电脑上构建（无需硬件）

准备 Python 3.10+ 和 Git。在仓库根目录执行 `python -m venv .venv`，用 PowerShell 的 `.\.venv\Scripts\Activate.ps1` 或 macOS/Linux 的 `source .venv/bin/activate` 激活环境，再构建主固件：

```sh
python -m pip install -r requirements-dev.txt
python -m platformio run -e esp32dev
```

首次构建会下载 ESP32 工具链，不会写入设备。需要运行主机测试或编译外设自检固件时，见[开发指南](docs/development.md)。

### 2. 接线并烧录主固件

断电后按[接线表](docs/wiring.md)连接 ESP32-WROOM-32E、SH1106 OLED、DHT11 和高配串口红外模块。模块与 ESP32 必须共地，UART 收发线需交叉。初次调试先将红外发射头移离空调。用 USB 数据线连接目标板，确认串口后烧录：

```sh
python -m platformio device list
python -m platformio run -e esp32dev -t upload --upload-port "<目标板串口>"
```

### 3. 配网并确认上线

远程控制需要一台 ESP32 能访问的 MQTT 服务器；如果只用三键本地控制，可跳过配网。

1. 首次无 Wi-Fi 配置时，设备自动开 AP。已保存的 Wi-Fi 连不上时，在 OLED 概览页长按 `OK` 手动开 AP；已连 Wi-Fi 时从菜单选 `Network → Open AP`。
2. 用手机连接 **OLED 的 `AP INFO` 页所示热点**，输入同页显示的热点密码；若未弹出配网页，在浏览器输入该页显示的地址。此密码仅用于手机连接 ESP32。网页里选择自己的 **2.4 GHz Wi-Fi**，输入该网络的密码，再在高级设置填写自己的 MQTT 服务器、端口、认证信息和主题前缀，按空调型号核对品牌码。
3. 保存后等网页显示最终结果；新 Wi-Fi 测试失败时保留原 Wi-Fi 凭据，其他配置按页面最终结果处理。手动开启的 AP 需显式关闭：在活动的 `AP INFO` 页长按 `OK`。通过 `Diagnostics` 的 `WIFI`、`MQTT`、`HEARTBEAT` 三页分别确认无线连接、服务器连接和上游服务心跳。
4. 在自己的 MQTT 客户端订阅 `<主题前缀>/status`、`<主题前缀>/state` 和 `<主题前缀>/env`，即可核对在线状态、空调设定和温湿度，无需给空调发命令。对照空调实际动作时，再按[硬件验收指南](docs/hardware-validation.md)测试。

默认配置适用于可信局域网：MQTT 使用明文连接，OTA 默认启用且未设认证。部署边界见[安全说明](SECURITY.md)。

## 参考

[接线与引脚](docs/wiring.md) · [红外帧与品牌码](docs/protocol.md) · [运行时约定](docs/runtime.md) · [MQTT 服务端接口](docs/rpi-feishu-interface-spec.md) · [硬件验收](docs/hardware-validation.md) · [开发指南](docs/development.md) · [变更记录](CHANGELOG.md) · [贡献指南](CONTRIBUTING.md) · [许可证](LICENSE)
