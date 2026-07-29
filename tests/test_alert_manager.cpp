// AlertManager のホストテスト(プロジェクト成果物ではない)
#include <cstdio>
#include <vector>

#include "M5Unified.h"
#include "alert_manager.hpp"

MockM5 M5;
static uint32_t g_now = 0;
uint32_t millis() {
    return g_now;
}

static int g_failures = 0;

static void check(const char* scenario, bool ok) {
    printf("%-44s : %s\n", scenario, ok ? "OK" : "NG");
    if (!ok) {
        ++g_failures;
    }
}

// 残り時間 fromMs → toMs まで、10ms 刻み(実時間)で 1000ms ぶん走らせる。
// 残り時間は線形に減らす簡易シミュレーション
static void runCountdown(AlertManager& am, uint32_t fromMs, uint32_t toMs,
                         bool running = true) {
    constexpr int STEPS = 100;
    for (int i = 0; i <= STEPS; ++i) {
        g_now += 10;
        const uint32_t remaining =
            fromMs - (uint64_t)(fromMs - toMs) * i / STEPS;
        am.update(remaining, running);
    }
}

// 現在の残り時間のまま時間だけ進める(振動再生の消化用)
static void runIdle(AlertManager& am, uint32_t remainingMs,
                    uint32_t durationMs) {
    for (uint32_t t = 0; t < durationMs; t += 10) {
        g_now += 10;
        am.update(remainingMs, true);
    }
}

int main() {
    // 共通設定: 5分前 / 1分前(振動回数は決め打ち: 短x1, 短x2, 時間切れ=長x3)
    AppConfig config;
    config.alerts().clear();
    config.alerts().push_back(AlertSetting{300, true});
    config.alerts().push_back(AlertSetting{60, true});

    // 1. 5分閾値の通過で short1(強度200、ON150 x1)が再生される
    {
        AlertManager am;
        am.begin(config);
        M5.Power = MockPower{};
        g_now = 1000;
        runCountdown(am, 310000, 295000);  // 5:10 → 4:55
        runIdle(am, 295000, 1000);         // 振動を最後まで消化
        const auto& h = M5.Power.history;
        bool ok = (h.size() == 2) && h[0].strength == 200 && h[1].strength == 0;
        // ON の時間もざっくり検証(10ms 刻みなので ±20ms 許容)
        if (ok) {
            const auto near = [](uint32_t a, uint32_t b) {
                return (a > b ? a - b : b - a) <= 20;
            };
            ok = near(h[1].atMs - h[0].atMs, 150);
        }
        check("5min threshold fires short1 (200, x1)", ok);

        // 2. 同じ閾値は再発火しない
        const size_t callCount = M5.Power.history.size();
        runCountdown(am, 295000, 290000);
        check("no refire below threshold",
              M5.Power.history.size() == callCount);

        // 3. 1分閾値で short2(強度200 x2)が再生される
        M5.Power.history.clear();
        runCountdown(am, 65000, 55000);  // 1:05 → 0:55
        runIdle(am, 55000, 1500);
        const auto& h3 = M5.Power.history;
        bool ok3 = h3.size() == 4 && h3[0].strength == 200 &&
                   h3[2].strength == 200 && h3[3].strength == 0;
        check("1min threshold fires short2 (200, x2)", ok3);

        // 4. 時間切れ(残り0)で long3(強度255 x3)が再生される
        M5.Power.history.clear();
        runCountdown(am, 10000, 0);  // 0:10 → 0:00
        runIdle(am, 0, 2500);
        const auto& h4 = M5.Power.history;
        bool ok4 = h4.size() == 6 && h4[0].strength == 255 &&
                   h4[4].strength == 255 && h4[5].strength == 0;
        check("time up fires long3 (255, x3)", ok4);
    }

    // 4. 無効化した通知は発火しない
    {
        AlertManager am;
        AppConfig cfg;
        cfg.alerts().clear();
        cfg.alerts().push_back(AlertSetting{300, false});
        am.begin(cfg);
        M5.Power = MockPower{};
        g_now = 1000;
        runCountdown(am, 310000, 290000);
        check("disabled alert does not fire", M5.Power.history.empty());
    }

    // 5. 停止中(timerRunning=false)は閾値を跨いでも発火しない
    {
        AlertManager am;
        am.begin(config);
        M5.Power = MockPower{};
        g_now = 1000;
        runCountdown(am, 310000, 290000, /*running=*/false);
        check("no fire while timer stopped", M5.Power.history.empty());
    }

    // 6. リセットで残り時間が増える方向のジャンプでは発火しない
    {
        AlertManager am;
        am.begin(config);
        M5.Power = MockPower{};
        g_now = 1000;
        runCountdown(am, 250000,
                     240000);  // 4:10 → 4:00(すでに5分は通過済み扱い)
        g_now += 10;
        am.update(1800000, true);  // リセット: 30:00 に巻き戻し
        runCountdown(am, 1800000, 1790000);
        check("reset jump does not fire", M5.Power.history.empty());

        // 7. リセット後の再カウントダウンでは再度発火する
        runCountdown(am, 310000, 295000);
        check("refires after reset countdown", !M5.Power.history.empty());
    }

    printf("\n%s (failures=%d)\n", g_failures == 0 ? "ALL PASS" : "FAILED",
           g_failures);
    return g_failures == 0 ? 0 : 1;
}
