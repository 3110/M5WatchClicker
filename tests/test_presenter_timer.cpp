// PresenterTimer のホストテスト(プロジェクト成果物ではない)
#include <cstdio>

#include "presenter_timer.hpp"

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

int main() {
    PresenterTimer timer;
    timer.setDurationMs(10000);

    // 1. カウントダウン
    g_now = 1000;
    timer.start();
    g_now = 4000;
    check("countdown elapsed/remaining",
          timer.elapsedMs() == 3000 && timer.remainingMs() == 7000);

    // 2. 停止で経過時間が凍結する
    timer.stop();
    g_now = 6000;
    check("stop freezes elapsed",
          timer.elapsedMs() == 3000 && !timer.isRunning());

    // 3. 再開して満了(超過)まで進める
    timer.start();
    g_now = 20000;  // 3000 + 14000 = 17000ms 経過(7000ms 超過)
    check("expired with overtime", timer.isExpired() &&
                                       timer.remainingMs() == 0 &&
                                       timer.elapsedMs() == 17000);

    // 4. 満了後の停止で超過時間カウントも凍結する
    timer.stop();
    g_now = 25000;
    check("stop freezes overtime", timer.elapsedMs() == 17000 &&
                                       timer.isExpired() && !timer.isRunning());

    // 5. リセットで初期状態へ
    timer.reset();
    check("reset clears state", timer.elapsedMs() == 0 &&
                                    timer.remainingMs() == 10000 &&
                                    !timer.isRunning() && !timer.isExpired());

    printf("\n%s (failures=%d)\n", g_failures == 0 ? "ALL PASS" : "FAILED",
           g_failures);
    return g_failures == 0 ? 0 : 1;
}
