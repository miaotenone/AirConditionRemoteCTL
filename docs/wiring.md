# 接线表

以下为 ESP32-WROOM-32E 的默认引脚。断电接线，按各模块丝印核对电源和信号；引脚定义在 [`src/pins.h`](../src/pins.h)。

| 模块 | 模块引脚 → ESP32 | 电源与注意事项 |
| --- | --- | --- |
| 四脚 I²C OLED | SDA → GPIO21，SCL → GPIO22 | VCC → 3.3 V，GND → GND。默认 SH1106；SSD1306 在 [`src/config.h`](../src/config.h) 将 `OLED_SH1106` 设为 `0`。 |
| TTL 红外模块 | TX → GPIO16 (RX)，RX → GPIO17 (TX) | 按模块规格供电（3–5 V），GND → GND；接入 ESP32 的串口信号需兼容 3.3 V。波特率及帧格式见[串口协议](protocol.md)。 |
| DHT11 | DATA → GPIO4 | VCC → 3.3 V，GND → GND。裸传感器的 DATA 与 3.3 V 间加 4.7–10 kΩ 上拉；带上拉的模块无需重复加。 |
| 可选三键 | LEFT → GPIO25，OK → GPIO26，RIGHT → GPIO27 | 每个常开按键另一端接 GND。固件使用内部上拉，按下时为低电平。 |

**外置电源必须与 ESP32 共地。** 即使模块电源两端电压正常，信号仍需要共同参考。若屏幕无显示或红外模块无应答，先查电源地是否接回 ESP32，再查 SDA/SCL、TX/RX 和模块类型。不要把 5 V 接入 GPIO。

OLED 固件启动时探测 `0x3C` 和 `0x3D`。四脚轻触开关可先用万用表找出按下才导通的一对触点。不接按键时，总首页仍会刷新数据；接上三键即可选择轮播、调试或控制。DHT11 采样失败时查看 `env.ok`，不要把失败值用于调温。

下一步：[快速开始](../README.md) · [硬件验收](hardware-validation.md)。
