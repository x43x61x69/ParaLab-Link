#include "panel.h"

#include <Arduino.h>
#include <LilyGo_AMOLED.h>
#include <esp_heap_caps.h>

namespace {
LilyGo_Class amoled;
uint16_t* frameBuf = nullptr;
constexpr uint8_t brightnessLevels[]{0x50, 0xA0, 0xFF};
bool wasTouched = false;
int lastTouchX = 0, lastTouchY = 0;
}

bool panel::begin() {
    if (!amoled.begin()) {
        if (!amoled.beginAMOLED_191_SPI()) {
            return false;
        }
    }
    // Keep native orientation (0 or 2) so 536x240 buffer maps 1:1 without coordinate scramble
    amoled.setRotation(1);
    amoled.setBrightness(0xA0);

    frameBuf = static_cast<uint16_t*>(heap_caps_malloc(width * height * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!frameBuf) {
        frameBuf = static_cast<uint16_t*>(malloc(width * height * sizeof(uint16_t)));
    }
    return frameBuf != nullptr;
}

void panel::setBrightness(unsigned level) {
    setDisplayOn(true, level);
}

bool panel::setDisplayOn(bool on, unsigned brightness) {
    if (brightness >= sizeof(brightnessLevels)) return false;
    amoled.setBrightness(on ? brightnessLevels[brightness] : 0);
    return true;
}

bool panel::takeTouchInterrupt() {
    return amoled.hasTouch();
}

void panel::present(const uint16_t* pixels, bool rotated) {
    presentRows(pixels, rotated, 0, height);
}

void panel::presentRows(const uint16_t* pixels, bool rotated, int top, int bottom) {
    if (!frameBuf) return;
    // Check actual hardware width/height from amoled driver
    const int hwW = amoled.width();
    const int hwH = amoled.height();

    if (hwW == width && hwH == height) {
        // Landscape 536x240 direct mapping with byte-swap
        for (int y = top; y < bottom; ++y) {
            const uint16_t* srcRow = rotated ? (pixels + (height - 1 - y) * width) : (pixels + y * width);
            uint16_t* dstRow = frameBuf + (y - top) * width;
            for (int x = 0; x < width; ++x) {
                const uint16_t c = rotated ? srcRow[width - 1 - x] : srcRow[x];
                dstRow[x] = (c << 8) | (c >> 8);
            }
        }
        amoled.pushColors(0, top, width, bottom - top, frameBuf);
    } else {
        // Hardware is Portrait 240x536: transpose (x, y) -> (239 - y, x)
        for (int y = top; y < bottom; ++y) {
            const uint16_t* srcRow = rotated ? (pixels + (height - 1 - y) * width) : (pixels + y * width);
            for (int x = 0; x < width; ++x) {
                const uint16_t c = rotated ? srcRow[width - 1 - x] : srcRow[x];
                const int px = (height - 1 - y);
                const int py = x;
                frameBuf[py * hwW + px] = (c << 8) | (c >> 8);
            }
        }
        amoled.pushColors(0, 0, hwW, hwH, frameBuf);
    }
}

panel::Touch panel::touch(bool rotated) {
    static uint32_t lastPoll = 0;
    const uint32_t now = millis();
    if (uint32_t(now - lastPoll) < 15) return {Touch::None, 0, 0};
    lastPoll = now;

    int16_t rx = 0, ry = 0;
    uint8_t touched = amoled.getPoint(&rx, &ry);
    if (touched > 0) {
        int x = rx, y = ry;
        // If hardware reports portrait coordinates (width 240, height 536), map to 536x240
        if (amoled.width() < amoled.height()) {
            x = ry;
            y = height - 1 - rx;
        }
        int screenX = rotated ? (width - 1 - x) : x;
        int screenY = rotated ? (height - 1 - y) : y;
        if (screenX < 0) screenX = 0;
        if (screenX >= width) screenX = width - 1;
        if (screenY < 0) screenY = 0;
        if (screenY >= height) screenY = height - 1;

        lastTouchX = screenX;
        lastTouchY = screenY;
        if (!wasTouched) {
            wasTouched = true;
            return {Touch::Down, screenX, screenY};
        }
        return {Touch::Move, screenX, screenY};
    }

    if (wasTouched) {
        wasTouched = false;
        return {Touch::Release, lastTouchX, lastTouchY};
    }
    return {Touch::None, 0, 0};
}
