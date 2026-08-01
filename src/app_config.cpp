// AppConfig 実装(ステップ6)。
// LittleFS 上の /config.json を ArduinoJson v7 で読み書きする。

#include "app_config.hpp"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <M5Unified.h>

bool AppConfig::begin() {
    // マウント失敗時はフォーマットを試みる(初回起動やパーティション未初期化)
    if (!LittleFS.begin(/*formatOnFail=*/true)) {
        M5_LOGW("AppConfig: LittleFS mount failed, using defaults");
        this->applyDefaults();
        return false;
    }
    if (!this->load()) {
        // config.json が無い/壊れている場合はデフォルト値で復旧して保存する
        M5_LOGI("AppConfig: load failed, restoring defaults");
        this->applyDefaults();
        this->save();
    }
    return true;
}

bool AppConfig::load() {
    File file = LittleFS.open(CONFIG_PATH, "r");
    if (!file) {
        return false;
    }
    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, file);
    file.close();
    if (error) {
        M5_LOGW("AppConfig: parse error: %s", error.c_str());
        return false;
    }

    // 欠けているキーはデフォルト値のまま残す
    this->applyDefaults();

    // 秒指定(*_sec)。旧形式(*_min)しか無い場合は 60 倍して読み替える
    if (doc["presentation_sec"].is<uint16_t>()) {
        this->_presentationSec = doc["presentation_sec"];
    } else if (doc["presentation_min"].is<uint16_t>()) {
        this->_presentationSec =
            (uint16_t)doc["presentation_min"].as<uint16_t>() * 60;
    }

    if (doc["alerts"].is<JsonArray>()) {
        this->_alerts.clear();
        for (JsonObject alert : doc["alerts"].as<JsonArray>()) {
            AlertSetting setting;
            if (alert["before_sec"].is<uint16_t>()) {
                setting.beforeSec = alert["before_sec"];
            } else {
                setting.beforeSec = (uint16_t)(alert["before_min"] | 1) * 60;
            }
            setting.enabled = alert["enabled"] | true;
            this->_alerts.push_back(setting);
        }
    }

    const char* nextKey = doc["swipe_keys"]["next"];
    if (nextKey != nullptr) {
        this->_nextKeyName = nextKey;
    }
    const char* prevKey = doc["swipe_keys"]["prev"];
    if (prevKey != nullptr) {
        this->_prevKeyName = prevKey;
    }

    this->_brightness = doc["brightness"] | this->_brightness;
    this->_dimBrightness = doc["dim_brightness"] | this->_dimBrightness;

    const char* wifiSsid = doc["wifi"]["ssid"];
    if (wifiSsid != nullptr) {
        this->_wifiSsid = wifiSsid;
    }
    const char* wifiPassword = doc["wifi"]["password"];
    if (wifiPassword != nullptr) {
        this->_wifiPassword = wifiPassword;
    }
    const char* ntpServer = doc["ntp"]["server"];
    if (ntpServer != nullptr) {
        this->_ntpServer = ntpServer;
    }
    const char* timezone = doc["ntp"]["timezone"];
    if (timezone != nullptr) {
        this->_timezone = timezone;
    }
    const char* dateLocale = doc["date_locale"];
    if (dateLocale != nullptr) {
        this->_dateLocale = dateLocale;
    }

    // クランプと通知の整合補正(setPresentationSec が normalize も行う)
    this->setPresentationSec(this->_presentationSec);

    M5_LOGI("AppConfig: loaded (%u sec, %u alerts, locale=%s)",
            this->_presentationSec, (unsigned)this->_alerts.size(),
            this->_dateLocale.c_str());
    return true;
}

bool AppConfig::save() const {
    JsonDocument doc;
    doc["presentation_sec"] = this->_presentationSec;
    JsonArray alerts = doc["alerts"].to<JsonArray>();
    for (const auto& alert : this->_alerts) {
        JsonObject obj = alerts.add<JsonObject>();
        obj["before_sec"] = alert.beforeSec;
        obj["enabled"] = alert.enabled;
    }
    doc["swipe_keys"]["next"] = this->_nextKeyName;
    doc["swipe_keys"]["prev"] = this->_prevKeyName;
    doc["brightness"] = this->_brightness;
    doc["dim_brightness"] = this->_dimBrightness;
    doc["wifi"]["ssid"] = this->_wifiSsid;
    doc["wifi"]["password"] = this->_wifiPassword;
    doc["ntp"]["server"] = this->_ntpServer;
    doc["ntp"]["timezone"] = this->_timezone;
    doc["date_locale"] = this->_dateLocale;

    File file = LittleFS.open(CONFIG_PATH, "w");
    if (!file) {
        M5_LOGW("AppConfig: save open failed");
        return false;
    }
    const size_t written = serializeJson(doc, file);
    file.close();
    if (written == 0) {
        M5_LOGW("AppConfig: save write failed");
        return false;
    }
    M5_LOGI("AppConfig: saved (%u bytes)", (unsigned)written);
    return true;
}

void AppConfig::applyDefaults() {
    this->_presentationSec = 30 * 60;
    this->_alerts.clear();
    this->_alerts.push_back(AlertSetting{5 * 60, true});
    this->_alerts.push_back(AlertSetting{1 * 60, true});
    // 右スワイプ=次へ(RIGHT キー)/ 左スワイプ=戻る(LEFT キー)。
    // 画面にスライドが映っているわけではないので「指でページを送る」比喩は
    // 成立せず、リモコンと同じ「右=進む」の方が自然、という判断。
    // 送るキー名と向きが一致するので config を読んだだけで挙動が分かる。
    // M5Burner で書き込んだ場合は config.json が無くこの既定値で動くため、
    // ここがドキュメントとずれていると挙動が食い違う
    this->_nextKeyName = "RIGHT";
    this->_prevKeyName = "LEFT";
    this->_brightness = 80;
    this->_dimBrightness = 10;
    this->_wifiSsid = "";
    this->_wifiPassword = "";
    this->_ntpServer = "pool.ntp.org";
    this->_timezone = "JST-9";
    this->_dateLocale = "ja";
}

void AppConfig::setWifiCredentials(const String& ssid, const String& password) {
    this->_wifiSsid = ssid;
    this->_wifiPassword = password;
}

void AppConfig::setPresentationSec(uint16_t value) {
    if (value < PRESENTATION_SEC_MIN) {
        value = PRESENTATION_SEC_MIN;
    } else if (value > PRESENTATION_SEC_MAX) {
        value = PRESENTATION_SEC_MAX;
    }
    this->_presentationSec = value;
    this->normalize();
}

void AppConfig::setAlerts(const std::vector<AlertSetting>& alerts) {
    this->_alerts = alerts;
    this->normalize();
}

uint8_t AppConfig::keyNameToUsage(const String& name) {
    // HID Usage Table (Keyboard/Keypad Page 0x07)
    if (name == "RIGHT")
        return 0x4F;
    if (name == "LEFT")
        return 0x50;
    if (name == "DOWN")
        return 0x51;
    if (name == "UP")
        return 0x52;
    if (name == "PAGE_UP")
        return 0x4B;
    if (name == "PAGE_DOWN")
        return 0x4E;
    if (name == "SPACE")
        return 0x2C;
    if (name == "ENTER")
        return 0x28;
    M5_LOGW("Unknown key name: %s (fallback to RIGHT)", name.c_str());
    return 0x4F;
}

void AppConfig::normalize() {
    // 通知時刻はプレゼン時間未満にクランプする
    for (auto& alert : this->_alerts) {
        if (alert.beforeSec >= this->_presentationSec) {
            alert.beforeSec = (uint16_t)(this->_presentationSec - 1);
        }
        if (alert.beforeSec < ALERT_SEC_MIN) {
            alert.beforeSec = ALERT_SEC_MIN;
        }
    }
    // 通知は降順(通知1 > 通知2)に整列する。同値になった場合はそのまま許容
    // (エッジ検出は閾値ごとに独立なので動作上の問題はない)
    for (size_t i = 1; i < this->_alerts.size(); ++i) {
        if (this->_alerts[i].beforeSec > this->_alerts[i - 1].beforeSec) {
            const uint16_t upper = this->_alerts[i - 1].beforeSec;
            this->_alerts[i].beforeSec = upper;
        }
    }
}
