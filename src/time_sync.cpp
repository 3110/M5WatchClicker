#include "time_sync.hpp"

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <time.h>

#include "app_config.hpp"

namespace {

constexpr int MAX_READ_PER_LOOP = 256;

// RTC の値が時計として使えるか。
// 電源が落ちた後などは範囲外の値(実機で 2130-01-00 を観測)が入っていることが
// あり、そのまま変換するとエポックが 32bit を超えて折り返し、
// 1993 年のような無関係な日付になってしまう
bool isPlausibleRtc(const m5::rtc_datetime_t& dt) {
    return dt.date.year >= 2020 && dt.date.year <= 2099 && dt.date.month >= 1 &&
           dt.date.month <= 12 && dt.date.date >= 1 && dt.date.date <= 31 &&
           dt.time.hours <= 23 && dt.time.minutes <= 59 && dt.time.seconds <= 59;
}

// UTC の tm を UNIX 時刻へ変換する。
// timegm() は ESP-IDF の newlib に無く、mktime() はローカル時刻として
// 解釈してしまうため自前で計算する
time_t utcToEpoch(const struct tm& utc) {
    static const int32_t CUMULATIVE_DAYS[12] = {0,   31,  59,  90,  120, 151,
                                                181, 212, 243, 273, 304, 334};
    if (utc.tm_mon < 0 || utc.tm_mon > 11) {
        return 0;
    }
    const int32_t year = utc.tm_year + 1900;
    // 1970-01-01 からその年の 1/1 までの日数(閏日を含む)
    int64_t days = (int64_t)(year - 1970) * 365 + ((year - 1969) / 4) -
                   ((year - 1901) / 100) + ((year - 1601) / 400);
    days += CUMULATIVE_DAYS[utc.tm_mon];
    const bool leap =
        ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
    if (leap && utc.tm_mon >= 2) {
        days += 1;
    }
    days += utc.tm_mday - 1;
    return (time_t)(days * 86400LL + utc.tm_hour * 3600LL + utc.tm_min * 60LL +
                    utc.tm_sec);
}

// プロンプトを出して1行読む。タイムアウトはせず、中止は BtnB(false を返す)。
//
// プロンプトは1回だけ出す。ただし USB CDC はリセット直後にホストが再列挙する
// ため、モニタを開くのが間に合わないことがある。繋がり直したときだけ
// 出し直して、それ以外は静かにしておく。
// available() と read() の実装差で無限ループに陥らないよう、
// 1周あたりの読み取り数を制限し read() の負値も見る。
bool readLineWithPrompt(String& out, const char* prompt, bool echo) {
    out = "";
    bool promptShown = false;
    bool wasConnected = false;

    for (;;) {
        const bool connected = (bool)Serial;
        if (!promptShown || (connected && !wasConnected)) {
            Serial.print(prompt);
            promptShown = true;
        }
        wasConnected = connected;

        int remaining = Serial.available();
        for (int i = 0; i < MAX_READ_PER_LOOP && remaining > 0; ++i, --remaining) {
            const int raw = Serial.read();
            if (raw < 0) {
                break;  // available() と食い違う実装への保険
            }
            const char c = (char)raw;
            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                Serial.println();
                return true;
            }
            if (c == 0x08 || c == 0x7F) {  // BS / DEL
                if (out.length() > 0) {
                    out.remove(out.length() - 1);
                    if (echo) {
                        Serial.print("\b \b");
                    }
                }
                continue;
            }
            out += c;
            if (echo) {
                Serial.print(c);  // モニタ側はローカルエコーしないので自前で返す
            } else {
                Serial.print('*');
            }
        }

        M5.update();
        if (M5.BtnB.isPressed()) {
            Serial.println();
            return false;
        }
        delay(10);
    }
}

}  // namespace

void TimeSync::begin(AppConfig& config) {
    this->_config = &config;

    // 表示用のタイムゾーンを先に設定しておく(NTP 前でも RTC の値を
    // ローカル時刻として表示できるようにするため)
    setenv("TZ", config.timezone().c_str(), 1);
    tzset();

    // RTC に前回の時刻が残っていればシステム時刻へ反映する。
    // これで WiFi が使えない場所でも時計表示ができる。
    // ※ M5Unified の setSystemTimeFromRtc() は RTC の値を UTC として
    //   解釈するため、RTC には必ず UTC を書くこと(下の同期処理も同様)
    //
    // 電源喪失フラグ(RX8130 の VBLF)は時刻を書いてもクリアされないので、
    // これを復元の条件にすると「一度でも電源が落ちたら以後ずっと復元しない」
    // ことになる。フラグは警告ログに留め、値が使えるかは年で判断する
    // (isTimeValid() が 2016 年以前を無効として弾く)
    if (M5.Rtc.isEnabled()) {
        if (M5.Rtc.getVoltLow()) {
            M5_LOGW("TimeSync: RTC volt-low flag is set (time may be stale)");
        }
        // 壊れた値でシステム時刻を汚さないよう、妥当性を確認してから反映する。
        // M5.begin() は RTC の値を検査せずにシステム時刻へ入れているため、
        // 壊れていた場合はここでシステム時刻を無効値に戻す
        this->restoreSystemTimeFromRtc();

        // 復元できたかどうかを残す(時計が出ない原因の切り分け用)
        const time_t restored = time(nullptr);
        struct tm restoredLocal;
        localtime_r(&restored, &restoredLocal);
        if (this->isTimeValid()) {
            M5_LOGI("TimeSync: restored from RTC %04d-%02d-%02d %02d:%02d:%02d",
                    restoredLocal.tm_year + 1900, restoredLocal.tm_mon + 1,
                    restoredLocal.tm_mday, restoredLocal.tm_hour,
                    restoredLocal.tm_min, restoredLocal.tm_sec);
        } else {
            M5_LOGW("TimeSync: RTC has no usable time (year=%d)",
                    restoredLocal.tm_year + 1900);
        }
    }

    if (config.wifiSsid().length() == 0) {
        M5_LOGI("TimeSync: wifi ssid is empty, skip time sync");
        this->_status = Status::Disabled;
        this->_phase = Phase::Done;
        return;
    }

    WiFi.mode(WIFI_STA);
    WiFi.begin(config.wifiSsid().c_str(), config.wifiPassword().c_str());
    this->_status = Status::Connecting;
    this->_phase = Phase::WaitWifi;
    this->_startedAtMs = millis();
    M5_LOGI("TimeSync: connecting to \"%s\"", config.wifiSsid().c_str());
}

void TimeSync::update() {
    switch (this->_phase) {
        case Phase::WaitWifi: {
            const wl_status_t wifiStatus = WiFi.status();
            // 認証失敗や SSID 不在は待っても状況が変わらないので即座に諦める
            // (タイムアウトまで15秒待つと起動が遅く感じるため)
            if (wifiStatus == WL_CONNECT_FAILED ||
                wifiStatus == WL_NO_SSID_AVAIL) {
                M5_LOGW(
                    "TimeSync: wifi connect failed (status=%d). "
                    "check password / 2.4GHz band / WPA2",
                    (int)wifiStatus);
                this->finish(Status::Failed, true);
                break;
            }
            if (wifiStatus == WL_CONNECTED) {
                M5_LOGI("TimeSync: wifi connected (%s), requesting ntp",
                        WiFi.localIP().toString().c_str());
                configTzTime(this->_config->timezone().c_str(),
                             this->_config->ntpServer().c_str());
                this->_phase = Phase::WaitNtp;
                this->_startedAtMs = millis();
            } else if (millis() - this->_startedAtMs > CONNECT_TIMEOUT_MS) {
                M5_LOGW("TimeSync: wifi connect timeout (status=%d)",
                        (int)wifiStatus);
                this->finish(Status::Failed, true);
            }
            break;
        }

        case Phase::WaitNtp: {
            // 「時刻が妥当か」で判定すると、RTC から復元済みの古い時刻を
            // NTP 取得と誤認してしまう。SNTP の同期完了ステータスで判定する
            if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
                const time_t nowEpoch = time(nullptr);
                // RTC には UTC を書く(setSystemTimeFromRtc が UTC として
                // 読むため。ローカル時刻を書くと起動のたびに時差分ずれる)
                struct tm utcTime;
                gmtime_r(&nowEpoch, &utcTime);
                // 0.2.x の setDateTime() は戻り値が無いので読み戻しで確認する
                M5.Rtc.setDateTime(&utcTime);
                this->verifyRtcWrite(nowEpoch);

                struct tm localTime;
                localtime_r(&nowEpoch, &localTime);
                M5_LOGI("TimeSync: synced %04d-%02d-%02d %02d:%02d:%02d (local)",
                        localTime.tm_year + 1900, localTime.tm_mon + 1,
                        localTime.tm_mday, localTime.tm_hour, localTime.tm_min,
                        localTime.tm_sec);
                this->finish(Status::Synced, true);
            } else if (millis() - this->_startedAtMs > NTP_TIMEOUT_MS) {
                M5_LOGW("TimeSync: ntp timeout");
                this->finish(Status::Failed, true);
            }
            break;
        }

        default:
            break;
    }
}

void TimeSync::finish(Status status, bool wifiStarted) {
    this->_status = status;
    this->_phase = Phase::Done;
    if (wifiStarted) {
        // 常時接続は不要。成否にかかわらず WiFi を止めて省電力にする
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        M5_LOGI("TimeSync: wifi off");
    }
    if (status == Status::Failed && this->_config != nullptr &&
        M5.Rtc.isEnabled()) {
        // 同期に失敗したときは RTC の値をシステム時刻へ入れ直す。
        // WiFi/SNTP の初期化でシステム時刻が触られていても時計を出せるようにする
        // (壊れた RTC の値は入れない)
        this->restoreSystemTimeFromRtc();
        struct tm localTime;
        if (this->getLocalTime(&localTime)) {
            M5_LOGI("TimeSync: fell back to RTC %04d-%02d-%02d %02d:%02d:%02d",
                    localTime.tm_year + 1900, localTime.tm_mon + 1,
                    localTime.tm_mday, localTime.tm_hour, localTime.tm_min,
                    localTime.tm_sec);
        } else {
            M5_LOGW("TimeSync: no usable time after failure");
        }
    }
}

bool TimeSync::restoreSystemTimeFromRtc() {
    m5::rtc_datetime_t raw;
    const bool rtcUsable = M5.Rtc.getDateTime(&raw) && isPlausibleRtc(raw);
    if (rtcUsable) {
        M5_LOGI("TimeSync: RTC holds %04d-%02d-%02d %02d:%02d:%02d (UTC)",
                raw.date.year, raw.date.month, raw.date.date, raw.time.hours,
                raw.time.minutes, raw.time.seconds);
        M5.Rtc.setSystemTimeFromRtc();
    } else {
        M5_LOGW("TimeSync: RTC value is broken (%04d-%02d-%02d %02d:%02d), "
                "ignoring it",
                raw.date.year, raw.date.month, raw.date.date, raw.time.hours,
                raw.time.minutes);
        // M5.begin() などが壊れた値を入れていると、変換結果が偶然
        // 2016 年以降になって「有効な時刻」として表示されかねない。
        // 無効値(エポック 0)に戻して時計を出さないようにする
        const timeval zero = {0, 0};
        settimeofday(&zero, nullptr);
    }
    // setSystemTimeFromRtc() は内部で TZ を "GMT0" に差し替えてから復元するが、
    // 退避に getenv() が返すポインタを使っているため、復元時には既に
    // "GMT0" に上書きされている(さらに復元後の tzset() も無い)。
    // 結果 TZ が UTC のまま残り時計が UTC 表示になるので、ここで戻す
    if (this->_config != nullptr) {
        setenv("TZ", this->_config->timezone().c_str(), 1);
        tzset();
    }
    return rtcUsable;
}

void TimeSync::verifyRtcWrite(time_t expectedEpoch) const {
    // 書き込みに失敗していると次回オフライン起動で時計が出ないので、
    // 読み戻して確かめておく(原因の切り分け用)
    m5::rtc_datetime_t back;
    if (!M5.Rtc.getDateTime(&back) || !isPlausibleRtc(back)) {
        M5_LOGW("TimeSync: RTC write failed (read-back is invalid)");
        return;
    }
    struct tm backUtc = {};
    backUtc.tm_year = back.date.year - 1900;
    backUtc.tm_mon = back.date.month - 1;
    backUtc.tm_mday = back.date.date;
    backUtc.tm_hour = back.time.hours;
    backUtc.tm_min = back.time.minutes;
    backUtc.tm_sec = back.time.seconds;
    const long diff = (long)(utcToEpoch(backUtc) - expectedEpoch);
    if (diff < -2 || diff > 2) {
        M5_LOGW("TimeSync: RTC read-back mismatch (%ld sec)", diff);
    } else {
        M5_LOGI("TimeSync: RTC updated %04d-%02d-%02d %02d:%02d:%02d (UTC)",
                back.date.year, back.date.month, back.date.date,
                back.time.hours, back.time.minutes, back.time.seconds);
    }
}

bool TimeSync::isTimeValid() const {
    struct tm localTime;
    return this->getLocalTime(&localTime);
}

bool TimeSync::getLocalTime(struct tm* out, time_t* epochOut) const {
    if (out == nullptr) {
        return false;
    }
    // ::getLocalTime(&t, 0) は millis() の進み具合によってループ本体を実行せず
    // false を返すことがある(描画のちらつきの原因になる)ため使わない
    time_t nowEpoch = time(nullptr);
    localtime_r(&nowEpoch, out);
    if (out->tm_year > (2016 - 1900)) {
        if (epochOut != nullptr) {
            *epochOut = nowEpoch;
        }
        return true;
    }

    // システム時刻が無効でも、RTC に妥当な値が残っていればそれを使う。
    // (RTC には UTC を書いているので UTC として解釈する)
    if (!M5.Rtc.isEnabled()) {
        return false;
    }
    m5::rtc_datetime_t dt;
    if (!M5.Rtc.getDateTime(&dt) || !isPlausibleRtc(dt)) {
        return false;
    }
    struct tm utcTime = {};
    utcTime.tm_year = dt.date.year - 1900;
    utcTime.tm_mon = dt.date.month - 1;
    utcTime.tm_mday = dt.date.date;
    utcTime.tm_hour = dt.time.hours;
    utcTime.tm_min = dt.time.minutes;
    utcTime.tm_sec = dt.time.seconds;
    utcTime.tm_isdst = 0;
    nowEpoch = utcToEpoch(utcTime);
    if (nowEpoch <= 0) {
        return false;
    }
    localtime_r(&nowEpoch, out);
    if (epochOut != nullptr) {
        *epochOut = nowEpoch;
    }
    return true;
}

bool TimeSync::promptCredentialsOverSerial(AppConfig& config) {
    // 起動時のノイズを捨てる。件数を制限して、read() が負値を返す環境でも
    // ここで止まらないようにする
    for (int i = 0; i < MAX_READ_PER_LOOP && Serial.available() > 0; ++i) {
        if (Serial.read() < 0) {
            break;
        }
    }

    Serial.println();
    Serial.println("=== WiFi setup (used for NTP time sync) ===");
    Serial.printf("current SSID: \"%s\" (password: %s)\n",
                  config.wifiSsid().c_str(),
                  config.wifiPassword().length() > 0 ? "set" : "empty");
    Serial.println("Enter alone = keep current, \"-\" = clear");
    Serial.println("press BtnB on the device to cancel");
    M5_LOGI("WiFi setup: waiting for input on serial (BtnB to cancel)");

    // SSID とパスワードは独立して更新できる(片方だけ変えたいときのため)
    String ssidInput;
    if (!readLineWithPrompt(ssidInput, "SSID> ", /*echo=*/true)) {
        Serial.println("cancelled");
        return false;
    }
    ssidInput.trim();

    String passwordInput;
    if (!readLineWithPrompt(passwordInput, "PASSWORD> ", /*echo=*/false)) {
        Serial.println("cancelled");
        return false;
    }
    passwordInput.trim();

    const String ssid = (ssidInput.length() == 0) ? config.wifiSsid()
                        : (ssidInput == "-")      ? String("")
                                                  : ssidInput;
    const String password = (passwordInput.length() == 0)
                                ? config.wifiPassword()
                            : (passwordInput == "-") ? String("")
                                                     : passwordInput;

    if (ssid == config.wifiSsid() && password == config.wifiPassword()) {
        Serial.println("unchanged, keeping current settings");
        return false;
    }

    config.setWifiCredentials(ssid, password);
    const bool saved = config.save();
    Serial.printf("saved: ssid=\"%s\" (%s)\n", ssid.c_str(),
                  saved ? "ok" : "save failed");
    return saved;
}
