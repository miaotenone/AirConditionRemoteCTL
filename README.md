# AirConditionRemoteCTL

这个 ESP32 网关让传统红外空调支持 MQTT 和三键控制。网关把电源、模式、设温和风速合成完整红外帧，并上报记住的设定（影子状态）与 DHT11 温湿度。红外是单向的，空调是否收到指令需现场确认。飞书接入、定时和温控策略由外部服务负责。

![系统示意图：外部服务经 MQTT 下发命令并接收网关上报，三键向 ESP32 输入操作。ESP32 经 UART 驱动红外模块向空调单向发码，读取 DHT11 的室内温湿度，并在 OLED 上显示设定与连接状态。](docs/images/system-overview.svg)

## 快速开始

### 1. 构建主固件

准备 Python 3.10+ 和 Git。在仓库根目录运行 `python -m venv .venv`，用 PowerShell 的 `.\.venv\Scripts\Activate.ps1` 或 macOS/Linux 的 `source .venv/bin/activate` 激活环境。以下命令可在没有硬件的电脑上运行。

```sh
python -m pip install -r requirements-dev.txt
python -m platformio run -e esp32dev
```

### 2. 接线并烧录

断电后连接 ESP32-WROOM-32E、SH1106 OLED、DHT11 和高配 TTL 串口红外模块。模块与 ESP32 共地，UART 收发线交叉。将发射头移离空调，用 USB 数据线连接目标板，按实际串口替换命令中的占位符。[接线表](docs/wiring.md)

```sh
python -m platformio device list
python -m platformio run -e esp32dev -t upload --upload-port "<目标板串口>"
```

### 3. 配网并确认上线

远程控制需要一台网关可访问的 MQTT 服务器。只用实体按键时可直接进入 [OLED 三键操作](#oled-三键操作)。

1. 首次没有 Wi-Fi 配置时，网关自动开热点。在 OLED 首页长按 `OK`，选「网络设置 → 热点信息」。用手机按屏幕所示名称、密码和地址打开配网页。热点已关闭时可选「开启热点」。
2. 选择自己的 **2.4 GHz Wi-Fi** 并输入密码。在「高级设置 → MQTT 服务器」填写主地址、认证信息和主题前缀。需要备用服务器时点「添加备用地址」，最多添加 3 个。点「保存设置」后等网页显示结果。新 Wi-Fi 试连失败时，网关保留原 Wi-Fi 凭据。
3. 在首页「调试」中确认 Wi-Fi 和 MQTT 已连。使用飞书时，在服务主机启动 Python 服务，双方使用同一个 broker 和主题前缀，然后回到「调试」查看服务心跳。[飞书服务安装](https://github.com/miaotenone/AirConditionRemoteServer#首次安装)
4. 用 MQTT 客户端订阅 `<主题前缀>/status`、`<主题前缀>/state` 和 `<主题前缀>/env`，等待新上报即可核对连接、网关设定和温湿度。[MQTT 接口](docs/rpi-feishu-interface-spec.md)

**以后只改 MQTT：** 热点开启时，用手机连接设置热点，打开 `http://192.168.4.1/`。在高级设置中修改主地址、添加或移除备用地址，保存即可。无需重选 Wi-Fi、重填密码或重启设备。页面顶部显示当前 MQTT 地址、端口和连接状态。用完后可从网页或「网络设置」关闭手动热点。[自动切换规则](docs/runtime.md#网络与无损配网)

未接三键时，可用所刷固件的 `WIFI_PORTAL_AP_NAME` 和 `WIFI_PORTAL_AP_PASS` 连接首次配网热点，在手机 Wi-Fi 详情中查看网关地址。[热点配置](src/config.h)

远程模式下，网关与服务首次建立健康联系后启用失联保护。健康联系中断满 5 分钟时，网关发一次关机指令。默认部署在可信局域网，MQTT 使用明文连接，OTA 默认启用且未设认证。[失联计时](docs/runtime.md#remote-联系关机与恢复) · [安全说明](SECURITY.md)

## OLED 三键操作

![固件帧缓冲预览，依次为首页、本地控制、空调轮播和服务心跳调试。](docs/images/oled-home.png)

首页左侧是设温，右侧是室温和湿度。图中是固件绘制的示例画面。左右键移动底部高亮，短按 `OK` 进入。开机默认选中「轮播」，按一次左键就到「控制」。

- **本地控制**可断网使用。选「控制」并确认接管，短按左右键调温，长按左右键切模式，短按 `OK` 切换电源。需调风速时，在首页长按 `OK` 进入工具，选「空调设置」。
- **交回远程**时，在控制页长按 `OK`。首页显示「远程 在线」后可发新的飞书指令。「本地 待交还」表示仍在等 Wi-Fi、MQTT 和服务心跳恢复。v1.8 的联网交还已在现场验证，断网退出和重启等待由主机回归覆盖，仍待真机复验。[硬件验收记录](docs/hardware-validation.md)
- **更换码组**时，在工具中选「红外厂商」，或用配网页高级设置。新设备默认美的 `0x10`，已有设备沿用保存值。保存后，下一次空调操作使用新码组。[品牌码表](docs/protocol.md#品牌码)

## 参考

[控制权、失联保护与排障](docs/runtime.md) · [硬件验收](docs/hardware-validation.md) · [开发、测试与贡献](docs/development.md) · [项目许可证](LICENSE) · [OLED 字体许可](LICENSES/WenQuanYi.txt)
