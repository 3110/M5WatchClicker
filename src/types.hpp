#pragma once

#include <cstdint>

// タッチフリックの方向
enum class FlickDirection : uint8_t
{
    None,
    Left,
    Right,
    Up,
    Down,
};

// InputManager が確定させたボタンイベント
// 単押しはリリース時に確定(コンボとの誤爆防止のため)
enum class ButtonEvent : uint8_t
{
    None,
    AClicked,      // BtnA 単押し確定
    BClicked,      // BtnB 単押し確定
    AHeld,         // BtnA 単独長押し(押下中に1回だけ)
    BHeld,         // BtnB 単独長押し(タイマー画面: リセット)
    ARepeat,       // BtnA 長押しリピート(設定画面の連続変化用)
    BRepeat,       // BtnB 長押しリピート
    ComboClicked,  // 両ボタン同時短押し(設定画面: 項目選択の移動)
    ComboHeld,     // 両ボタン同時長押し(タイマー画面: リセット)
};
