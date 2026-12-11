#pragma once

// ---- 1.3" OLED (I2C, 4-pin: VCC / GND / SCL / SDA) ----
#define PIN_OLED_SDA 21
#define PIN_OLED_SCL 22

// ---- IR module (UART TTL, 115200 8N1) ----
// ESP32 RX  <- module TX
// ESP32 TX  -> module RX
#define PIN_IR_RX 16
#define PIN_IR_TX 17

// ---- DHT11 room sensor (single-wire; needs a 4.7k~10k pull-up to 3V3) ----
// GPIO4 is a plain input/output pin with no strapping or boot role, so it is
// safe to hold a sensor on it. See docs/wiring.md for the wiring table.
#define PIN_DHT 4

// ---- BOOT button (GPIO0, on the dev board already) ----
// A long hold opens the factory reset confirmation on the OLED. The user
// must select and confirm the reset with the navigation keys to erase config.
// INPUT_PULLUP: the button shorts the pin to GND.
// NOTE: the pin is also the boot-mode strap, so it must be pressed AFTER power
// on / reset. Holding it while powering up drops the board into the download
// mode instead.
#define PIN_BOOT 0

// ---- Optional OLED navigation and local control keys ----
// Normally-open momentary switches to GND, INPUT_PULLUP, active LOW.
// Do not feed 5V into these GPIOs or share the BOOT/reset wiring.
#define PIN_BUTTON_LEFT 25
#define PIN_BUTTON_OK 26
#define PIN_BUTTON_RIGHT 27
