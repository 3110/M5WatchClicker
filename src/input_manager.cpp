#include "input_manager.hpp"

#include <cstdlib>

void InputManager::update() {
    this->updateButtons();
    this->updateTouch();
}

ButtonEvent InputManager::pollButtonEvent() {
    if (this->_eventCount == 0) {
        return ButtonEvent::None;
    }
    const ButtonEvent event = this->_eventQueue[this->_eventHead];
    this->_eventHead = (this->_eventHead + 1) % EVENT_QUEUE_SIZE;
    --this->_eventCount;
    return event;
}

FlickDirection InputManager::pollFlick() {
    const FlickDirection direction = this->_pendingFlick;
    this->_pendingFlick = FlickDirection::None;
    return direction;
}

void InputManager::updateButtons() {
    const uint32_t now = millis();
    const bool aPressed = M5.BtnA.isPressed();
    const bool bPressed = M5.BtnB.isPressed();

    // 押下開始: ボタンごとの状態を初期化する
    if (M5.BtnA.wasPressed()) {
        this->_aPressedAtMs = now;
        this->_repeatingA = false;
        this->_suppressA = false;
    }
    if (M5.BtnB.wasPressed()) {
        this->_bPressedAtMs = now;
        this->_repeatingB = false;
        this->_suppressB = false;
    }

    // --- コンボ成立判定 ---
    if (!this->_comboActive && aPressed && bPressed && !this->_suppressA &&
        !this->_suppressB) {
        if (this->_repeatingA || this->_repeatingB) {
            // 長押しリピート中に相方が押された: コンボにはせず、
            // 両方離されるまで全イベントを抑止する(リピート操作中の誤爆防止)
            this->_suppressA = true;
            this->_suppressB = true;
            this->_repeatingA = false;
            this->_repeatingB = false;
        } else {
            this->_comboActive = true;
            this->_comboHeldFired = false;
            this->_comboStartedAtMs = now;
            // コンボに参加したボタンはリリース時の単押し確定を抑止する
            this->_suppressA = true;
            this->_suppressB = true;
        }
    }

    // --- コンボ進行 ---
    if (this->_comboActive) {
        if (aPressed && bPressed) {
            if (!this->_comboHeldFired &&
                (now - this->_comboStartedAtMs) >= COMBO_HOLD_MS) {
                this->_comboHeldFired = true;
                this->pushButtonEvent(ButtonEvent::ComboHeld);
            }
        } else {
            // どちらかが離された時点でコンボ確定
            // (ComboHeld 発火済みならリリースでは何も出さない)
            if (!this->_comboHeldFired) {
                this->pushButtonEvent(ButtonEvent::ComboClicked);
            }
            this->_comboActive = false;
        }
        // コンボ中(および確定した同一フレーム)は単押し/リピート処理を行わない。
        // 残っているボタンの suppress フラグは次回の wasPressed でクリアされる
        return;
    }

    // --- 単押しリピート(単独押下のみ) ---
    this->updateSingleButton(aPressed, bPressed, this->_aPressedAtMs,
                             this->_repeatingA, this->_repeatNextAtMsA,
                             this->_suppressA, ButtonEvent::AHeld,
                             ButtonEvent::ARepeat);
    this->updateSingleButton(bPressed, aPressed, this->_bPressedAtMs,
                             this->_repeatingB, this->_repeatNextAtMsB,
                             this->_suppressB, ButtonEvent::BHeld,
                             ButtonEvent::BRepeat);

    // --- 単押し確定(リリース時) ---
    if (M5.BtnA.wasReleased()) {
        if (!this->_suppressA && !this->_repeatingA) {
            this->pushButtonEvent(ButtonEvent::AClicked);
        }
        this->_repeatingA = false;
        this->_suppressA = false;
    }
    if (M5.BtnB.wasReleased()) {
        if (!this->_suppressB && !this->_repeatingB) {
            this->pushButtonEvent(ButtonEvent::BClicked);
        }
        this->_repeatingB = false;
        this->_suppressB = false;
    }
}

void InputManager::updateSingleButton(bool pressed, bool otherPressed,
                                      uint32_t pressedAtMs, bool& repeating,
                                      uint32_t& repeatNextAtMs, bool suppress,
                                      ButtonEvent heldEvent,
                                      ButtonEvent repeatEvent) {
    if (!pressed || otherPressed || suppress) {
        return;
    }
    const uint32_t now = millis();
    if (!repeating) {
        if (now - pressedAtMs < REPEAT_DELAY_MS) {
            return;
        }
        repeating = true;
        repeatNextAtMs = now;  // 初回は即発火
        // 長押し確定を1回だけ通知する(リピートを使わない画面向け)
        this->pushButtonEvent(heldEvent);
    }
    if ((int32_t)(now - repeatNextAtMs) >= 0) {
        this->pushButtonEvent(repeatEvent);
        repeatNextAtMs = now + REPEAT_INTERVAL_MS;
    }
}

void InputManager::updateTouch() {
    const auto detail = M5.Touch.getDetail();
    // M5Unified は接触が 500ms(_msecHold 既定値)を超えるとホールド扱いになり、
    // その後のスワイプは flick_end ではなく drag_end で終わる。実機検証で
    // ゆっくりのスワイプが全て取りこぼされていたため、drag_end も同様に受ける
    if (!detail.wasFlicked() && !detail.wasDragged()) {
        return;
    }
    const int32_t dx = detail.distanceX();
    const int32_t dy = detail.distanceY();
    const int32_t adx = std::abs(dx);
    const int32_t ady = std::abs(dy);
    // 主操作のページ送り(左右)を優先し、判定を水平側に寄せる:
    // 縦成分が横成分の2倍を超えたときだけ上下フリックとみなす
    // (斜めフリックで意図せず画面切替してしまう誤判定の対策)
    if (ady > adx * 2) {
        if (ady < FLICK_MIN_DISTANCE_PX) {
            return;
        }
        this->_pendingFlick =
            (dy < 0) ? FlickDirection::Up : FlickDirection::Down;
    } else {
        if (adx < FLICK_MIN_DISTANCE_PX) {
            return;
        }
        this->_pendingFlick =
            (dx < 0) ? FlickDirection::Left : FlickDirection::Right;
    }
}

void InputManager::pushButtonEvent(ButtonEvent event) {
    if (this->_eventCount >= EVENT_QUEUE_SIZE) {
        return;  // 満杯なら黙って捨てる(実運用では起こらない)
    }
    const size_t tail =
        (this->_eventHead + this->_eventCount) % EVENT_QUEUE_SIZE;
    this->_eventQueue[tail] = event;
    ++this->_eventCount;
}
