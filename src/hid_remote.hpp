#pragma once

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>

#include <string>

// BLE 複合 HID デバイス(キーボード + マウスを 1 つの Report Map に同居)。
// スライド送り/戻しはキーボードレポート(Right/Left など)で送信する。
// マウスは将来の拡張用(IMU
// 空中マウス等)としてレポートマップに定義だけしておく。
//
// 接続管理: 切断時は自動でアドバタイジングを再開する(コールバックは cpp
// 側で実装)。
//
// キータップは press 送信 → KEY_RELEASE_DELAY_MS 後に update() が release を
// 送る非ブロッキング方式。press/release を連続送信(<1ms)すると両通知が
// 同一コネクションイベントに乗り、macOS がキー入力として認識しない
// (実機検証で判明)。
class HidRemote {
public:
    void begin(const char* deviceName);

    // メインループから毎回呼ぶ(保留中の release レポート送信)
    void update();

    bool isConnected() const;

    // AppConfig::keyNameToUsage() で変換した Usage ID を設定する
    void setKeys(uint8_t nextUsage, uint8_t prevUsage);

    void sendNext();  // スライド送り
    void sendPrev();  // スライド戻し

    // 単発のキータップ(press → 遅延 release)。未接続時は何もしない
    void sendKeyTap(uint8_t usage);

    // 将来拡張用: bit0=左 / bit1=右 / bit2=中
    void sendMouseClick(uint8_t buttonMask);

    // BLE バッテリーサービスへ残量%を反映(接続中は notify も行う)
    void setBatteryLevel(uint8_t percent);

private:
    static constexpr uint8_t REPORT_ID_KEYBOARD = 1;
    static constexpr uint8_t REPORT_ID_MOUSE = 2;

    // press → release の間隔。実機検証(macOS)で 20ms 空ければ全キーが
    // 認識されることを確認済み。0ms だと接続直後の1回しか認識されない
    static constexpr uint32_t KEY_RELEASE_DELAY_MS = 20;

    std::string _deviceName;  // アドバタイジング再設定用に保持
    NimBLEServer* _server = nullptr;
    NimBLEHIDDevice* _hid = nullptr;
    NimBLECharacteristic* _keyboardInput = nullptr;
    NimBLECharacteristic* _mouseInput = nullptr;
    uint8_t _nextUsage = 0x4F;  // Right Arrow
    uint8_t _prevUsage = 0x50;  // Left Arrow

    bool _releasePending = false;  // release レポート送信待ちか
    uint32_t _releaseAtMs = 0;     // release を送る時刻

    void sendKeyRelease();
    void startAdvertising();

    // NimBLEServerCallbacks の実装は cpp 側に置く
    class ServerCallbacks;
    ServerCallbacks* _serverCallbacks = nullptr;
};
