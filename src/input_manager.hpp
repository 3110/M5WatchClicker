#pragma once

#include <M5Unified.h>

#include <cstddef>

#include "types.hpp"

// 物理ボタン(BtnA/BtnB)とタッチフリックを一次判定し、
// 画面非依存のイベント(ButtonEvent / FlickDirection)に変換する。
//
// ボタン判定ルール:
//   - 両ボタンが同時に押下状態になったらコンボ成立。
//     ただし片方の長押しリピートが既に始まっていた場合はコンボにせず、
//     両方離されるまで全イベントを抑止する(リピート操作中の誤爆防止)
//   - コンボ成立から COMBO_HOLD_MS 保持で ComboHeld(1回だけ)、
//     それ未満でどちらかを離せば ComboClicked
//   - 単押しはリリース時に確定(コンボ・リピートに関与しなかった場合のみ)
//   - 単独で REPEAT_DELAY_MS 保持すると、まず AHeld/BHeld を1回発火し、
//     続いて ARepeat/BRepeat を REPEAT_INTERVAL_MS 間隔で発火する
//     (Held はタイマー画面のリセット、Repeat は設定画面の連続変化に使う)。
//     リピートが発火した押下は、リリース時の単押し確定を行わない
class InputManager {
public:
    static constexpr uint32_t COMBO_HOLD_MS = 500;
    static constexpr uint32_t REPEAT_DELAY_MS = 600;
    static constexpr uint32_t REPEAT_INTERVAL_MS = 150;

    // フリック判定: flick 終了時の始点→終点の移動量
    static constexpr int32_t FLICK_MIN_DISTANCE_PX = 40;

    // M5.update() の直後に毎ループ呼ぶ
    void update();

    // 確定イベントを1件取り出す(なければ None)。取り出すとキューから消える
    ButtonEvent pollButtonEvent();
    FlickDirection pollFlick();

private:
    // コンボ判定の状態
    bool _comboActive = false;
    bool _comboHeldFired = false;
    uint32_t _comboStartedAtMs = 0;

    // ボタンごとの状態(押下時刻・単押し抑止・リピート)
    uint32_t _aPressedAtMs = 0;
    uint32_t _bPressedAtMs = 0;
    bool _suppressA = false;
    bool _suppressB = false;
    bool _repeatingA = false;
    bool _repeatingB = false;
    uint32_t _repeatNextAtMsA = 0;
    uint32_t _repeatNextAtMsB = 0;

    // ボタンイベントキュー(1フレームで複数イベントが出ても取りこぼさない)
    static constexpr size_t EVENT_QUEUE_SIZE = 4;
    ButtonEvent _eventQueue[EVENT_QUEUE_SIZE] = {};
    size_t _eventHead = 0;
    size_t _eventCount = 0;

    // タッチフリック(同一フレームに複数は来ないので1スロットで足りる)
    FlickDirection _pendingFlick = FlickDirection::None;

    void updateButtons();
    void updateTouch();
    void pushButtonEvent(ButtonEvent event);
    void updateSingleButton(bool pressed, bool otherPressed,
                            uint32_t pressedAtMs, bool& repeating,
                            uint32_t& repeatNextAtMs, bool suppress,
                            ButtonEvent heldEvent, ButtonEvent repeatEvent);
};
