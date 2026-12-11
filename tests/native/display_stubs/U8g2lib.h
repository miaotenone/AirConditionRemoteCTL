#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include <cstring>
#include <algorithm>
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
    template <typename... Args> void drawRBox(Args...) {}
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
