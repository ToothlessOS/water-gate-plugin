add_executable(watergate_core_tests
    test_main.cpp
    test_localization_settings.cpp
    test_gate_math.cpp
    test_bow_math.cpp
    test_ui_layout.cpp
    test_truck_catalog.cpp
    test_truck_turret.cpp
    ../src/localization.cpp
    ../src/settings.cpp
    ../src/truck_catalog.cpp
    ../src/truck_turret.cpp
    ../src/gate_math.cpp
    ../src/bow_math.cpp
    ../src/ui_layout.cpp
)

target_include_directories(watergate_core_tests PRIVATE ../src)
target_compile_definitions(watergate_core_tests PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(watergate_core_tests PRIVATE /W4 /permissive- /utf-8 /EHsc /MP)
endif()

add_test(NAME watergate_core_tests COMMAND watergate_core_tests)
