#include "screen_manager.hpp"

void ScreenManager::begin(Screen& timerScreen, Screen& settingsScreen) {
    this->_timerScreen = &timerScreen;
    this->_settingsScreen = &settingsScreen;
    this->_current = &timerScreen;
    this->_current->onEnter();
}

void ScreenManager::toggleScreen() {
    // 現在画面が離脱を拒否している間は切り替えない(設定不正時など)
    if (this->_current != nullptr && !this->_current->canExit()) {
        return;
    }
    if (this->_current == this->_timerScreen) {
        this->switchTo(*this->_settingsScreen);
    } else {
        this->switchTo(*this->_timerScreen);
    }
}

void ScreenManager::switchTo(Screen& next) {
    if (this->_current == &next) {
        return;
    }
    if (this->_current != nullptr) {
        this->_current->onExit();
    }
    this->_current = &next;
    this->_current->onEnter();
}

void ScreenManager::update() {
    if (this->_current != nullptr) {
        this->_current->update();
    }
}

void ScreenManager::draw(M5Canvas& canvas) {
    if (this->_current != nullptr) {
        this->_current->draw(canvas);
    }
}

void ScreenManager::dispatchFlick(FlickDirection direction) {
    // 円周ドラッグ中などはフリックを完全に無効化する
    // (ダイヤル操作の指離しが上下フリック=画面切替と誤判定されるのを防ぐ)
    if (this->_current != nullptr && this->_current->suppressFlick()) {
        return;
    }
    if (direction == FlickDirection::Up || direction == FlickDirection::Down) {
        // 上下フリックは画面切替として一元処理する
        this->toggleScreen();
        return;
    }
    if (this->_current != nullptr) {
        this->_current->handleFlick(direction);
    }
}

void ScreenManager::dispatchTouch(const m5::touch_detail_t& detail) {
    if (this->_current != nullptr) {
        this->_current->handleTouch(detail);
    }
}

void ScreenManager::dispatchButton(ButtonEvent event) {
    if (this->_current != nullptr) {
        this->_current->handleButton(event);
    }
}
