// InputManager のホストテスト(プロジェクト成果物ではない)
#include <cstdio>
#include <vector>

#include "M5Unified.h"
#include "input_manager.hpp"

MockM5 M5;
static uint32_t g_now = 0;
uint32_t millis() {
    return g_now;
}

static InputManager* g_input = nullptr;
static std::vector<ButtonEvent> g_events;
static int g_failures = 0;

// 10ms 刻みで時刻 t まで進める(ボタン状態は呼び出し前に設定)
static void runUntil(uint32_t t) {
    while (g_now < t) {
        g_now += 10;
        g_input->update();
        M5.BtnA.commit();
        M5.BtnB.commit();
        ButtonEvent e;
        while ((e = g_input->pollButtonEvent()) != ButtonEvent::None) {
            g_events.push_back(e);
        }
    }
}

static void reset(uint32_t startAt = 0) {
    static InputManager fresh;
    fresh = InputManager{};
    g_input = &fresh;
    g_events.clear();
    g_now = startAt;
    M5.BtnA = MockButton{};
    M5.BtnB = MockButton{};
    M5.Touch.detail = m5::touch_detail_t{};
}

static const char* name(ButtonEvent e) {
    switch (e) {
        case ButtonEvent::AClicked:
            return "AClicked";
        case ButtonEvent::BClicked:
            return "BClicked";
        case ButtonEvent::ARepeat:
            return "ARepeat";
        case ButtonEvent::BRepeat:
            return "BRepeat";
        case ButtonEvent::ComboClicked:
            return "ComboClicked";
        case ButtonEvent::ComboHeld:
            return "ComboHeld";
        default:
            return "None";
    }
}

static void expect(const char* scenario,
                   const std::vector<ButtonEvent>& expected) {
    bool ok = true;
    // リピートは回数がタイミング依存なので、期待列に Repeat が含まれる場合は
    // 「順序を保った部分一致 + 期待外の種類が混ざっていない」ことを確認する
    if (g_events != expected) {
        ok = false;
    }
    printf("%-40s : %s\n", scenario, ok ? "OK" : "NG");
    if (!ok) {
        ++g_failures;
        printf("  expected:");
        for (auto e : expected) printf(" %s", name(e));
        printf("\n  actual  :");
        for (auto e : g_events) printf(" %s", name(e));
        printf("\n");
    }
}

int main() {
    // 1. 単押し: リリース時に AClicked が1回
    reset();
    M5.BtnA.pressed = true;
    runUntil(100);
    M5.BtnA.pressed = false;
    runUntil(200);
    expect("single click A", {ButtonEvent::AClicked});

    // 2. 長押し: 600ms で AHeld を1回、その後 150ms 間隔でリピート。
    //    リリース時にクリックは出ない
    reset();
    M5.BtnA.pressed = true;
    runUntil(1000);  // 600(Held + 初回), 750, 900 の3回リピートするはず
    M5.BtnA.pressed = false;
    runUntil(1100);
    expect("hold A (held once, then repeats)",
           {ButtonEvent::AHeld, ButtonEvent::ARepeat, ButtonEvent::ARepeat,
            ButtonEvent::ARepeat});

    // 3. コンボ短押し: ComboClicked が1回、単押しは出ない
    reset();
    M5.BtnA.pressed = true;
    runUntil(50);
    M5.BtnB.pressed = true;
    runUntil(200);
    M5.BtnA.pressed = false;
    M5.BtnB.pressed = false;
    runUntil(300);
    expect("combo short press", {ButtonEvent::ComboClicked});

    // 4. コンボ長押し: 500ms で ComboHeld が1回、リリースで何も出ない
    reset();
    M5.BtnA.pressed = true;
    runUntil(50);
    M5.BtnB.pressed = true;
    runUntil(700);
    M5.BtnA.pressed = false;
    M5.BtnB.pressed = false;
    runUntil(800);
    expect("combo held (reset)", {ButtonEvent::ComboHeld});

    // 5. リピート中に相方押下: リピート停止、コンボにも単押しにもならない
    reset();
    M5.BtnA.pressed = true;
    runUntil(700);  // 600 で初回リピート発火済み
    M5.BtnB.pressed = true;
    runUntil(1500);  // 以後リピートは止まり、ComboHeld も出ない
    M5.BtnA.pressed = false;
    M5.BtnB.pressed = false;
    runUntil(1600);
    expect("other press during repeat -> suppress",
           {ButtonEvent::AHeld, ButtonEvent::ARepeat});

    // 6. 順次の単押し: それぞれクリックが出る
    reset();
    M5.BtnA.pressed = true;
    runUntil(100);
    M5.BtnA.pressed = false;
    runUntil(200);
    M5.BtnB.pressed = true;
    runUntil(300);
    M5.BtnB.pressed = false;
    runUntil(400);
    expect("sequential clicks A then B",
           {ButtonEvent::AClicked, ButtonEvent::BClicked});

    // 7. コンボ後に片方を押し直し: 通常の単押しとして復帰する
    reset();
    M5.BtnA.pressed = true;
    M5.BtnB.pressed = true;
    runUntil(700);  // ComboHeld
    M5.BtnB.pressed = false;
    runUntil(800);  // A は押しっぱなし(抑止継続)
    M5.BtnA.pressed = false;
    runUntil(900);
    M5.BtnA.pressed = true;  // 押し直し
    runUntil(1000);
    M5.BtnA.pressed = false;
    runUntil(1100);
    expect("re-press after combo -> normal click",
           {ButtonEvent::ComboHeld, ButtonEvent::AClicked});

    // 7-b. 長押しを続けても BHeld は1回だけ(タイマー画面のリセット用)
    reset();
    M5.BtnB.pressed = true;
    runUntil(2500);
    M5.BtnB.pressed = false;
    runUntil(2600);
    {
        int heldCount = 0;
        int repeatCount = 0;
        for (auto e : g_events) {
            if (e == ButtonEvent::BHeld) ++heldCount;
            if (e == ButtonEvent::BRepeat) ++repeatCount;
        }
        const bool ok = (heldCount == 1) && (repeatCount > 5);
        printf("%-40s : %s\n", "long hold B -> BHeld once", ok ? "OK" : "NG");
        if (!ok) {
            ++g_failures;
            printf("  held=%d repeat=%d\n", heldCount, repeatCount);
        }
    }

    // 8. フリック判定
    reset();
    M5.Touch.detail.flicked = true;
    M5.Touch.detail.dx = -120;
    M5.Touch.detail.dy = 10;
    g_now += 10;
    g_input->update();
    const bool flickOk = (g_input->pollFlick() == FlickDirection::Left);
    printf("%-40s : %s\n", "flick left", flickOk ? "OK" : "NG");
    if (!flickOk)
        ++g_failures;

    // 9. ゆっくりスワイプ(drag_end)もフリックとして扱う
    reset();
    M5.Touch.detail.dragged = true;
    M5.Touch.detail.dx = -120;
    M5.Touch.detail.dy = 10;
    g_now += 10;
    g_input->update();
    const bool dragOk = (g_input->pollFlick() == FlickDirection::Left);
    printf("%-40s : %s\n", "slow swipe (drag) left", dragOk ? "OK" : "NG");
    if (!dragOk)
        ++g_failures;

    // 10. 斜めフリックは水平優先(縦が横の2倍以下なら左右と判定)
    reset();
    M5.Touch.detail.flicked = true;
    M5.Touch.detail.dx = -80;
    M5.Touch.detail.dy = 100;
    g_now += 10;
    g_input->update();
    const bool diagOk = (g_input->pollFlick() == FlickDirection::Left);
    printf("%-40s : %s\n", "diagonal flick -> horizontal",
           diagOk ? "OK" : "NG");
    if (!diagOk)
        ++g_failures;

    // 11. 明確な縦フリック(縦が横の2倍超)は上下と判定
    reset();
    M5.Touch.detail.flicked = true;
    M5.Touch.detail.dx = 20;
    M5.Touch.detail.dy = -150;
    g_now += 10;
    g_input->update();
    const bool vertOk = (g_input->pollFlick() == FlickDirection::Up);
    printf("%-40s : %s\n", "vertical flick up", vertOk ? "OK" : "NG");
    if (!vertOk)
        ++g_failures;

    printf("\n%s (failures=%d)\n", g_failures == 0 ? "ALL PASS" : "FAILED",
           g_failures);
    return g_failures == 0 ? 0 : 1;
}
