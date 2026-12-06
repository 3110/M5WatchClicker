#pragma once

#include <M5PM1.h>
#include <M5Unified.h>

// M5PM1 を直接読んで電源情報を提供するクラス。
//
// 背景: StopWatch では M5Unified の M5.Power.isCharging() が充電状態を
// 返さないため、M5PM1 ライブラリを M5.In_I2C 経由で直接叩く。
// 外部給電の判定は VIN(USB-C 入力)の電圧閾値で行う。
// ※ getPowerSource() は enum 外の値を返すため使用しない。
//   5VINOUT は電池駆動時にデバイス自身が 5V を出力する双方向ポートのため
//   判定には使えない(いずれも実機確認済み)。
//
// I2C 読み取りは POLL_INTERVAL_MS 間隔でキャッシュし、描画ループ(約30fps)から
// 毎フレーム呼ばれてもバスを叩き過ぎないようにする。
class PowerMonitor {
public:
    static constexpr uint32_t POLL_INTERVAL_MS = 1000;

    // 外部給電判定の電圧閾値。USB 給電時 VIN/5VINOUT は約 5000mV、
    // 未接続時は 0 付近になるため、余裕を見て 4000mV とする
    static constexpr uint16_t EXTERNAL_POWER_MV = 4000;

    // %表示のふらつき対策:
    //   EMA(指数移動平均)で平滑化した上で、表示値との差が
    //   DISPLAY_HYSTERESIS_PERCENT 以上になったときだけ表示を更新する
    static constexpr float EMA_ALPHA = 0.3f;
    static constexpr int DISPLAY_HYSTERESIS_PERCENT = 2;

    // M5.begin() の後に呼ぶ(M5.In_I2C 初期化済みが前提)
    void begin();

    // 毎ループ呼ぶ(内部で POLL_INTERVAL_MS 間隔に間引く)
    void update();

    // 本体の NeoPixel LED を消灯する。
    // プレゼン中に光っていると目障りなので起動時に消す。
    // (LED は M5PM1 配下(NeoPixel データ + LED_EN)にあり、その M5PM1
    //  ハンドルを持つのがこのクラスだけなのでここに置いている)
    void turnOffLed();

    // 外部給電中か(USB/5VINOUT)。M5PM1 が使えない場合は
    // M5.Power.isCharging() にフォールバックする
    bool isExternallyPowered() const {
        return this->_externallyPowered;
    }

    // バッテリー残量 0-100。取得不可時は -1
    int batteryPercent() const {
        return this->_batteryPercent;
    }

    // バッテリー電圧 mV(取得不可時は 0)。デバッグ表示用
    uint16_t batteryMilliVolts() const {
        return this->_batteryMilliVolts;
    }

    // M5PM1 と直接通信できているか(%表示の "--" 切り分け用)
    bool isAvailable() const {
        return this->_available;
    }

private:
    M5PM1 _pm1;
    bool _available = false;
    uint32_t _lastPollMs = 0;

    bool _externallyPowered = false;
    int _batteryPercent = -1;   // 表示用(ヒステリシス適用後)
    float _percentEma = -1.0f;  // 平滑化後の内部値
    uint16_t _batteryMilliVolts = 0;

    void poll();

    // 電源オフ中も RTC/IMU の電源(LDO 3.3V)を保持するよう M5PM1 を設定する
    void keepRtcPoweredWhileOff();

    // LiPo の電圧-残量近似カーブ(区分線形)。
    // 外部給電中は充電電圧で高めに出る点に注意(フュエルゲージ非搭載のため)
    static int percentFromMilliVolts(uint16_t mv);
};
