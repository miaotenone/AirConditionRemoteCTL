#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include <cstring>
#include <algorithm>
#include <stdexcept>
#define U8G2_FONT_SECTION(name)
#include "../../../src/home_font.h"
constexpr int U8G2_R0 = 0, U8X8_PIN_NONE = 0, U8G2_DRAW_ALL = 0;
inline const uint8_t u8g2_font_6x12_tf[] = {6};
inline const uint8_t u8g2_font_5x7_tf[] = {5};
inline const uint8_t u8g2_font_7x14B_tf[] = {7};
inline const uint8_t u8g2_font_helvB18_tn[] = {14};
struct TextDraw {
    int x, y, width, height, color;
    std::string text;
};
struct RectDraw {
    int x, y, width, height;
    bool filled;
};
struct U8g2Stub {
    std::vector<TextDraw> text;
    std::vector<RectDraw> rectangles;
    int char_width = 6, char_height = 12, color = 1, clips = 0;
    U8g2Stub(int, int) {}
    void setFont(const uint8_t* font) {
        if (font == home_font) {
            char_width = 12;
            char_height = 11;
            return;
        }
        char_width = *font;
        char_height = font == u8g2_font_5x7_tf     ? 7
                      : font == u8g2_font_6x12_tf  ? 12
                      : font == u8g2_font_7x14B_tf ? 14
                                                   : 18;
    }
    int getStrWidth(const char* value) {
        return static_cast<int>(strlen(value)) * char_width;
    }
    void drawStr(int x, int y, const char* value) {
        text.push_back({x, y, getStrWidth(value), char_height, color, value});
    }
    void drawUTF8(int x, int y, const char* value) {
        // Read the actual subset's two glyph tables. A missing glyph would otherwise
        // disappear silently on the OLED and still pass a string-only assertion.
        int width = 0;
        const auto* p = reinterpret_cast<const uint8_t*>(value);
        while (*p) {
            uint16_t code = *p++;
            if (code >= 128) {
                if ((code & 0xf0) != 0xe0 || (p[0] & 0xc0) != 0x80 || (p[1] & 0xc0) != 0x80)
                    throw std::runtime_error("expected a UTF-8 Chinese character");
                code = ((code & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63);
                p += 2;
            }
            const uint8_t* glyph = home_font + 23;
            if (code <= 255) {
                while (glyph[1] && glyph[0] != code)
                    glyph += glyph[1];
                if (!glyph[1]) throw std::runtime_error("missing ASCII glyph");
            } else {
                glyph += home_font[21] * 256 + home_font[22];
                glyph += glyph[0] * 256 + glyph[1]; // skip Unicode index
                while ((glyph[0] || glyph[1]) && glyph[0] * 256 + glyph[1] != code)
                    glyph += glyph[2];
                if (!glyph[0] && !glyph[1]) throw std::runtime_error("missing Chinese glyph");
            }
            // U8g2 packs glyph width, height and offsets before the signed
            // advance. WenQuanYi's Latin letters have different advances.
            const uint8_t* metrics = glyph + (code <= 255 ? 2 : 3);
            const int offset = home_font[4] + home_font[5] + home_font[6] + home_font[7];
            const int bits = home_font[8];
            const int packed = metrics[offset / 8] | (metrics[offset / 8 + 1] << 8);
            width += ((packed >> (offset % 8)) & ((1 << bits) - 1)) - (1 << (bits - 1));
        }
        if (char_width != 12) throw std::runtime_error("home label drawn with the wrong font");
        text.push_back({x, y, width, char_height, color, value});
    }
    void clearBuffer() {
        text.clear();
        rectangles.clear();
        clips = 0;
    }
    void sendBuffer() {}
    void setDrawColor(int value) {
        color = value;
    }
    void setI2CAddress(int) {}
    void begin() {}
    void setClipWindow(int, int, int, int) {
        ++clips;
    }
    void setMaxClipWindow() {}
    void drawBox(int x, int y, int width, int height) {
        if (color == 0) {
            // A partially erased label is no longer fully readable. Model the
            // clearing side effect rather than retaining stale draw history.
            auto overlaps = [&](int left, int top, int w, int h) {
                return x < left + w && left < x + width && y < top + h && top < y + height;
            };
            text.erase(std::remove_if(text.begin(), text.end(),
                                      [&](const TextDraw& item) {
                                          return overlaps(item.x, item.y - item.height + 1,
                                                          item.width, item.height);
                                      }),
                       text.end());
            rectangles.erase(std::remove_if(rectangles.begin(), rectangles.end(),
                                            [&](const RectDraw& item) {
                                                return overlaps(item.x, item.y, item.width,
                                                                item.height);
                                            }),
                             rectangles.end());
        } else {
            rectangles.push_back({x, y, width, height, true});
        }
    }
    void drawRBox(int x, int y, int width, int height, int) {
        rectangles.push_back({x, y, width, height, true});
    }
    template <typename... Args> void drawRFrame(Args...) {}
    void drawFrame(int x, int y, int width, int height) {
        rectangles.push_back({x, y, width, height, false});
    }
    template <typename... Args> void drawHLine(Args...) {}
    template <typename... Args> void drawVLine(Args...) {}
    template <typename... Args> void drawLine(Args...) {}
    template <typename... Args> void drawCircle(Args...) {}
    template <typename... Args> void drawDisc(Args...) {}
};
using U8G2_SH1106_128X64_NONAME_F_HW_I2C = U8g2Stub;
using U8G2_SSD1306_128X64_NONAME_F_HW_I2C = U8g2Stub;
