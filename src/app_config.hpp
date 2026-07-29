#pragma once

#include <Arduino.h>

#include <vector>

// 通知1件分の設定。
// 振動パターンは設定せず決め打ち: リスト先頭(一番早い通知)から
// 短振動 x1, x2, ... と増え、時間切れは長振動 x(通知数+1)になる
struct AlertSetting
{
    uint16_t beforeSec;  // 残り何秒で通知するか
    bool enabled;        // 有効/無効
};

// LittleFS 上の /config.json を読み書きする設定クラス。
// 設定画面はワークコピーを編集し、確定時に setter → save() の順で反映する。
class AppConfig {
public:
    static constexpr const char* CONFIG_PATH = "/config.json";
    static constexpr uint16_t PRESENTATION_SEC_MIN = 10;        // 10秒
    static constexpr uint16_t PRESENTATION_SEC_MAX = 90 * 60;  // 90分
    static constexpr uint16_t ALERT_SEC_MIN = 1;

    // LittleFS をマウントして load() する。
    // config.json が無い/壊れている場合はデフォルト値で復旧する。
    bool begin();
    bool load();
    bool save() const;
    void applyDefaults();

    uint16_t presentationSec() const {
        return this->_presentationSec;
    }
    void setPresentationSec(uint16_t value);

    std::vector<AlertSetting>& alerts() {
        return this->_alerts;
    }
    const std::vector<AlertSetting>& alerts() const {
        return this->_alerts;
    }
    void setAlerts(const std::vector<AlertSetting>& alerts);

    const String& nextKeyName() const {
        return this->_nextKeyName;
    }
    const String& prevKeyName() const {
        return this->_prevKeyName;
    }
    uint8_t brightness() const {
        return this->_brightness;
    }

    // NTP 時刻同期用。SSID が空なら同期しない
    const String& wifiSsid() const {
        return this->_wifiSsid;
    }
    const String& wifiPassword() const {
        return this->_wifiPassword;
    }
    const String& ntpServer() const {
        return this->_ntpServer;
    }
    // POSIX TZ 形式("JST-9" など)
    const String& timezone() const {
        return this->_timezone;
    }

    // 日付表示のロケール("ja" / "en")。曜日の言語と書式が変わる
    const String& dateLocale() const {
        return this->_dateLocale;
    }
    bool isDateLocaleEnglish() const {
        return this->_dateLocale == "en";
    }
    void setWifiCredentials(const String& ssid, const String& password);
    uint8_t dimBrightness() const {
        return this->_dimBrightness;
    }

    // "RIGHT" / "LEFT" / "PAGE_UP" / "PAGE_DOWN" / "SPACE" などの
    // キー名を HID Usage ID (Keyboard/Keypad Page) に変換する
    static uint8_t keyNameToUsage(const String& name);

private:
    uint16_t _presentationSec = 30 * 60;
    std::vector<AlertSetting> _alerts;
    String _nextKeyName = "RIGHT";
    String _prevKeyName = "LEFT";
    uint8_t _brightness = 80;     // 通常輝度 %
    uint8_t _dimBrightness = 10;  // 減光時輝度 %(無操作時の省電力用)

    String _wifiSsid;      // 空なら NTP 同期をしない
    String _wifiPassword;  // ※ LittleFS 上に平文で保存される点に注意
    String _ntpServer = "pool.ntp.org";
    String _timezone = "JST-9";
    String _dateLocale = "ja";

    // 「通知時刻 < プレゼン時間」「通知は降順(5分前 > 1分前)」の整合補正
    void normalize();
};
