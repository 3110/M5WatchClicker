#pragma once

#include <Arduino.h>

class AppConfig;

// 起動時だけ WiFi に接続して NTP から時刻を取得し、RTC に書き込むクラス。
//
// 方針:
//   - WiFi は常時接続しない。時刻を取得できた(または失敗した)時点で切断し、
//     以降はバッテリーを食わないようにする
//   - 接続待ちはメインループから update() を回す非ブロッキング方式
//     (描画やタイマーを止めない)
//   - 起動時に RTC の値をシステム時刻へ反映するので、WiFi が使えない場所でも
//     前回同期した時刻で時計表示ができる
//   - SSID / パスワードは config.json か、BtnA を押しながら起動したときの
//     シリアルコンソール入力で設定する
class TimeSync {
public:
    enum class Status : uint8_t
    {
        Disabled,    // SSID 未設定(同期しない)
        Connecting,  // WiFi 接続中 / NTP 待ち
        Synced,      // 取得成功(RTC 更新済み)
        Failed,      // 接続または取得に失敗
    };

    // M5.begin() と AppConfig::begin() の後に呼ぶ(接続は非ブロッキング)
    void begin(AppConfig& config);

    // メインループから毎回呼ぶ
    void update();

    Status status() const {
        return this->_status;
    }

    // 時計表示に使える時刻を持っているか(RTC 同期済み or NTP 取得済み)
    bool isTimeValid() const;

    // 表示用のローカル時刻を得る。システム時刻が無効なときは RTC を直接読む
    // (WiFi に繋がらない環境でも、RTC に値があれば時計・日付を出すため)。
    // epochOut に UNIX 時刻も返す(終了予定時刻の計算などに使う)
    bool getLocalTime(struct tm* out, time_t* epochOut = nullptr) const;

    // BtnA を押しながら起動したときのシリアル入力(ブロッキング)。
    // 入力があって設定を保存したら true
    static bool promptCredentialsOverSerial(AppConfig& config);

private:
    static constexpr uint32_t CONNECT_TIMEOUT_MS = 15000;
    static constexpr uint32_t NTP_TIMEOUT_MS = 10000;

    // シリアル設定モードはタイムアウトしない(中止は BtnB)。
    // プロンプトの再表示間隔などは .cpp 側の定数で持つ

    enum class Phase : uint8_t
    {
        WaitWifi,
        WaitNtp,
        Done,
    };

    AppConfig* _config = nullptr;
    Status _status = Status::Disabled;
    Phase _phase = Phase::Done;
    uint32_t _startedAtMs = 0;

    void finish(Status status, bool wifiStarted);

    // RTC の値が妥当ならシステム時刻へ反映し、壊れていればシステム時刻を
    // 無効値に戻す。TZ も設定し直す。反映できたら true
    bool restoreSystemTimeFromRtc();

    // NTP で得た時刻を RTC に書いた後、読み戻して結果をログに出す
    void verifyRtcWrite(time_t expectedEpoch) const;
};
