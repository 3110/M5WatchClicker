#pragma once

#include <cstdint>

// プレゼン持ち時間のカウントダウンタイマー。
// millis() ベースの累積方式(開始時刻 + 一時停止累積)で、
// 停止/再開を繰り返しても誤差が出ない。
class PresenterTimer {
public:
    void setDurationMs(uint32_t durationMs);
    uint32_t durationMs() const {
        return this->_durationMs;
    }

    void start();
    void stop();
    void toggle();  // 走行中なら stop、停止中なら start
    void reset();   // 停止して経過時間をゼロに戻す

    bool isRunning() const {
        return this->_running;
    }
    bool isExpired() const;  // 残り 0 に到達したか

    uint32_t elapsedMs() const;
    uint32_t remainingMs() const;  // 0 未満にはならない(0 でクランプ)
    float remainingRatio() const;  // 1.0(開始時)→ 0.0(満了)。リング描画用

private:
    uint32_t _durationMs = 30UL * 60UL * 1000UL;
    uint32_t _accumulatedMs = 0;  // 過去の走行区間の累積
    uint32_t _startedAtMs = 0;    // 現在の走行区間の開始 millis()
    bool _running = false;
};
