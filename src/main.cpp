// M5WatchClicker
// M5Stack StopWatch (C152) 用プレゼンリモコン
//
// 構成:
//   - PresenterTimer : カウントダウン本体
//   - HidRemote      : BLE 複合 HID(キーボード + マウス)
//   - InputManager   : ボタン/フリックの一次判定
//   - AlertManager   : 閾値通過検知 + 振動パターン再生
//   - ScreenManager  : タイマー画面 ⇄ 設定画面
//
// ※ 各クラスの .cpp 実装は開発ステップに沿って順次追加する。

#include <M5Unified.h>

#include "alert_manager.hpp"
#include "app_config.hpp"
#include "hid_remote.hpp"
#include "input_manager.hpp"
#include "power_monitor.hpp"
#include "presenter_timer.hpp"
#include "time_sync.hpp"
#include "ui/screen_manager.hpp"
#include "ui/settings_screen.hpp"
#include "ui/timer_screen.hpp"

namespace {

constexpr uint32_t FRAME_INTERVAL_MS = 33;          // 描画は約30fpsに間引く
constexpr uint32_t FRAME_INTERVAL_DIMMED_MS = 200;  // 減光中は約5fpsで十分
constexpr uint32_t DIM_TIMEOUT_MS = 5000;  // 無操作でこの時間経過したら減光
constexpr uint32_t BATTERY_SYNC_INTERVAL_MS = 60000;  // BLE への残量通知間隔
// 起動直後に BtnA(シリアル設定モード)を監視する時間
constexpr uint32_t BTN_SCAN_WINDOW_MS = 1500;

AppConfig appConfig;
PowerMonitor powerMonitor;
PresenterTimer presenterTimer;
HidRemote hidRemote;
InputManager inputManager;
AlertManager alertManager;
TimeSync timeSync;

M5Canvas canvas(&M5.Display);

TimerScreen timerScreen(presenterTimer, hidRemote, appConfig, powerMonitor,
                        timeSync);
SettingsScreen settingsScreen(appConfig, presenterTimer, alertManager);
ScreenManager screenManager;

uint32_t lastDrawMs = 0;

// 省電力減光: 無操作 DIM_TIMEOUT_MS で dim_brightness% まで暗くし、
// タッチ/フリック/物理ボタンで通常輝度に戻す
uint32_t lastActivityMs = 0;
bool displayDimmed = false;

void applyNormalBrightness() {
    M5.Display.setBrightness((uint8_t)(appConfig.brightness() * 255 / 100));
}

// BtnA を押しながら起動したときに出す案内(シリアル入力待ちの間の表示)
void showSerialSetupScreen() {
    const int32_t cx = M5.Display.width() / 2;
    const int32_t cy = M5.Display.height() / 2;
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setFont(&fonts::FreeSansBold18pt7b);
    M5.Display.setTextColor(0xFFFFFFu);
    M5.Display.drawString("WiFi SETUP", cx, cy - 30);
    M5.Display.setFont(&fonts::FreeSansBold12pt7b);
    M5.Display.setTextColor(0x9E9E9Eu);
    M5.Display.drawString("use serial console", cx, cy + 20);
    M5.Display.drawString("waiting for input...", cx, cy + 54);
    M5.Display.setTextColor(0x616161u);
    M5.Display.drawString("BtnB : cancel", cx, cy + 92);
}

}  // namespace

void setup(void) {
    auto cfg = M5.config();
    M5.begin(cfg);

    // 省電力: CPU を 160MHz に落とす(BLE は 80MHz 以上で動作可)。
    // 描画のもたつき等の問題が出た場合は 240 に戻すこと
    setCpuFrequencyMhz(160);

    // USB CDC 構成(ARDUINO_USB_CDC_ON_BOOT=1)では Serial の実体が HWCDC で
    // HardwareSerial ではないため、M5Unified の Serial.begin()(#ifdef
    // HardwareSerial_h ガード付き)が呼ばれない。begin() しない HWCDC は
    // tx_ring_buf が NULL で write() が出力を捨てるので、明示的に開く。
    // (ESP_LOG は IDF コンソール経由なので、これが無くてもログだけは見える)
    Serial.begin(115200);
    Serial.println();
    Serial.println("[boot] m5stopwatch-presenter (hold BtnA for WiFi setup)");

    appConfig.begin();
    powerMonitor.begin();
    powerMonitor.turnOffLed();  // 本体 LED は使わないので消灯しておく
    applyNormalBrightness();
    lastActivityMs = millis();

    // 466x466 の全画面スプライト(PSRAM 必須)
    canvas.setPsram(true);
    canvas.createSprite(M5.Display.width(), M5.Display.height());

    // BtnA を押しながら起動したら、シリアルから WiFi 設定を入力する
    // (config.json に平文で書きたくない場合の入力口)。
    // 押すタイミングが多少ずれても拾えるよう、起動後しばらく監視する
    bool enterSerialSetup = false;
    const uint32_t setupScanUntilMs = millis() + BTN_SCAN_WINDOW_MS;
    while (millis() < setupScanUntilMs) {
        M5.update();
        if (M5.BtnA.isPressed()) {
            enterSerialSetup = true;
            break;
        }
        delay(20);
    }
    if (enterSerialSetup) {
        showSerialSetupScreen();
        TimeSync::promptCredentialsOverSerial(appConfig);
    }

    // 起動時に押していたボタンの「離し」が単押しとして確定し、
    // タイマーが勝手に走り出すのを防ぐ(離されるまで待ってエッジを消化する)
    while (M5.BtnA.isPressed() || M5.BtnB.isPressed()) {
        M5.update();
        delay(10);
    }
    M5.update();

    // 起動時のみ WiFi に接続して NTP → RTC 同期(接続は非ブロッキング)
    timeSync.begin(appConfig);

    presenterTimer.setDurationMs(appConfig.presentationSec() * 1000UL);

    hidRemote.setKeys(AppConfig::keyNameToUsage(appConfig.nextKeyName()),
                      AppConfig::keyNameToUsage(appConfig.prevKeyName()));
    hidRemote.begin("M5WatchClicker");

    alertManager.begin(appConfig);

    screenManager.begin(timerScreen, settingsScreen);
}

void loop(void) {
    M5.update();
    inputManager.update();

    // --- 入力ディスパッチ ---
    const FlickDirection flick = inputManager.pollFlick();
    if (flick != FlickDirection::None) {
        // タイマー走行中はタイマー画面からの上下フリック(設定画面への遷移)を
        // 無効化する: ページ送りのつもりの誤フリックで設定に入るのを防ぐ。
        // 設定画面側からの復帰は妨げない(通常は走行中に設定画面へは入れない)
        const bool verticalFlick =
            (flick == FlickDirection::Up || flick == FlickDirection::Down);
        const bool blockScreenSwitch = verticalFlick &&
                                       presenterTimer.isRunning() &&
                                       screenManager.isTimerScreenActive();
        if (!blockScreenSwitch) {
            screenManager.dispatchFlick(
                flick);  // Up/Down は画面切替に変換される
        }
    }

    const ButtonEvent buttonEvent = inputManager.pollButtonEvent();
    if (buttonEvent != ButtonEvent::None) {
        screenManager.dispatchButton(buttonEvent);
    }

    // タッチは毎フレーム渡す(クリック/ホールドの判定は各画面が行う。
    // 設定画面の [-][+] 長押しリピートにホールド状態が必要)
    const auto touch = M5.Touch.getDetail();
    screenManager.dispatchTouch(touch);

    // --- 省電力減光 ---
    // 減光するかどうかは電球アイコン(TimerScreen::keepBright)だけで決める。
    // 給電の抜き差しは TimerScreen 側で電球の初期値に反映されるので、
    // ここで給電状態を見ると「電球オフなのに暗くならない」ずれが生じる。
    // 操作中と常時点灯中は通常輝度へ即復帰させる
    const uint32_t nowMs = millis();
    const bool inputActive =
        M5.BtnA.isPressed() || M5.BtnB.isPressed() || touch.isPressed() ||
        flick != FlickDirection::None || buttonEvent != ButtonEvent::None;
    if (inputActive || timerScreen.keepBright()) {
        lastActivityMs = nowMs;
        if (displayDimmed) {
            displayDimmed = false;
            applyNormalBrightness();
        }
    } else if (!displayDimmed && nowMs - lastActivityMs >= DIM_TIMEOUT_MS) {
        displayDimmed = true;
        M5.Display.setBrightness(
            (uint8_t)(appConfig.dimBrightness() * 255 / 100));
    }

    // --- ロジック更新 ---
    // タイマーは設定画面表示中も裏で継続動作する(表示だけ切替)
    hidRemote.update();  // 保留中のキーrelease送信
    timeSync.update();   // 起動時の WiFi/NTP 同期を進める
    powerMonitor.update();
    alertManager.update(presenterTimer.remainingMs(),
                        presenterTimer.isRunning());
    screenManager.update();

    // --- BLE へバッテリー残量を定期反映 ---
    static uint32_t lastBatterySyncMs = 0;
    if (nowMs - lastBatterySyncMs >= BATTERY_SYNC_INTERVAL_MS) {
        lastBatterySyncMs = nowMs;
        const int percent = powerMonitor.batteryPercent();
        if (percent >= 0) {
            hidRemote.setBatteryLevel((uint8_t)percent);
        }
    }

    // --- 描画(通常は約30fps、減光中は約5fpsに間引いて省電力) ---
    const uint32_t frameIntervalMs =
        displayDimmed ? FRAME_INTERVAL_DIMMED_MS : FRAME_INTERVAL_MS;
    const uint32_t now = millis();
    if (now - lastDrawMs >= frameIntervalMs) {
        lastDrawMs = now;
        canvas.fillScreen(TFT_BLACK);  // AMOLED: 黒基調が省電力・焼き付き対策
        screenManager.draw(canvas);
        canvas.pushSprite(0, 0);
    }

    delay(1);
}
