#!/bin/sh
# ホストテスト実行スクリプト(M5Unified をモックして PC 上でロジックを検証する)
# ディレクトリ名を test/ にしていないのは、pio test (Unity) と衝突させないため
set -e
cd "$(dirname "$0")"
g++ -std=c++17 -I mock -I ../src -o /tmp/m5sp_test_input \
    test_input_manager.cpp ../src/input_manager.cpp
/tmp/m5sp_test_input

g++ -std=c++17 -I mock -I ../src -o /tmp/m5sp_test_alert \
    test_alert_manager.cpp ../src/alert_manager.cpp
/tmp/m5sp_test_alert

g++ -std=c++17 -I mock -I ../src -o /tmp/m5sp_test_timer \
    test_presenter_timer.cpp ../src/presenter_timer.cpp
/tmp/m5sp_test_timer
