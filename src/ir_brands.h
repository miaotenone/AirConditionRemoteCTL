#pragma once
#include <stddef.h>
#include <stdint.h>

// Code groups supported by this UART infrared module, in wire-code order.
struct IrBrandGroup {
    const char* name;
    uint8_t first;
    uint8_t last;
};

inline constexpr IrBrandGroup ir_brand_groups[] = {
    {"格力", 0x00, 0x03},   {"美的", 0x10, 0x12}, {"海尔", 0x20, 0x23}, {"TCL", 0x30, 0x30},
    {"奥克斯", 0x40, 0x40}, {"小米", 0x50, 0x50}, {"海信", 0x60, 0x62}, {"志高", 0x70, 0x70},
    {"长虹", 0x80, 0x80},   {"大金", 0x90, 0x91}, {"松下", 0xA0, 0xA1}, {"三菱", 0xB0, 0xB0},
};
inline constexpr size_t ir_brand_group_count = sizeof(ir_brand_groups) / sizeof(ir_brand_groups[0]);
