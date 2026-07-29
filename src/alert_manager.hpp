#pragma once

#include <Arduino.h>

#include "app_config.hpp"

// 振動パターン定義(強度 + ON/OFF 時間 + 繰り返し回数)
struct VibrationPattern
{
    uint8_t strength;  // M5.Power.setVibration() に渡す強度 (0-255)
    uint16_t onMs;     // 振動時間
    uint16_t offMs;    // 休止時間
    uint8_t count;     // 繰り返し回数
};

// 通知タイミングの閾値通過検知と、振動パターンの非ブロッキング再生。
// 閾値判定は「前フレーム残り時間 > 閾値 >= 今フレーム残り時間」のエッジ検出で
// 一度だけ発火する。既に通過済みの閾値は再発火しない。
class AlertManager {
public:
    void begin(AppConfig& config);

    // 毎ループ呼ぶ。閾値チェック(走行中のみ)と振動再生の両方を進める
    void update(uint32_t remainingMs, bool timerRunning);

    // タイマーリセット時に呼ぶ。エッジ検出の基準をクリアする
    void onTimerReset();

    // パターンを最初から再生する(設定画面のテスト振動にも使える)
    void playPattern(const VibrationPattern& pattern);

    // 通知パターンは決め打ち: リスト先頭(一番早い通知)から短振動 x1, x2, ...
    static VibrationPattern shortPattern(uint8_t count);
    // 時間切れ用: 長振動 x count(通知数+1 を渡す)
    static VibrationPattern timeUpPattern(uint8_t count);
    // 設定画面のダイヤルが切りのいい値に乗ったときの短いフィードバック
    static VibrationPattern tickPattern();

private:
    AppConfig* _config = nullptr;

    // 閾値エッジ検出
    uint32_t _prevRemainingMs = 0;
    bool _hasPrev = false;

    // 振動再生ステートマシン(delay を使わない)
    VibrationPattern _current{};
    uint8_t _remainingCycles = 0;
    bool _vibrating = false;  // 現在 ON フェーズか
    bool _playing = false;
    uint32_t _phaseChangeAtMs = 0;

    void checkThresholds(uint32_t remainingMs);
    void updateVibration();
};
