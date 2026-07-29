#pragma once

#include "screen.hpp"

class PresenterTimer;
class HidRemote;
class AppConfig;
class PowerMonitor;
class TimeSync;

// タイマー画面(メイン)。
//
// 表示要素:
//   - 外周円弧リング: 残り時間ゲージ(12時位置起点、時計回りに減少)。
//     有効な通知の位置に目盛りを打つ(次の通知までの目安)
//   - 中央: 残り時間 mm:ss(満了後は超過時間を赤で点滅)
//   - 中央の上: 現在時刻 / 終了予定時刻(RTC 有効時)と経過時間
//   - ステータス表示(READY/PAUSE/TIME UP)の下: 電池マーク(塗り量で残量、
//     低残量で赤、下に小さく%表示、通電中は雷マーク重ね)/ BLE 接続アイコン
//
// ゾーン色は通知設定と連動する:
//   通常(緑系)→ 通知1通過で警告(黄)→ 通知2通過で緊急(赤)。
//   数字とリングの両方に適用する。
//
// 入力:
//   - BtnA / BtnB 単押し: スタート/ストップ(トグル)
//   - 両ボタン長押し(ComboHeld): リセット
//   - 左右フリック: HID キー送信(Right/Left)
class TimerScreen : public Screen {
public:
    TimerScreen(PresenterTimer& timer, HidRemote& hid, AppConfig& config,
                PowerMonitor& power, TimeSync& timeSync);

    void draw(M5Canvas& canvas) override;
    void handleFlick(FlickDirection direction) override;
    void handleButton(ButtonEvent event) override;
    void handleTouch(const m5::touch_detail_t& detail) override;

    // 電球アイコンで切り替える「減光しない」モード。
    // 減光するかどうかはこの状態だけで決まる(main.cpp が参照する)。
    // アイコンの見た目と実際の挙動が常に一致するようにしている
    bool keepBright() const {
        return this->_keepBright;
    }

    // 外部給電の抜き差しを検知して電球の初期値を自動でセットする
    void update() override;

private:
    static constexpr int32_t RING_WIDTH_PX = 14;
    static constexpr int32_t RING_MARGIN_PX = 4;
    // 通知時刻ラベルをリング内縁からどれだけ内側に置くか
    // (小さすぎるとリングと重なって読めない)
    static constexpr int32_t ALERT_LABEL_INSET = 32;
    static constexpr uint8_t BATTERY_LOW_PERCENT = 20;

    PresenterTimer& _timer;
    HidRemote& _hid;
    AppConfig& _config;
    PowerMonitor& _power;
    TimeSync& _timeSync;

    bool _keepBright = false;   // 電球アイコンの状態(起動時は省電力側)
    bool _prevPowered = false;  // 前回見た外部給電の状態(抜き差しの検知用)
    bool _bulbPressed = false;  // 電球アイコンを押している最中か(表示用)

    static constexpr size_t MAX_ZONE_BOUNDS = 8;  // ゾーン区切りの上限

    void drawRemainingRing(M5Canvas& canvas);
    // ゾーン境目(通知タイミング)にその通知が鳴る時刻を添える
    void drawAlertMarkers(M5Canvas& canvas);
    // 残り時間 fromMs〜toMs の区間をリング上に描く(ゾーン色の塗り分け用)
    void drawRingSegment(M5Canvas& canvas, int32_t cx, int32_t cy, int32_t rOuter,
                         int32_t rInner, uint32_t fromMs, uint32_t toMs,
                         uint32_t durationMs, uint32_t color);
    void drawRemainingTime(M5Canvas& canvas);
    void drawInfoTexts(M5Canvas& canvas);  // 現在時刻 / 終了予定 / 経過時間
    void drawWifiIcon(M5Canvas& canvas);
    // 時刻ソース(NTP / RTC)の状態表示
    void drawTimeSourceLabels(M5Canvas& canvas);
    void drawBatteryIcon(
        M5Canvas& canvas);  // 電池マーク + %表示 + 充電中の雷マーク
    void drawChargingBolt(M5Canvas& canvas, int32_t cx, int32_t cy);
    void drawBleIcon(M5Canvas& canvas);
    void drawBrightIcon(M5Canvas& canvas);  // 常時点灯モードの電球アイコン
    bool hitTestBrightIcon(int32_t x, int32_t y) const;

    // 残り時間 → ゾーン色(通知閾値と連動)
    uint32_t zoneColor(uint32_t remainingMs) const;

    // リセット + 設定のプレゼン時間を再適用
    void resetTimer();
};
