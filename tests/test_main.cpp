#include <cstdio>

int run_localization_settings_tests();
int run_gate_math_tests();
int run_bow_math_tests();
int run_ui_layout_tests();
int run_truck_catalog_tests();
int run_truck_turret_tests();

int main() {
    int failures = 0;
    failures += run_localization_settings_tests();
    failures += run_gate_math_tests();
    failures += run_bow_math_tests();
    failures += run_ui_layout_tests();
    failures += run_truck_catalog_tests();
    failures += run_truck_turret_tests();
    if (failures != 0) {
        std::printf("FAILED: %d assertion(s)\n", failures);
        return 1;
    }
    std::printf("All core tests passed.\n");
    return 0;
}
