#include "timer_screen.hpp"

#include <time.h>

#include "../app_config.hpp"
#include "../hid_remote.hpp"
#include "../power_monitor.hpp"
#include "../presenter_timer.hpp"
#include "../time_sync.hpp"

namespace {

// カラーパレット(uint32_t は RGB888 として解釈される)
constexpr uint32_t COLOR_NORMAL = 0x00C853;      // 緑: 通常ゾーン
constexpr uint32_t COLOR_WARNING = 0xFFB300;     // 琥珀: 警告ゾーン(通知1通過)
constexpr uint32_t COLOR_URGENT = 0xFF3D00;      // 赤: 緊急ゾーン(通知2通過)
constexpr uint32_t COLOR_RING_TRACK = 0x2A2A2A;  // リング背景トラック
constexpr uint32_t COLOR_TEXT_SUB = 0x9E9E9E;    // 補助テキスト
constexpr uint32_t COLOR_TEXT_LABEL = 0x616161;  // NOW / END のラベル
constexpr uint32_t COLOR_BATTERY_NORMAL = 0x00C853;  // 電池マーク通常色(緑)
constexpr uint32_t COLOR_BATTERY_LOW = 0xFF1744;     // 低残量
constexpr uint32_t COLOR_BLE_CONNECTED = 0x2196F3;   // BLE 接続中
constexpr uint32_t COLOR_CHARGING_BOLT = 0xFFEB3B;   // 充電中の雷マーク
constexpr uint32_t COLOR_WIFI_FAILED = 0x8E2A18;     // 時刻同期に失敗
constexpr uint32_t COLOR_BULB_ON = 0xFFC107;         // 常時点灯モード ON
constexpr uint32_t COLOR_BULB_OFF = 0x757575;        // 同 OFF(暗すぎない灰)
constexpr uint32_t COLOR_SRC_OFF = 0x757575;         // 使えていない時刻ソース

constexpr uint32_t BLINK_INTERVAL_MS = 500;  // TIME UP の点滅周期

// アイコン配置。経過時間の表示(ELAPSED_Y)より下に置く
constexpr int32_t ICON_Y = 356;
// 3つのアイコンの見た目の隙間が均等になるオフセット。
// 電池は本体34px+端子3px、BLE は約13px、WiFi は約36px 幅がある。
// BLE アイコン(とその真下の電球アイコン)は画面中央に合わせる
constexpr int32_t BATTERY_OFFSET_X = -58;
constexpr int32_t BLE_OFFSET_X = 0;
constexpr int32_t WIFI_OFFSET_X = 56;

// 時刻ソース表示(WiFi アイコンの右。上が NTP、下が RTC)
constexpr int32_t TIME_SRC_OFFSET_X = 78;
constexpr int32_t TIME_SRC_NTP_Y = ICON_Y - 9;
constexpr int32_t TIME_SRC_RTC_Y = ICON_Y + 9;

// 中央の大きな数字の周りに出す補助情報
// 電球アイコン(常時点灯モードの切替)。BLE アイコンの真下に置く
constexpr int32_t SCREEN_CENTER_X = 233;
constexpr int32_t BULB_Y = 404;
// タップ判定はアイコンより大幅に広く取る(周囲に他の操作要素が無いため、
// 多少ずれても拾えるようにして「押しても反応しない」を無くす)
constexpr int32_t BULB_HIT_LEFT = 185;
constexpr int32_t BULB_HIT_RIGHT = 281;
constexpr int32_t BULB_HIT_TOP = 380;
constexpr int32_t BULB_HIT_BOTTOM = 448;
// タップとみなす指の移動量の上限(これを超えるものはフリック扱い)
constexpr int32_t TAP_MOVE_LIMIT_PX = 30;

// 開始前は日付、開始後はタイマーの状態(PAUSE / TIME UP)を同じ場所に出す
constexpr int32_t STATUS_Y = 92;
constexpr int32_t CLOCK_Y = 150;  // 現在時刻 / 終了予定時刻
// 経過/全体は、中央の数字の下端(約281)とアイコン上端(約348)の中間に置く
constexpr int32_t ELAPSED_Y = 315;
constexpr int32_t CLOCK_LABEL_GAP = 8;  // ラベルと値の間隔
constexpr int32_t CLOCK_PAIR_GAP = 28;  // NOW と END の間隔

// リング上の通知位置に「その通知が鳴る時刻」を出す機能の有効/無効。
// リングのゾーン色分けだけで足りると判断して既定は無効。
// 再度出したいときは true にする(描画コードは drawAlertMarkers に残してある)
constexpr bool SHOW_ALERT_MARKERS = false;

// 曜日。tm_wday でそのまま引く(config の date_locale で切り替える)
constexpr const char* WEEKDAY_JA[] = {"日", "月", "火", "水",
                                      "木", "金", "土"};
constexpr const char* WEEKDAY_EN[] = {"Sun", "Mon", "Tue", "Wed",
                                      "Thu", "Fri", "Sat"};


}  // namespace

TimerScreen::TimerScreen(PresenterTimer& timer, HidRemote& hid,
                         AppConfig& config, PowerMonitor& power,
                         TimeSync& timeSync)
    : _timer(timer),
      _hid(hid),
      _config(config),
      _power(power),
      _timeSync(timeSync) {
}

void TimerScreen::draw(M5Canvas& canvas) {
    this->drawRemainingRing(canvas);
    if (SHOW_ALERT_MARKERS) {
        this->drawAlertMarkers(canvas);
    }
    this->drawInfoTexts(canvas);
    this->drawRemainingTime(canvas);
    this->drawBatteryIcon(canvas);
    this->drawBleIcon(canvas);
    this->drawWifiIcon(canvas);
    this->drawTimeSourceLabels(canvas);
    this->drawBrightIcon(canvas);
}

void TimerScreen::update() {
    // 外部給電の抜き差しで電球の状態を自動セットする。
    // 「つないだら点けっぱなし / 抜いたら省電力」が既定の期待に合うため。
    // 抜き差しが無い限りは手動のタップが優先される
    const bool powered = this->_power.isExternallyPowered();
    if (powered != this->_prevPowered) {
        this->_prevPowered = powered;
        this->_keepBright = powered;
    }
}

void TimerScreen::handleTouch(const m5::touch_detail_t& detail) {
    // 判定は「押し始めの位置」を基準にする。離した位置は指のずれで
    // 判定範囲から外れやすく、それが取りこぼしの原因になるため
    const bool baseOnIcon =
        this->hitTestBrightIcon(detail.base_x, detail.base_y);

    // 押している間はハイライトを出す(押せていることが即分かるように)
    this->_bulbPressed = detail.isPressed() && baseOnIcon;

    // wasClicked() は接触 500ms(M5Unified の _msecHold)以内のタップしか
    // 拾わない。押している長さによらず反応させるため「離した」ことを起点にする
    if (!detail.wasReleased() || !baseOnIcon) {
        return;
    }
    // 大きく動かした場合はフリック操作なのでトグルしない
    const int32_t dx = detail.x - detail.base_x;
    const int32_t dy = detail.y - detail.base_y;
    if (dx * dx + dy * dy > TAP_MOVE_LIMIT_PX * TAP_MOVE_LIMIT_PX) {
        return;
    }
    this->_keepBright = !this->_keepBright;
}

void TimerScreen::handleFlick(FlickDirection direction) {
    switch (direction) {
        case FlickDirection::Right:
            // 右フリック = 次のスライドへ(実機で使った感覚から向きを決定)
            this->_hid.sendNext();
            break;
        case FlickDirection::Left:
            this->_hid.sendPrev();
            break;
        default:
            break;
    }
}

void TimerScreen::handleButton(ButtonEvent event) {
    // 一般的なストップウォッチ(腕時計等)と同じ役割分担にしている:
    //   BtnB(右) = スタート / ストップ(トグル)
    //   BtnA(左) = リセット(長押し)
    // スタート/ストップを1つのボタンに集約し、リセットを別のボタンに離すことで
    // 操作を迷わず、かつ誤ってリセットしにくくしている。
    // リセットを長押しにしているのも、プレゼン中の誤操作で経過時間を
    // 失わないため(単押しリセットは押し間違えが怖い)
    switch (event) {
        case ButtonEvent::BClicked:
            // 満了後(超過カウント中)もここで止まる
            this->_timer.toggle();
            break;
        case ButtonEvent::AHeld:
        case ButtonEvent::ComboHeld:
            // 走行中/停止中を問わずリセットできる
            this->resetTimer();
            break;
        default:
            break;
    }
}

void TimerScreen::resetTimer() {
    // リセット時に設定のプレゼン時間を再適用する
    // (走行中に設定を変えた場合はここで初めて反映される)
    this->_timer.reset();
    this->_timer.setDurationMs(this->_config.presentationSec() * 1000UL);
}

void TimerScreen::drawRemainingRing(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2;
    const int32_t cy = canvas.height() / 2;
    const int32_t radius = (cx < cy) ? cx : cy;
    const int32_t rOuter = radius - RING_MARGIN_PX;
    const int32_t rInner = rOuter - RING_WIDTH_PX;

    // 背景トラック(常に全周)
    canvas.fillArc(cx, cy, rOuter, rInner, 0.0f, 360.0f, COLOR_RING_TRACK);

    const uint32_t durationMs = this->_timer.durationMs();
    const uint32_t remainingMs = this->_timer.remainingMs();
    if (durationMs == 0 || remainingMs == 0) {
        return;
    }

    // 残っている区間をゾーンごとに塗り分ける。
    // 通知の位置で色が変わるので、目盛りを打たずに
    // 「次の通知までどのくらいか」が分かる
    //
    // 区切りは有効な通知の閾値(残り時間)。昇順に並べて
    // [0, T2], [T2, T1], [T1, 残り] のように分割する
    uint32_t bounds[MAX_ZONE_BOUNDS];
    size_t boundCount = 0;
    for (const auto& alert : this->_config.alerts()) {
        if (!alert.enabled || boundCount >= MAX_ZONE_BOUNDS) {
            continue;
        }
        const uint32_t thresholdMs = alert.beforeSec * 1000UL;
        if (thresholdMs == 0 || thresholdMs >= remainingMs) {
            continue;  // まだ表示範囲に入っていない区切りは無視
        }
        // 昇順で挿入(通知は通常降順に並ぶため実質1〜2要素の並べ替え)
        size_t pos = boundCount;
        while (pos > 0 && bounds[pos - 1] > thresholdMs) {
            bounds[pos] = bounds[pos - 1];
            --pos;
        }
        bounds[pos] = thresholdMs;
        ++boundCount;
    }

    uint32_t lowerMs = 0;
    for (size_t i = 0; i <= boundCount; ++i) {
        const uint32_t upperMs = (i < boundCount) ? bounds[i] : remainingMs;
        if (upperMs > lowerMs) {
            // 区間の代表値(中点)でゾーン色を決める
            const uint32_t midMs = lowerMs + (upperMs - lowerMs) / 2;
            this->drawRingSegment(canvas, cx, cy, rOuter, rInner, lowerMs,
                                  upperMs, durationMs, this->zoneColor(midMs));
        }
        lowerMs = upperMs;
    }
}

void TimerScreen::drawAlertMarkers(M5Canvas& canvas) {
    // リング上のゾーン境目(= 通知タイミング)に、その通知が鳴る実時刻を添える。
    // 位置そのものが残り時間を表しているので、文字は実時刻にして
    // NOW / END と同じ「何時に何が起きるか」の情報に揃える
    const uint32_t durationMs = this->_timer.durationMs();
    const uint32_t remainingMs = this->_timer.remainingMs();
    if (durationMs == 0 || remainingMs == 0) {
        return;
    }

    const int32_t cx = canvas.width() / 2;
    const int32_t cy = canvas.height() / 2;
    const int32_t radius = (cx < cy) ? cx : cy;
    const int32_t rLabel =
        radius - RING_MARGIN_PX - RING_WIDTH_PX - ALERT_LABEL_INSET;

    // 現在時刻は getLocalTime() から取る。システム時刻が無効で RTC を直接
    // 読んだ場合でも、time(nullptr)(1970 年付近)ではなく正しい値になる
    struct tm nowLocal;
    time_t nowEpoch = 0;
    const bool timeValid = this->_timeSync.getLocalTime(&nowLocal, &nowEpoch);

    canvas.setTextDatum(middle_center);
    canvas.setFont(&fonts::Font2);
    canvas.setTextSize(1.0f);

    const auto& alerts = this->_config.alerts();
    for (size_t i = 0; i < alerts.size(); ++i) {
        if (!alerts[i].enabled) {
            continue;
        }
        const uint32_t thresholdMs = alerts[i].beforeSec * 1000UL;
        if (thresholdMs == 0 || thresholdMs >= remainingMs) {
            continue;  // 通過済み(または範囲外)の通知は出さない
        }

        // リングと同じ角度系(0°=3時位置、時計回りに増加、270°=12時位置)
        const float angleDeg =
            270.0f - 360.0f * (float)thresholdMs / (float)durationMs;
        const float rad = angleDeg * 0.0174532925f;
        const int32_t x = cx + (int32_t)((float)rLabel * cosf(rad));
        const int32_t y = cy + (int32_t)((float)rLabel * sinf(rad));

        char text[16];
        if (timeValid) {
            // 鳴る時刻 = 今 + (残り時間 - 閾値)
            const time_t fireEpoch =
                nowEpoch + (time_t)((remainingMs - thresholdMs) / 1000);
            struct tm fire;
            localtime_r(&fireEpoch, &fire);
            snprintf(text, sizeof(text), "%02d:%02d", fire.tm_hour, fire.tm_min);
        } else {
            // 時刻が分からないときは残り時間で示す
            const uint32_t sec = thresholdMs / 1000;
            snprintf(text, sizeof(text), "%lu:%02lu", (unsigned long)(sec / 60),
                     (unsigned long)(sec % 60));
        }
        // 通過後に入るゾーンの色に合わせる(1件目=琥珀、2件目以降=赤)
        canvas.setTextColor((i == 0) ? COLOR_WARNING : COLOR_URGENT);
        canvas.drawString(text, x, y);
    }
}

void TimerScreen::drawRingSegment(M5Canvas& canvas, int32_t cx, int32_t cy,
                                  int32_t rOuter, int32_t rInner,
                                  uint32_t fromMs, uint32_t toMs,
                                  uint32_t durationMs, uint32_t color) {
    const float sweep = 360.0f * (float)(toMs - fromMs) / (float)durationMs;
    if (sweep < 0.3f) {
        return;  // 細すぎて描けない
    }
    if (sweep >= 359.5f) {
        canvas.fillArc(cx, cy, rOuter, rInner, 0.0f, 360.0f, color);
        return;
    }
    // 12時位置(270°)が残り0の地点。実機確認の結果 fillArc は
    // angle0→angle1 が反時計回りに見える角度系なので、残り時間 t の位置は
    // 270° - 360°×(t/duration) になる(残るほど反時計回り側へ伸びる)
    const auto angleFor = [durationMs](uint32_t ms) {
        float angle = 270.0f - 360.0f * (float)ms / (float)durationMs;
        while (angle < 0.0f) {
            angle += 360.0f;
        }
        while (angle >= 360.0f) {
            angle -= 360.0f;
        }
        return angle;
    };
    canvas.fillArc(cx, cy, rOuter, rInner, angleFor(toMs), angleFor(fromMs),
                   color);
}

void TimerScreen::drawInfoTexts(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2;

    canvas.setTextDatum(middle_center);
    canvas.setFont(&fonts::FreeSansBold18pt7b);
    canvas.setTextSize(1.0f);
    canvas.setTextColor(COLOR_TEXT_SUB);

    // 補助情報は「小さいラベル + 値」で統一する。
    //   中央の数字の上: 実時刻のペア(NOW = 現在時刻 / END = 終了予定時刻)
    //   中央の数字の下: タイマー相対の値(経過 / 全体)
    // 実時刻どうし・タイマー相対どうしをまとめることで、矢印などの記号を
    // 使わずに関係が読めるようにしている。
    // 一時停止中だけ、空いている最上段に PAUSE を出す
    const auto labeledWidth = [&canvas](const char* label, const char* value,
                                        const lgfx::IFont* valueFont) {
        canvas.setFont(&fonts::Font2);
        const int32_t labelW = canvas.textWidth(label);
        canvas.setFont(valueFont);
        return labelW + CLOCK_LABEL_GAP + canvas.textWidth(value);
    };
    const auto drawLabeled = [&canvas](const char* label, const char* value,
                                       const lgfx::IFont* valueFont, int32_t left,
                                       int32_t y) {
        canvas.setTextDatum(middle_left);
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(COLOR_TEXT_LABEL);
        canvas.drawString(label, left, y);
        const int32_t labelW = canvas.textWidth(label);
        canvas.setFont(valueFont);
        canvas.setTextColor(COLOR_TEXT_SUB);
        canvas.drawString(value, left + labelW + CLOCK_LABEL_GAP, y);
    };

    // --- 最上段: 開始前は日付、開始後はタイマーの状態 ---
    // 同じ場所を使い回すことで行数を増やさない。走行中は何も出さない
    // (READY は「日付が出ている=まだ始まっていない」で分かるので文字にしない)
    const bool isReady =
        !this->_timer.isRunning() && this->_timer.elapsedMs() == 0;
    if (isReady) {
        struct tm now;
        if (this->_timeSync.getLocalTime(&now)) {
            const bool english = this->_config.isDateLocaleEnglish();
            const int wday =
                (now.tm_wday >= 0 && now.tm_wday <= 6) ? now.tm_wday : 0;
            char dateText[32];
            if (english) {
                // 英語圏では 2026/07/29(Wed) が不自然なので ISO 風にする
                snprintf(dateText, sizeof(dateText), "%04d-%02d-%02d (%s)",
                         now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
                         WEEKDAY_EN[wday]);
            } else {
                snprintf(dateText, sizeof(dateText), "%04d/%02d/%02d(%s)",
                         now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
                         WEEKDAY_JA[wday]);
            }
            canvas.setTextDatum(middle_center);
            canvas.setTextColor(COLOR_TEXT_SUB);
            if (english) {
                // ASCII だけなので他の表示と同じ書体で揃える(太字あり)。
                // 英語は文字数が多いぶん、日本語より小さめの号数で幅を揃える
                canvas.setFont(&fonts::FreeSansBold12pt7b);
                canvas.drawString(dateText, cx, STATUS_Y);
            } else {
                // 曜日を日本語で出すため日本語フォントを使う。
                // 日本語のボールドフォントが無いので、
                // 1px ずらして2回描いて太字に見せる
                canvas.setFont(&fonts::lgfxJapanGothic_28);
                canvas.drawString(dateText, cx, STATUS_Y);
                canvas.drawString(dateText, cx + 1, STATUS_Y);
            }
        }
    } else {
        const char* statusText = nullptr;
        uint32_t statusColor = COLOR_TEXT_SUB;
        if (this->_timer.isExpired()) {
            statusText = "TIME UP";
            statusColor = COLOR_URGENT;
        } else if (!this->_timer.isRunning()) {
            statusText = "PAUSE";
            statusColor = COLOR_WARNING;
        }
        if (statusText != nullptr) {
            canvas.setTextDatum(middle_center);
            canvas.setFont(&fonts::FreeSansBold12pt7b);
            canvas.setTextColor(statusColor);
            canvas.drawString(statusText, cx, STATUS_Y);
        }
    }

    // --- 中央の上: NOW / END(時刻を取得できるときだけ) ---
    // TimeSync::getLocalTime() はシステム時刻が無効なら RTC を直接読むので、
    // WiFi に繋がらない環境でも表示できる
    struct tm now;
    time_t nowEpoch = 0;
    if (this->_timeSync.getLocalTime(&now, &nowEpoch)) {
        char nowText[16];
        snprintf(nowText, sizeof(nowText), "%02d:%02d", now.tm_hour, now.tm_min);

        if (this->_timer.isExpired()) {
            // 満了後は終了予定が過去になるので現在時刻だけ出す
            const int32_t w =
                labeledWidth("NOW", nowText, &fonts::FreeSansBold18pt7b);
            drawLabeled("NOW", nowText, &fonts::FreeSansBold18pt7b, cx - w / 2,
                        CLOCK_Y);
        } else {
            // 終了予定 = 現在時刻 + 残り時間(停止中は「いま始めたら」の目安)
            const time_t endEpoch =
                nowEpoch + (time_t)(this->_timer.remainingMs() / 1000);
            struct tm end;
            localtime_r(&endEpoch, &end);
            char endText[16];
            snprintf(endText, sizeof(endText), "%02d:%02d", end.tm_hour,
                     end.tm_min);

            const int32_t nowW =
                labeledWidth("NOW", nowText, &fonts::FreeSansBold18pt7b);
            const int32_t endW =
                labeledWidth("END", endText, &fonts::FreeSansBold18pt7b);
            const int32_t left = cx - (nowW + CLOCK_PAIR_GAP + endW) / 2;
            drawLabeled("NOW", nowText, &fonts::FreeSansBold18pt7b, left,
                        CLOCK_Y);
            drawLabeled("END", endText, &fonts::FreeSansBold18pt7b,
                        left + nowW + CLOCK_PAIR_GAP, CLOCK_Y);
        }
    }

    // --- 中央の下: 経過 / 全体(設定したプレゼン時間も同時に分かる) ---
    const uint32_t elapsedSec = this->_timer.elapsedMs() / 1000;
    const uint32_t totalSec = this->_timer.durationMs() / 1000;
    char progressText[32];
    snprintf(progressText, sizeof(progressText), "%lu:%02lu / %lu:%02lu",
             (unsigned long)(elapsedSec / 60), (unsigned long)(elapsedSec % 60),
             (unsigned long)(totalSec / 60), (unsigned long)(totalSec % 60));
    const int32_t progressW =
        labeledWidth("ELAPSED", progressText, &fonts::FreeSansBold12pt7b);
    drawLabeled("ELAPSED", progressText, &fonts::FreeSansBold12pt7b,
                cx - progressW / 2, ELAPSED_Y);
    canvas.setTextDatum(middle_center);
}

void TimerScreen::drawRemainingTime(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2;
    const int32_t cy = canvas.height() / 2;
    const uint32_t remainingMs = this->_timer.remainingMs();
    const bool expired = this->_timer.isExpired();

    char timeText[16];
    uint32_t textColor;
    if (expired) {
        // 満了後は超過時間(カウントアップ)を赤で表示する
        const uint32_t overtimeMs =
            this->_timer.elapsedMs() - this->_timer.durationMs();
        const uint32_t totalSec = overtimeMs / 1000;
        snprintf(timeText, sizeof(timeText), "%lu:%02lu",
                 (unsigned long)(totalSec / 60),
                 (unsigned long)(totalSec % 60));
        textColor = COLOR_URGENT;
    } else {
        // 秒は切り上げ表示(残り 4:59.2 は「5:00」と出したい)
        const uint32_t totalSec = (remainingMs + 999) / 1000;
        snprintf(timeText, sizeof(timeText), "%lu:%02lu",
                 (unsigned long)(totalSec / 60),
                 (unsigned long)(totalSec % 60));
        textColor = this->zoneColor(remainingMs);
    }

    canvas.setTextDatum(middle_center);
    canvas.setFont(&fonts::Font7);
    canvas.setTextSize(2.0f);
    canvas.setTextColor(textColor);

    // 満了後も点滅させない(赤字で十分に目立ち、点滅は視線ノイズになるため)。
    // READY / TIME UP のラベルも出さない(色と数字で状態が分かる)
    canvas.drawString(timeText, cx, cy);
}

void TimerScreen::drawBatteryIcon(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2 + BATTERY_OFFSET_X;
    const int32_t cy = ICON_Y;

    // PowerMonitor(M5PM1 直読み)経由で取得する
    const int rawLevel =
        this->_power.batteryPercent();  // 0-100(取得不可時は -1)
    int32_t level = rawLevel;
    if (level < 0) {
        level = 0;
    } else if (level > 100) {
        level = 100;
    }

    // 「通電していたら雷マーク」: 外部給電(USB/5VINOUT)の検出で判定する
    const bool charging = this->_power.isExternallyPowered();

    const uint32_t color = (level <= BATTERY_LOW_PERCENT)
                               ? COLOR_BATTERY_LOW
                               : COLOR_BATTERY_NORMAL;

    // 本体外形 34x16 + 右端子 3x8
    constexpr int32_t bodyW = 34;
    constexpr int32_t bodyH = 16;
    const int32_t x = cx - bodyW / 2;
    const int32_t y = cy - bodyH / 2;
    canvas.drawRoundRect(x, y, bodyW, bodyH, 3, color);
    canvas.fillRect(x + bodyW, cy - 4, 3, 8, color);

    // 内側の塗り量で残量を表現
    constexpr int32_t fillMargin = 3;
    const int32_t fillMaxW = bodyW - fillMargin * 2;
    const int32_t fillW = fillMaxW * level / 100;
    if (fillW > 0) {
        canvas.fillRect(x + fillMargin, y + fillMargin, fillW,
                        bodyH - fillMargin * 2, color);
    }

    // 通電中(充電中)は電池マークの中央に雷マークを重ねる
    if (charging) {
        this->drawChargingBolt(canvas, cx, cy);
    }

    // 電池マークの下に小さく%表示(取得不可時は "--%" で切り分けられるように)
    char levelText[8];
    if (rawLevel < 0) {
        snprintf(levelText, sizeof(levelText), "--%%");
    } else {
        snprintf(levelText, sizeof(levelText), "%d%%", rawLevel);
    }
    canvas.setTextDatum(middle_center);
    canvas.setFont(&fonts::Font2);
    canvas.setTextSize(1.0f);
    canvas.setTextColor(COLOR_TEXT_SUB);
    canvas.drawString(levelText, cx, cy + bodyH / 2 + 12);
}

void TimerScreen::drawChargingBolt(M5Canvas& canvas, int32_t cx, int32_t cy) {
    // 稲妻(⚡)を上下2つの三角形で描く。
    // 塗り(緑/グレー)の上でも見えるよう、黒フチ → 黄色本体の順で重ね描きする
    const auto drawBolt = [&canvas](int32_t bx, int32_t by, int32_t grow,
                                    uint32_t boltColor) {
        canvas.fillTriangle(bx + 2 + grow, by - 7 - grow,  // 上三角形
                            bx - 4 - grow, by + 1 + grow, bx + 1 + grow,
                            by + 1 + grow, boltColor);
        canvas.fillTriangle(bx - 2 - grow, by + 7 + grow,  // 下三角形
                            bx + 4 + grow, by - 1 - grow, bx - 1 - grow,
                            by - 1 - grow, boltColor);
    };
    drawBolt(cx, cy, 1, 0x000000u);            // 黒フチ(ひと回り大きく)
    drawBolt(cx, cy, 0, COLOR_CHARGING_BOLT);  // 本体
}

void TimerScreen::drawBleIcon(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2 + BLE_OFFSET_X;
    const int32_t cy = ICON_Y;

    // 接続中は青の常時点灯、未接続(=アドバタイジング/ペアリング待ち)は
    // 青点滅で「接続待ち」を示す
    uint32_t color;
    if (this->_hid.isConnected()) {
        color = COLOR_BLE_CONNECTED;
    } else {
        const bool blinkOn = ((millis() / BLINK_INTERVAL_MS) % 2) == 0;
        color = blinkOn ? COLOR_BLE_CONNECTED : COLOR_RING_TRACK;
    }

    // Bluetooth ルーン(縦線 + 上下の折り返し + 交差線)
    constexpr int32_t h = 10;                                // 縦線の半分の高さ
    constexpr int32_t w = 6;                                 // 横方向の張り出し
    canvas.drawLine(cx, cy - h, cx, cy + h, color);          // 縦線
    canvas.drawLine(cx, cy - h, cx + w, cy - h / 2, color);  // 上折り返し
    canvas.drawLine(cx, cy + h, cx + w, cy + h / 2, color);  // 下折り返し
    canvas.drawLine(cx - w, cy - h / 2, cx + w, cy + h / 2, color);  // 交差線1
    canvas.drawLine(cx - w, cy + h / 2, cx + w, cy - h / 2, color);  // 交差線2
}

void TimerScreen::drawWifiIcon(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2 + WIFI_OFFSET_X;
    const int32_t cy = ICON_Y;

    // 接続状態をそのまま示す(BLE アイコンと同じ考え方)。
    // WiFi は時刻取得後に切断するので、同期完了後は「未接続」の暗い表示に戻る。
    // 同期できたかどうかは画面上部の時刻表示で分かる。失敗だけ暗い赤で残す
    uint32_t color;
    switch (this->_timeSync.status()) {
        case TimeSync::Status::Connecting: {
            const bool blinkOn = ((millis() / BLINK_INTERVAL_MS) % 2) == 0;
            color = blinkOn ? COLOR_BLE_CONNECTED : COLOR_RING_TRACK;
            break;
        }
        case TimeSync::Status::Failed:
            color = COLOR_WIFI_FAILED;
            break;
        default:
            color = COLOR_RING_TRACK;
            break;
    }

    // 電波マーク: 下端の点 + 上向きの円弧3本
    const int32_t baseY = cy + 9;
    canvas.fillCircle(cx, baseY, 2, color);
    for (int i = 1; i <= 3; ++i) {
        const int32_t r = i * 6;
        canvas.fillArc(cx, baseY, r, r - 2, 215.0f, 325.0f, color);
    }
}

void TimerScreen::drawTimeSourceLabels(M5Canvas& canvas) {
    // 時刻をどこから得ているかを示す。
    //   NTP 点灯 = 起動時の同期に成功し、RTC も更新できた
    //   RTC 点灯 = 時計表示に使える時刻を持っている(NTP 失敗時は RTC の値)
    //   両方グレー = 時刻が無い(時計・日付は表示されない)
    const int32_t x = canvas.width() / 2 + TIME_SRC_OFFSET_X;
    const bool ntpOk = this->_timeSync.status() == TimeSync::Status::Synced;
    const bool rtcOk = this->_timeSync.isTimeValid();

    canvas.setTextDatum(middle_left);
    canvas.setFont(&fonts::Font2);
    canvas.setTextSize(1.0f);
    canvas.setTextColor(ntpOk ? COLOR_BLE_CONNECTED : COLOR_SRC_OFF);
    canvas.drawString("NTP", x, TIME_SRC_NTP_Y);
    canvas.setTextColor(rtcOk ? COLOR_BLE_CONNECTED : COLOR_SRC_OFF);
    canvas.drawString("RTC", x, TIME_SRC_RTC_Y);
    canvas.setTextDatum(middle_center);
}

void TimerScreen::drawBrightIcon(M5Canvas& canvas) {
    // 電球アイコン。ON = 常時点灯(電池駆動でも減光しない)、
    // OFF = 無操作5秒で減光する省電力状態
    const int32_t cx = canvas.width() / 2 + BLE_OFFSET_X;
    const int32_t cy = BULB_Y;
    const bool on = this->_keepBright;
    const uint32_t color = on ? COLOR_BULB_ON : COLOR_BULB_OFF;

    // 押している間はハイライトの輪を出す(反応していることが即分かる)
    if (this->_bulbPressed) {
        canvas.drawCircle(cx, cy - 2, 20, COLOR_TEXT_LABEL);
    }

    if (on) {
        canvas.fillCircle(cx, cy - 2, 9, color);
        // 点灯中は光の線を放射状に添える
        canvas.drawLine(cx, cy - 15, cx, cy - 19, color);
        canvas.drawLine(cx - 11, cy - 9, cx - 15, cy - 12, color);
        canvas.drawLine(cx + 11, cy - 9, cx + 15, cy - 12, color);
    } else {
        canvas.drawCircle(cx, cy - 2, 9, color);
    }
    // 口金(2本線)
    canvas.fillRect(cx - 5, cy + 8, 10, 2, color);
    canvas.fillRect(cx - 4, cy + 12, 8, 2, color);
}

bool TimerScreen::hitTestBrightIcon(int32_t x, int32_t y) const {
    (void)SCREEN_CENTER_X;  // 判定は固定矩形で持つ(画面サイズは 466x466 固定)
    return x >= BULB_HIT_LEFT && x <= BULB_HIT_RIGHT && y >= BULB_HIT_TOP &&
           y <= BULB_HIT_BOTTOM;
}

uint32_t TimerScreen::zoneColor(uint32_t remainingMs) const {
    // 有効な通知閾値のうち、いくつ通過済みかでゾーンを決める。
    // 通知タイミングを変更すればゾーン色の切り替わりも自動で追随する。
    int passedCount = 0;
    for (const auto& alert : this->_config.alerts()) {
        if (!alert.enabled) {
            continue;
        }
        if (remainingMs <= alert.beforeSec * 1000UL) {
            ++passedCount;
        }
    }
    if (passedCount == 0) {
        return COLOR_NORMAL;
    }
    if (passedCount == 1) {
        return COLOR_WARNING;
    }
    return COLOR_URGENT;
}
