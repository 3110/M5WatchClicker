#include "presenter_timer.hpp"

#include <Arduino.h>

void PresenterTimer::setDurationMs(uint32_t durationMs) {
    this->_durationMs = durationMs;
}

void PresenterTimer::start() {
    if (this->_running) {
        return;
    }
    this->_startedAtMs = millis();
    this->_running = true;
}

void PresenterTimer::stop() {
    if (!this->_running) {
        return;
    }
    this->_accumulatedMs += millis() - this->_startedAtMs;
    this->_running = false;
}

void PresenterTimer::toggle() {
    if (this->_running) {
        this->stop();
    } else {
        this->start();
    }
}

void PresenterTimer::reset() {
    this->_running = false;
    this->_accumulatedMs = 0;
    this->_startedAtMs = 0;
}

bool PresenterTimer::isExpired() const {
    return this->remainingMs() == 0;
}

uint32_t PresenterTimer::elapsedMs() const {
    uint32_t elapsed = this->_accumulatedMs;
    if (this->_running) {
        elapsed += millis() - this->_startedAtMs;
    }
    return elapsed;
}

uint32_t PresenterTimer::remainingMs() const {
    const uint32_t elapsed = this->elapsedMs();
    if (elapsed >= this->_durationMs) {
        return 0;
    }
    return this->_durationMs - elapsed;
}

float PresenterTimer::remainingRatio() const {
    if (this->_durationMs == 0) {
        return 0.0f;
    }
    return (float)this->remainingMs() / (float)this->_durationMs;
}
