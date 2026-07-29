#pragma once

#include <M5Unified.h>

#include "../types.hpp"

// 画面の基底クラス。
// ScreenManager が現在画面に対して draw / handle* をディスパッチする。
// 上下フリック(画面切替)は ScreenManager 側で処理するため、
// handleFlick() には Left/Right のみが渡ってくる。
class Screen {
public:
    virtual ~Screen() = default;

    virtual void onEnter() {
    }  // 画面表示開始時(設定画面: ワークコピー作成)
    virtual void onExit() {
    }  // 画面離脱時(設定画面: 保存)

    // 画面を離れてよいか。false を返すと ScreenManager は画面切替を行わない
    // (設定画面: 不正な設定値がある間は離脱をブロックする)
    virtual bool canExit() const {
        return true;
    }

    // フリック自体を無効化したいか。true の間 ScreenManager はフリックを捨てる
    // (設定画面: 円周ドラッグの指離しを画面切替と誤認させないため)
    virtual bool suppressFlick() const {
        return false;
    }

    virtual void update() {
    }
    virtual void draw(M5Canvas& canvas) = 0;

    virtual void handleTouch(const m5::touch_detail_t& detail) {
    }
    virtual void handleFlick(FlickDirection direction) {
    }
    virtual void handleButton(ButtonEvent event) {
    }
};
