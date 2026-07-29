#pragma once

#include "screen.hpp"

// 画面遷移の管理と入力イベントのディスパッチ。
//
// 上下フリックによる画面切替はここで一元処理する:
//   toggleScreen() → 現在画面の onExit() → 次画面の onEnter()
// 左右フリック・タッチ・ボタンは現在画面へそのまま渡す。
class ScreenManager {
public:
    void begin(Screen& timerScreen, Screen& settingsScreen);

    void toggleScreen();
    bool isTimerScreenActive() const {
        return this->_current == this->_timerScreen;
    }

    void update();
    void draw(M5Canvas& canvas);

    void dispatchFlick(FlickDirection direction);  // Up/Down はここで切替に変換
    void dispatchTouch(const m5::touch_detail_t& detail);
    void dispatchButton(ButtonEvent event);

private:
    Screen* _timerScreen = nullptr;
    Screen* _settingsScreen = nullptr;
    Screen* _current = nullptr;

    void switchTo(Screen& next);
};
