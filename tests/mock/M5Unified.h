// InputManager / AlertManager のホストテスト用 M5Unified モック
// (プロジェクト成果物ではない)
#pragma once
#include <cstdint>
#include <vector>

uint32_t millis();

// ロギングマクロは何もしない
#ifndef M5_LOGI
#define M5_LOGI(...)
#endif
#ifndef M5_LOGD
#define M5_LOGD(...)
#endif

namespace m5 {
struct touch_detail_t
{
    bool flicked = false;
    bool dragged = false;
    int dx = 0;
    int dy = 0;
    bool wasFlicked() const {
        return flicked;
    }
    bool wasDragged() const {
        return dragged;
    }
    int distanceX() const {
        return dx;
    }
    int distanceY() const {
        return dy;
    }
};
}  // namespace m5

struct MockButton
{
    bool pressed = false;
    bool prev = false;
    bool isPressed() const {
        return pressed;
    }
    bool wasPressed() const {
        return pressed && !prev;
    }
    bool wasReleased() const {
        return !pressed && prev;
    }
    void commit() {
        prev = pressed;
    }
};

struct MockTouch
{
    m5::touch_detail_t detail;
    m5::touch_detail_t getDetail() const {
        return detail;
    }
};

struct MockPower
{
    struct VibrationCall
    {
        uint32_t atMs;
        uint8_t strength;
    };
    std::vector<VibrationCall> history;
    uint8_t current = 0;
    void setVibration(uint8_t strength) {
        current = strength;
        history.push_back(VibrationCall{millis(), strength});
    }
};

struct MockM5
{
    MockButton BtnA;
    MockButton BtnB;
    MockTouch Touch;
    MockPower Power;
};

extern MockM5 M5;
