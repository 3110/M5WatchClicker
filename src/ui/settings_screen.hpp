#pragma once

#include <vector>

#include "../app_config.hpp"
#include "screen.hpp"

class PresenterTimer;
class AlertManager;

// 設定画面。
//
// 項目(縦に3枠、値は 分:秒 の2フィールド編集):
//   1. プレゼン時間
//   2. 通知1(残り時間)
//   3. 通知2(同上)
//
// 操作:
//   - 値の増減は物理ボタン専用: BtnA = − / BtnB = +
//     押し続けると刻みが 1秒 → 5秒 → 15秒 → 1分 → 5分 と自動で上がり、
//     1秒より大きい刻みのときは切りのいい値にスナップする
//     (例: 12:47 で +1分 → 13:00)。分/秒の桁を選ぶ概念は持たない
//   - ComboClicked(両ボタン同時短押し): 次の項目へ
//   - タッチは項目の選択のみ(値の増減はしない)
//   - ダイヤル操作(外周ドラッグ)は既定で無効。タイトル(SETTINGS)を
//     タップして有効化したときだけ働く。有効時は外周から始めたドラッグで
//     時計回りに増・反時計回りに減(一周 = 最大値。TIME 項目は設定上の上限、
//     通知はプレゼン時間)。
//     ※ 常時有効にすると、保存して戻るための上下スワイプを拾って値が
//        変わってしまうため、明示的なモード切替にしている
//   - 通知の ON/OFF は枠右端の大きなボタンのタップ、または ComboHeld
//     (両ボタン長押し)。項目選択では切り替わらない
//   - 上下フリック: onExit() で整合補正 + 保存 → タイマー画面へ復帰
//
// この画面では HID 送信は行わない(左右フリックは無視)。
// 編集はワークコピー(_work*)に対して行い、onExit() で AppConfig に反映する。
// プレゼン時間の変更は未スタート時のみ即反映。走行中はリセット後に反映。
class SettingsScreen : public Screen {
public:
    SettingsScreen(AppConfig& config, PresenterTimer& timer,
                   AlertManager& alerts);

    void onEnter() override;  // ワークコピー作成
    void onExit() override;   // save + (未スタートなら)タイマーへ反映

    // 不正な設定(通知 >= プレゼン時間、通知の順序違反)がある間は
    // 離脱をブロックする。該当項目は赤枠で表示される
    bool canExit() const override;

    // ダイヤル操作中(と直後)はフリックを無効化する
    bool suppressFlick() const override;

    void draw(M5Canvas& canvas) override;
    void handleTouch(const m5::touch_detail_t& detail) override;
    void handleButton(ButtonEvent event) override;

private:
    // 項目定義。通知をベクタ化しているため、将来 Item を増やさずに
    // 通知枠を追加できる(index 1 以降を alerts に対応させる)
    static constexpr int ITEM_PRESENTATION = 0;
    static constexpr int ITEM_ALERT_BASE = 1;  // 以降 _workAlerts[index - 1]

    // 連続変更が途切れたと判断する間隔(これを超えると刻みが 1 秒に戻る)
    static constexpr uint32_t ADJUST_STREAK_RESET_MS = 400;
    // 現在の刻みを画面に表示しておく時間
    static constexpr uint32_t STEP_HINT_MS = 900;

    // ダイヤル操作(円周ドラッグ)
    static constexpr int32_t DIAL_CENTER_X = 233;  // 466x466 の中心
    static constexpr int32_t DIAL_CENTER_Y = 233;
    // これより外周側で触り始めたドラッグをダイヤルとして扱う。
    // 項目枠の上から始まったものは別途除外しているので、枠の外側は
    // 広くダイヤルに割り当てて「ダイヤルのつもりがフリックになる」のを防ぐ
    static constexpr int32_t DIAL_MIN_RADIUS = 130;
    // 指を離した直後のフリック抑止時間
    static constexpr uint32_t DIAL_FLICK_SUPPRESS_MS = 400;

    AppConfig& _config;
    PresenterTimer& _timer;
    AlertManager& _alerts;  // ダイヤルのディテント振動に使う

    int _selectedIndex = 0;
    uint16_t _workPresentationSec = 30 * 60;
    std::vector<AlertSetting> _workAlerts;

    // 連続変更の加速(物理ボタンの長押しリピート・連打で共用)
    int _adjustStreak = 0;
    int _lastAdjustDir = 0;
    uint32_t _lastAdjustMs = 0;
    int _lastStepSec = 1;  // 直近に適用した刻み(画面表示用)

    // ダイヤルの刻み。細かく合わせる用途は物理ボタンに任せ、
    // ダイヤルは「速く大きく動かす」道具として粗くする
    static constexpr int32_t DIAL_STEP_SEC = 10;
    // この間隔ちょうどの値に乗ったら振動で知らせる(ロータリーノブのディテント)
    static constexpr int32_t DETENT_INTERVAL_SEC = 5 * 60;
    // ディテント振動の最小間隔。通過頻度が低いのでほぼ間引かず、
    // (振動パターン長ぶんだけ空けて)毎回鳴らす
    static constexpr uint32_t DETENT_MIN_INTERVAL_MS = 40;
    // ディテントに乗った直後、この角度ぶんの回転を吸収して値を止める。
    // 物理ノブの「引っかかり」に相当し、切りのいい値で止めやすくなる。
    // 時間で止めると速く回したときに待たされて不自然になるため角度で持つ
    static constexpr float DETENT_HOLD_DEG = 6.0f;

    // ダイヤル操作の状態
    bool _dialActive = false;  // いま外周をドラッグ中か
    uint32_t _lastDetentMs = 0;
    int32_t _lastDetentSec = -1;  // 直近に振動した切りのいい値
    float _dialHoldDeg = 0.0f;    // 残りの引っかかり量(度)
    float _dialPrevAngleDeg = 0.0f;
    float _dialCarrySec = 0.0f;  // 1秒未満の端数を持ち越す
    uint32_t _dialEndedAtMs = 0;

    int itemCount() const {
        return ITEM_ALERT_BASE + (int)this->_workAlerts.size();
    }

    // 項目を選択する。プレゼン時間以上になっている通知に遷移した場合は
    // その場でプレゼン時間の1秒前まで引き下げる(赤枠がその時点で解消する)
    void selectItem(int itemIndex);
    void selectNextItem();              // ComboClicked: 次の項目へ
    void adjustSelected(int dir);       // 1ステップ変更(連続操作で加速)
    void toggleEnabled(int itemIndex);  // 通知の ON/OFF(ボタン / ComboHeld)

    uint16_t selectedValue() const;
    void setSelectedValue(uint16_t value);

    // 通知に設定できる上限。プレゼン時間の1秒前、かつ
    // 1つ前(より早い)通知の値を超えない
    uint16_t alertMaxSec(size_t alertIndex) const;

    // 項目が不正か(通知 >= プレゼン時間 / 前の通知より遅い通知が大きい)
    bool isItemInvalid(int itemIndex) const;

    // タップ位置 → 項目 index(項目外は -1)
    int hitTestItem(int32_t x, int32_t y) const;
    // タップ位置が通知の ON/OFF ボタン(枠右端)上か
    bool hitTestOnOffButton(int32_t x, int32_t y, int itemIndex) const;

    // 円周ドラッグを処理する。ダイヤルとして扱ったフレームは true
    bool updateDial(const m5::touch_detail_t& detail);
    // ダイヤル一周ぶんの秒数(TIME 項目=設定上の上限、通知=プレゼン時間)
    uint16_t dialMaxSec() const;

    void drawItem(M5Canvas& canvas, int itemIndex, int32_t y, bool selected);
    void drawDialArc(M5Canvas& canvas);  // ダイヤル操作中の外周プレビュー
};
