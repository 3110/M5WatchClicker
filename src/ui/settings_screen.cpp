// SettingsScreen 実装(ステップ6)。
// 値は MM:SS 表示の単一値(内部は秒)。分/秒の桁を選ぶ概念は持たず、
// 増減は物理ボタン専用(A=− / B=+)。押し続けると刻みが自動で上がり、
// 1秒より大きい刻みでは切りのいい値にスナップする。
// Combo=次の項目、ComboHeld=ON/OFF。
// タッチは「項目の選択」と「通知の ON/OFF ボタン」だけに使う。
// 編集はワークコピーに対して行い、onExit()(上下フリックで画面を離れるとき)に
// AppConfig へ反映して保存する。

#include "settings_screen.hpp"

#include <algorithm>
#include <cmath>

#include "../alert_manager.hpp"
#include "../presenter_timer.hpp"

namespace {

// カラーパレット
constexpr uint32_t COLOR_TITLE = 0xFFFFFF;           // タイトル
constexpr uint32_t COLOR_LABEL = 0x9E9E9E;           // 項目ラベル
constexpr uint32_t COLOR_VALUE = 0xFFFFFF;           // 値(有効)
constexpr uint32_t COLOR_VALUE_DISABLED = 0x616161;  // 値(無効な通知)
constexpr uint32_t COLOR_ON = 0x00C853;              // ON ボタン(緑)
constexpr uint32_t COLOR_OFF = 0x9E9E9E;             // OFF ボタン(グレー)
constexpr uint32_t COLOR_ON_TEXT = 0x000000;         // ON ボタンの文字
constexpr uint32_t COLOR_BOX_SELECTED = 0x2196F3;    // 選択枠 + フィールド下線
constexpr uint32_t COLOR_BOX_NORMAL = 0x424242;      // 非選択枠
constexpr uint32_t COLOR_BOX_INVALID = 0xFF3D00;     // 不正な設定の枠(赤)
constexpr uint32_t COLOR_BUTTON_BG = 0x2A2A2A;       // OFF ボタンの背景
constexpr uint32_t COLOR_HINT = 0x616161;            // 画面下部ヒント

// レイアウト(466x466 円形。項目3枠が円に収まるよう中央寄せ)
constexpr int32_t TITLE_Y = 62;
// タイトルはダイヤル有効/無効の切替ボタンとして機能する
// 項目枠は外周のダイヤルリングに重ならない幅にする
// (下段 ALERT2 の角が最も外側に来るので、そこが収まる幅にしている)
constexpr int32_t BOX_X = 90;
constexpr int32_t BOX_W = 286;
constexpr int32_t ITEM_TOP = 104;
constexpr int32_t ITEM_H = 86;
constexpr int32_t ITEM_GAP = 10;
// 操作説明。外周のダイヤルリングに重ならない高さに置く
constexpr int32_t HINT_Y = 410;

// ON/OFF ボタン(枠の右端。タッチしやすいよう枠の高さいっぱいに近い大きさ)
constexpr int32_t ONOFF_W = 96;
constexpr int32_t ONOFF_H = 60;
constexpr int32_t ONOFF_MARGIN = 10;
constexpr int32_t ONOFF_X = BOX_X + BOX_W - ONOFF_MARGIN - ONOFF_W;
constexpr int32_t ONOFF_OFFSET_Y = (ITEM_H - ONOFF_H) / 2;

// 値(MM:SS)は ON/OFF ボタンを除いた左側の領域に中央寄せする。
// TIME 項目にボタンは無いが、桁位置を揃えるため同じ中心を使う
constexpr int32_t VALUE_CENTER_X = (BOX_X + ONOFF_X) / 2;
constexpr int32_t COLON_GAP = 10;  // 分:秒 のコロン左右の間隔

// 連続変更の加速段: streak 回数がこの値以上なら対応する刻み(秒)を使う。
// InputManager のリピートは 600ms 後に開始し 150ms 間隔なので、
// 押しっぱなしにすると概ね 1秒 → 5秒 → 15秒 → 1分 → 5分 と上がっていく
struct AdjustStep {
    int minStreak;
    int stepSec;
};
constexpr AdjustStep ADJUST_STEPS[] = {
    {35, 300}, {20, 60}, {10, 15}, {4, 5}, {0, 1},
};

int stepSecForStreak(int streak) {
    for (const auto& entry : ADJUST_STEPS) {
        if (streak >= entry.minStreak) {
            return entry.stepSec;
        }
    }
    return 1;
}

// ダイヤル操作の外周リング
constexpr int32_t DIAL_RING_MARGIN = 2;
constexpr int32_t DIAL_RING_WIDTH = 10;

int32_t itemY(int index) {
    return ITEM_TOP + index * (ITEM_H + ITEM_GAP);
}

// 上下スワイプ専用の帯。項目枠の幅で、最上段の枠より上(タイトル)と
// 最下段の枠より下(ヒント文)。ここから始めたドラッグはダイヤルにしない。
// 外周のダイヤルリング付近(中心から DIAL_RING_ZONE_RADIUS より外)は除く
constexpr int32_t DIAL_RING_ZONE_RADIUS = 205;

bool isSwipeZone(int32_t x, int32_t y, int32_t cx, int32_t cy,
                 int32_t itemsBottom) {
    if (x < BOX_X || x >= BOX_X + BOX_W) {
        return false;
    }
    const int32_t dx = x - cx;
    const int32_t dy = y - cy;
    if (dx * dx + dy * dy >= DIAL_RING_ZONE_RADIUS * DIAL_RING_ZONE_RADIUS) {
        return false;
    }
    return y < ITEM_TOP || y >= itemsBottom;
}

// ダイヤルの刻み(秒)。一周の範囲が短いときに固定 10 秒刻みだと
// 1 刻み = 一周近くになって回しても値が動かないため、範囲に応じて細かくする
int32_t dialStepSec(uint16_t maxSec) {
    if (maxSec <= 120) {
        return 1;
    }
    if (maxSec <= 600) {
        return 5;
    }
    return 10;
}

}  // namespace

SettingsScreen::SettingsScreen(AppConfig& config, PresenterTimer& timer,
                               AlertManager& alerts)
    : _config(config), _timer(timer), _alerts(alerts) {
}

void SettingsScreen::onEnter() {
    this->_workPresentationSec = this->_config.presentationSec();
    this->_workAlerts = this->_config.alerts();
    this->_selectedIndex = 0;
    this->_adjustStreak = 0;
    this->_lastAdjustMs = 0;
    this->_lastStepSec = 1;
    // ダイヤルは毎回オフから始める(意図しない値変更を防ぐ)
    this->_dialActive = false;
}

bool SettingsScreen::canExit() const {
    for (int i = 0; i < this->itemCount(); ++i) {
        if (this->isItemInvalid(i)) {
            return false;
        }
    }
    return true;
}

void SettingsScreen::onExit() {
    // canExit() が真のときしか呼ばれないため、値は整合済み。
    // setter の normalize は安全ネットとしてのみ働く(値は変わらない)
    this->_config.setPresentationSec(this->_workPresentationSec);
    this->_config.setAlerts(this->_workAlerts);
    this->_config.save();

    // 未スタート(READY)のときだけタイマーへ即時反映する。
    // 走行中/一時停止中の変更はリセット時に反映される(TimerScreen 側)
    if (!this->_timer.isRunning() && this->_timer.elapsedMs() == 0) {
        this->_timer.setDurationMs(this->_config.presentationSec() * 1000UL);
    }
}

void SettingsScreen::draw(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2;

    canvas.setTextDatum(middle_center);
    canvas.setFont(&fonts::FreeSansBold18pt7b);
    canvas.setTextSize(1.0f);
    canvas.setTextColor(COLOR_TITLE);
    canvas.drawString("SETTINGS", cx, TITLE_Y);

    for (int i = 0; i < this->itemCount(); ++i) {
        this->drawItem(canvas, i, itemY(i), i == this->_selectedIndex);
    }

    this->drawDialArc(canvas);

    canvas.setFont(&fonts::Font2);
    canvas.setTextSize(1.0f);
    if (this->canExit()) {
        canvas.setTextColor(COLOR_HINT);
        canvas.drawString("BtnA / BtnB : - / +  (hold to speed up)", cx,
                          HINT_Y - 20);
        canvas.drawString("swipe up / down : save & back", cx, HINT_Y);
    } else {
        // 不正な設定がある間は離脱できないことを赤で示す
        canvas.setTextColor(COLOR_BOX_INVALID);
        canvas.drawString("fix red items to save & back", cx, HINT_Y);
    }
}

void SettingsScreen::handleTouch(const m5::touch_detail_t& detail) {
    // 外周から始めたドラッグはダイヤル操作として扱う
    if (this->updateDial(detail)) {
        return;
    }
    // wasClicked() は接触 500ms(M5Unified の _msecHold)以内のタップしか
    // 拾わず、少しゆっくり押すと無反応になる。押している長さによらず
    // 反応させるため「離した」ことを起点にし、押し始めと離した位置が
    // 同じウィジェット上にあることで誤操作を防ぐ
    if (!detail.wasReleased()) {
        return;
    }
    const int itemIndex = this->hitTestItem(detail.x, detail.y);
    if (itemIndex < 0 ||
        itemIndex != this->hitTestItem(detail.base_x, detail.base_y)) {
        return;
    }
    // ON/OFF ボタンは選択と独立して働く(選択位置は動かさない)
    if (this->hitTestOnOffButton(detail.x, detail.y, itemIndex)) {
        this->toggleEnabled(itemIndex);
        return;
    }
    this->selectItem(itemIndex);
}

void SettingsScreen::handleButton(ButtonEvent event) {
    switch (event) {
        case ButtonEvent::ComboClicked:
            this->selectNextItem();
            break;
        case ButtonEvent::ComboHeld:
            // 選択中の通知の ON/OFF(選択・フィールド移動とは独立した操作)
            this->toggleEnabled(this->_selectedIndex);
            break;
        case ButtonEvent::AClicked:
        case ButtonEvent::ARepeat:
            this->adjustSelected(-1);
            break;
        case ButtonEvent::BClicked:
        case ButtonEvent::BRepeat:
            this->adjustSelected(+1);
            break;
        default:
            break;
    }
}

bool SettingsScreen::suppressFlick() const {
    if (this->_dialActive) {
        return true;
    }
    // 指を離した瞬間のフリック判定(=画面切替)を食い止める
    return this->_dialEndedAtMs != 0 &&
           millis() - this->_dialEndedAtMs < DIAL_FLICK_SUPPRESS_MS;
}

uint16_t SettingsScreen::dialMaxSec() const {
    if (this->_selectedIndex == ITEM_PRESENTATION) {
        return AppConfig::PRESENTATION_SEC_MAX;
    }
    // 通知はプレゼン時間未満に収まるべきなので、プレゼン時間を一周に割り当てる
    return this->_workPresentationSec;
}

bool SettingsScreen::updateDial(const m5::touch_detail_t& detail) {
    const auto angleDeg = [](int32_t x, int32_t y) {
        // 画面座標は y が下向きなので、角度が増える向き = 時計回りになる
        return atan2f((float)(y - DIAL_CENTER_Y), (float)(x - DIAL_CENTER_X)) *
               57.2957795f;  // 180/pi
    };

    if (!this->_dialActive) {
        if (!detail.isPressed()) {
            return false;
        }
        // 判定は「押し始めの位置(base)」で行う。touch_begin のフレームは
        // 描画などで取りこぼすことがあり、そこだけで判定するとドラッグが
        // ダイヤルにならずフリック(画面切替やスライド送り)に化けてしまう。
        // base で見ておけば、ドラッグの途中からでも拾い直せる
        if (this->hitTestItem(detail.base_x, detail.base_y) >= 0) {
            return false;  // 項目枠から始まったものはタップ/選択として扱う
        }
        // タイトル(SETTINGS)の帯やヒント文の帯から始まったものは、
        // 上下スワイプ(保存して戻る)のためにダイヤルにしない
        const int32_t itemsBottom = itemY(this->itemCount() - 1) + ITEM_H;
        if (isSwipeZone(detail.base_x, detail.base_y, DIAL_CENTER_X,
                        DIAL_CENTER_Y, itemsBottom)) {
            return false;
        }
        const float dx = (float)(detail.base_x - DIAL_CENTER_X);
        const float dy = (float)(detail.base_y - DIAL_CENTER_Y);
        if (sqrtf(dx * dx + dy * dy) < (float)DIAL_MIN_RADIUS) {
            return false;
        }
        this->_dialActive = true;
        this->_dialPrevAngleDeg = angleDeg(detail.x, detail.y);
        this->_dialCarrySec = 0.0f;
        this->_dialHoldDeg = 0.0f;
        this->_lastDetentSec = -1;  // 回し始めは必ずディテントを鳴らす
        return true;
    }
    if (!detail.isPressed()) {
        this->_dialActive = false;
        this->_dialEndedAtMs = millis();
        return true;
    }

    const float angle = angleDeg(detail.x, detail.y);
    float deltaDeg = angle - this->_dialPrevAngleDeg;
    // 12時位置をまたぐときの ±360 跳びを畳む
    while (deltaDeg > 180.0f) {
        deltaDeg -= 360.0f;
    }
    while (deltaDeg < -180.0f) {
        deltaDeg += 360.0f;
    }
    this->_dialPrevAngleDeg = angle;

    // 一周 = dialMaxSec()。時計回り(deltaDeg > 0)で増える
    const uint16_t maxSec = this->dialMaxSec();
    if (maxSec == 0) {
        return true;
    }

    // ディテントに乗った直後は、しばらく回転を吸収して値を止める。
    // 物理ノブの引っかかりに相当し、切りのいい値で止めやすくなる
    if (this->_dialHoldDeg > 0.0f) {
        this->_dialHoldDeg -= fabsf(deltaDeg);
        this->_dialCarrySec = 0.0f;  // 吸収したぶんは値に反映しない
        if (this->_dialHoldDeg > 0.0f) {
            return true;
        }
    }

    this->_dialCarrySec += deltaDeg * (float)maxSec / 360.0f;

    // ダイヤルは dialStepSec() 刻みでしか動かさない。
    // 細かい調整は物理ボタン(1秒刻み)に任せ、こちらは狙った値に
    // 止めやすい「カチカチした」操作感を優先する
    const int32_t stepSec = dialStepSec(maxSec);
    const int32_t steps = (int32_t)(this->_dialCarrySec / (float)stepSec);
    if (steps != 0) {
        this->_dialCarrySec -= (float)(steps * stepSec);
        // 端数のある値から回し始めても刻みの倍数に乗るようにする
        const int32_t before = (int32_t)this->selectedValue();
        int32_t target = ((before + stepSec / 2) / stepSec) * stepSec;
        target += steps * stepSec;

        // ディテント(DETENT_INTERVAL_SEC の倍数)を跨ぐときは、そこで一度止める。
        // 速く回すと 1 回の処理で複数ステップ進み、境目を飛び越えて
        // 引っかからないことがあるため
        int32_t detent = -1;
        if (target > before) {
            const int32_t next =
                (before / DETENT_INTERVAL_SEC + 1) * DETENT_INTERVAL_SEC;
            if (next <= target) {
                detent = next;
            }
        } else if (target < before) {
            const int32_t prev =
                (before % DETENT_INTERVAL_SEC == 0)
                    ? before - DETENT_INTERVAL_SEC
                    : (before / DETENT_INTERVAL_SEC) * DETENT_INTERVAL_SEC;
            if (prev >= target && prev >= 0) {
                detent = prev;
            }
        }
        if (detent >= 0 && detent != this->_lastDetentSec) {
            target = detent;
            this->_dialCarrySec = 0.0f;  // 行き過ぎたぶんは捨てて止める
        }

        this->setSelectedValue((uint16_t)std::max<int32_t>(0, target));

        // 5分ちょうどに乗ったら短い振動で知らせる(ロータリーノブのディテント)。
        // 同じ値での連打だけ抑え、通過ごとにきちんと鳴らす
        const int32_t applied = (int32_t)this->selectedValue();
        const uint32_t now = millis();
        if (applied % DETENT_INTERVAL_SEC == 0 &&
            applied != this->_lastDetentSec &&
            now - this->_lastDetentMs >= DETENT_MIN_INTERVAL_MS) {
            this->_alerts.playPattern(AlertManager::tickPattern());
            this->_lastDetentMs = now;
            this->_lastDetentSec = applied;
            // 振動と同時に値を止めて「引っかかり」を作る
            this->_dialHoldDeg = DETENT_HOLD_DEG;
        }
    }
    return true;
}

void SettingsScreen::selectItem(int itemIndex) {
    this->_selectedIndex = itemIndex;

    // 上限(プレゼン時間の1秒前 / 1つ前の通知)を超えている通知に遷移して
    // きたら、その場で上限まで引き下げて赤枠を解消する。
    // (プレゼン時間や前の通知を後から短くした結果、取り残された値が
    //  あっても下げ直す手間が要らないようにするため)
    const int alertIndex = itemIndex - ITEM_ALERT_BASE;
    if (alertIndex >= 0 && alertIndex < (int)this->_workAlerts.size()) {
        const uint16_t maxSec = this->alertMaxSec((size_t)alertIndex);
        if (this->_workAlerts[alertIndex].beforeSec > maxSec) {
            this->_workAlerts[alertIndex].beforeSec = maxSec;
        }
    }
}

void SettingsScreen::selectNextItem() {
    this->selectItem((this->_selectedIndex + 1) % this->itemCount());
}

void SettingsScreen::adjustSelected(int dir) {
    // 連続変更(ボタンの長押しリピート/連打)で刻みを段階的に上げる
    const uint32_t now = millis();
    if (dir != this->_lastAdjustDir ||
        now - this->_lastAdjustMs > ADJUST_STREAK_RESET_MS) {
        this->_adjustStreak = 0;
    } else {
        ++this->_adjustStreak;
    }
    this->_lastAdjustDir = dir;
    this->_lastAdjustMs = now;

    const int step = stepSecForStreak(this->_adjustStreak);
    this->_lastStepSec = step;

    // 1秒より大きい刻みでは切りのいい値にスナップする。
    // (12:47 で +1分 → 13:47 ではなく 13:00 になる)
    int32_t value = (int32_t)this->selectedValue();
    if (step > 1) {
        if (dir > 0) {
            value = (value / step + 1) * step;
        } else {
            value = (value % step == 0) ? value - step : (value / step) * step;
        }
    } else {
        value += dir;
    }
    this->setSelectedValue((uint16_t)std::max<int32_t>(0, value));
}

void SettingsScreen::toggleEnabled(int itemIndex) {
    const int alertIndex = itemIndex - ITEM_ALERT_BASE;
    if (alertIndex < 0 || alertIndex >= (int)this->_workAlerts.size()) {
        return;  // プレゼン時間項目に ON/OFF は無い
    }
    this->_workAlerts[alertIndex].enabled =
        !this->_workAlerts[alertIndex].enabled;
}

uint16_t SettingsScreen::selectedValue() const {
    if (this->_selectedIndex == ITEM_PRESENTATION) {
        return this->_workPresentationSec;
    }
    const size_t alertIndex = (size_t)(this->_selectedIndex - ITEM_ALERT_BASE);
    return (alertIndex < this->_workAlerts.size())
               ? this->_workAlerts[alertIndex].beforeSec
               : 0;
}

void SettingsScreen::setSelectedValue(uint16_t value) {
    if (this->_selectedIndex == ITEM_PRESENTATION) {
        if (value < AppConfig::PRESENTATION_SEC_MIN) {
            value = AppConfig::PRESENTATION_SEC_MIN;
        } else if (value > AppConfig::PRESENTATION_SEC_MAX) {
            value = AppConfig::PRESENTATION_SEC_MAX;
        }
        this->_workPresentationSec = value;
        return;
    }
    const size_t alertIndex = (size_t)(this->_selectedIndex - ITEM_ALERT_BASE);
    if (alertIndex >= this->_workAlerts.size()) {
        return;
    }
    // 通知はプレゼン時間も、1つ前(より早い)通知も超えられない。
    // 不正な値は入力段階で止める
    const uint16_t maxSec = this->alertMaxSec(alertIndex);
    if (value < AppConfig::ALERT_SEC_MIN) {
        value = AppConfig::ALERT_SEC_MIN;
    } else if (value > maxSec) {
        value = maxSec;
    }
    this->_workAlerts[alertIndex].beforeSec = value;
}

uint16_t SettingsScreen::alertMaxSec(size_t alertIndex) const {
    // プレゼン時間より前でなければならない
    uint16_t maxSec = (uint16_t)(this->_workPresentationSec - 1);
    // 通知は降順(通知1 > 通知2)。1つ前の通知と同値までは許容する
    if (alertIndex > 0 && alertIndex <= this->_workAlerts.size()) {
        const uint16_t previous = this->_workAlerts[alertIndex - 1].beforeSec;
        if (previous < maxSec) {
            maxSec = previous;
        }
    }
    return maxSec;
}

bool SettingsScreen::isItemInvalid(int itemIndex) const {
    const int alertIndex = itemIndex - ITEM_ALERT_BASE;
    if (alertIndex < 0 || alertIndex >= (int)this->_workAlerts.size()) {
        return false;  // プレゼン時間は単独では不正にならない(範囲クランプ済み)
    }
    // 通知はプレゼン時間より前でなければならない
    if (this->_workAlerts[alertIndex].beforeSec >= this->_workPresentationSec) {
        return true;
    }
    // 通知は降順(通知1 > 通知2)。違反時は関係する両方の項目を赤にする
    if (alertIndex > 0 && this->_workAlerts[alertIndex].beforeSec >
                              this->_workAlerts[alertIndex - 1].beforeSec) {
        return true;
    }
    if (alertIndex + 1 < (int)this->_workAlerts.size() &&
        this->_workAlerts[alertIndex + 1].beforeSec >
            this->_workAlerts[alertIndex].beforeSec) {
        return true;
    }
    return false;
}

int SettingsScreen::hitTestItem(int32_t x, int32_t y) const {
    if (x < BOX_X || x >= BOX_X + BOX_W) {
        return -1;
    }
    for (int i = 0; i < this->itemCount(); ++i) {
        const int32_t top = itemY(i);
        if (y >= top && y < top + ITEM_H) {
            return i;
        }
    }
    return -1;
}

bool SettingsScreen::hitTestOnOffButton(int32_t x, int32_t y,
                                        int itemIndex) const {
    if (itemIndex < ITEM_ALERT_BASE) {
        return false;  // TIME 項目にボタンは無い
    }
    // 枠内の右端領域は縦方向すべてボタン扱いにする(押しやすさ優先)
    const int32_t top = itemY(itemIndex);
    return x >= ONOFF_X && y >= top && y < top + ITEM_H;
}

void SettingsScreen::drawDialArc(M5Canvas& canvas) {
    const int32_t cx = canvas.width() / 2;
    const int32_t cy = canvas.height() / 2;
    const int32_t radius = (cx < cy) ? cx : cy;
    const int32_t rOuter = radius - DIAL_RING_MARGIN;
    const int32_t rInner = rOuter - DIAL_RING_WIDTH;

    canvas.fillArc(cx, cy, rOuter, rInner, 0.0f, 360.0f, COLOR_BOX_NORMAL);

    const uint16_t maxSec = this->dialMaxSec();
    if (maxSec == 0) {
        return;
    }
    float ratio = (float)this->selectedValue() / (float)maxSec;
    if (ratio > 1.0f) {
        ratio = 1.0f;
    }
    const float sweep = 360.0f * ratio;
    if (sweep < 0.5f) {
        return;
    }
    if (sweep >= 359.5f) {
        canvas.fillArc(cx, cy, rOuter, rInner, 0.0f, 360.0f,
                       COLOR_BOX_SELECTED);
        return;
    }
    // fillArc の角度は 3 時位置が 0°、時計回りに増える系(270° = 12 時位置)。
    // [270, 270+sweep] を描くと 12 時起点で時計回りに伸びる
    // (TimerScreen の残り時間リングは逆に [270-sweep, 270] で
    //  「12 時に向かって時計回りに減る」表現にしている)
    const float start = 270.0f;
    float end = start + sweep;
    if (end >= 360.0f) {
        end -= 360.0f;
    }
    canvas.fillArc(cx, cy, rOuter, rInner, start, end, COLOR_BOX_SELECTED);
}

void SettingsScreen::drawItem(M5Canvas& canvas, int itemIndex, int32_t y,
                              bool selected) {
    // 不正な設定は選択状態にかかわらず赤枠で示す(選択は二重線で表現)
    const bool invalid = this->isItemInvalid(itemIndex);
    const uint32_t boxColor = invalid    ? COLOR_BOX_INVALID
                              : selected ? COLOR_BOX_SELECTED
                                         : COLOR_BOX_NORMAL;
    canvas.drawRoundRect(BOX_X, y, BOX_W, ITEM_H, 12, boxColor);
    if (selected) {
        // 選択枠は二重線で強調する
        canvas.drawRoundRect(BOX_X + 1, y + 1, BOX_W - 2, ITEM_H - 2, 11,
                             boxColor);
    }

    // ラベル・値・ON/OFF の有無を決める
    char label[24];
    uint16_t valueSec;
    uint32_t valueColor = COLOR_VALUE;
    bool showOnOff = false;
    bool onOffState = false;
    if (itemIndex == ITEM_PRESENTATION) {
        snprintf(label, sizeof(label), "TIME");
        valueSec = this->_workPresentationSec;
    } else {
        const size_t alertIndex = (size_t)(itemIndex - ITEM_ALERT_BASE);
        const auto& alert = this->_workAlerts[alertIndex];
        snprintf(label, sizeof(label), "ALERT %u", (unsigned)(alertIndex + 1));
        valueSec = alert.beforeSec;
        valueColor = alert.enabled ? COLOR_VALUE : COLOR_VALUE_DISABLED;
        showOnOff = true;
        onOffState = alert.enabled;
    }

    canvas.setTextDatum(middle_center);
    canvas.setFont(&fonts::Font2);
    canvas.setTextSize(1.0f);
    canvas.setTextColor(COLOR_LABEL);
    canvas.drawString(label, VALUE_CENTER_X, y + 16);

    // 値は MM:SS 表示(分は最大90)
    char minText[8];
    char secText[8];
    snprintf(minText, sizeof(minText), "%u", (unsigned)(valueSec / 60));
    snprintf(secText, sizeof(secText), "%02u", (unsigned)(valueSec % 60));
    const int32_t valueY = y + ITEM_H / 2 + 8;
    canvas.setFont(&fonts::FreeSansBold18pt7b);
    canvas.setTextColor(valueColor);
    canvas.setTextDatum(middle_right);
    canvas.drawString(minText, VALUE_CENTER_X - COLON_GAP, valueY);
    canvas.setTextDatum(middle_center);
    canvas.drawString(":", VALUE_CENTER_X, valueY);
    canvas.setTextDatum(middle_left);
    canvas.drawString(secText, VALUE_CENTER_X + COLON_GAP, valueY);
    canvas.setTextDatum(middle_center);

    // 連続変更中の選択項目には、いま適用されている刻みを表示する
    // (押しっぱなしで刻みが上がっていくことが分かるようにする)
    if (selected && this->_lastAdjustMs != 0 &&
        millis() - this->_lastAdjustMs < STEP_HINT_MS) {
        char stepText[16];
        if (this->_lastStepSec >= 60) {
            snprintf(stepText, sizeof(stepText), "step %dm",
                     this->_lastStepSec / 60);
        } else {
            snprintf(stepText, sizeof(stepText), "step %ds", this->_lastStepSec);
        }
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(COLOR_BOX_SELECTED);
        canvas.drawString(stepText, VALUE_CENTER_X, y + ITEM_H - 14);
    }

    if (showOnOff) {
        // ON/OFF ボタン(枠の右端)。タップでトグルする。
        // ON は塗り、OFF は暗い背景 + 枠線で状態を一目で区別できるようにする
        const int32_t buttonY = y + ONOFF_OFFSET_Y;
        if (onOffState) {
            canvas.fillRoundRect(ONOFF_X, buttonY, ONOFF_W, ONOFF_H, 10,
                                 COLOR_ON);
            canvas.setTextColor(COLOR_ON_TEXT);
        } else {
            canvas.fillRoundRect(ONOFF_X, buttonY, ONOFF_W, ONOFF_H, 10,
                                 COLOR_BUTTON_BG);
            canvas.drawRoundRect(ONOFF_X, buttonY, ONOFF_W, ONOFF_H, 10,
                                 COLOR_OFF);
            canvas.setTextColor(COLOR_OFF);
        }
        canvas.setFont(&fonts::FreeSansBold12pt7b);
        canvas.drawString(onOffState ? "ON" : "OFF", ONOFF_X + ONOFF_W / 2,
                          buttonY + ONOFF_H / 2);
    }
}
