cmake_minimum_required(VERSION 3.21)

project(WaterGate VERSION 1.1.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "This initial WaterGate target supports Windows x64 only.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "WaterGate requires a 64-bit toolchain.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(XPSDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/xpsdk/SDK")
set(XPSDK_INCLUDE_DIR "${XPSDK_ROOT}/CHeaders/XPLM")
set(XPSDK_LIBRARY "${XPSDK_ROOT}/Libraries/Win/XPLM_64.lib")

if(NOT EXISTS "${XPSDK_LIBRARY}")
    message(FATAL_ERROR "X-Plane SDK 4.4.0-r2 was not found at ${XPSDK_ROOT}.")
endif()

add_library(WaterGate MODULE
    src/plugin.cpp
    src/localization.cpp
    src/settings.cpp
    src/truck_catalog.cpp
    src/truck_turret.cpp
    src/gate_math.cpp
    src/bow_math.cpp
    src/ui_layout.cpp
)

set_target_properties(WaterGate PROPERTIES
    PREFIX ""
    OUTPUT_NAME "WaterGate"
    SUFFIX ".xpl"
)

# Keep the output in an X-Plane 3.0+ plugin package layout for every config.
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(WaterGate PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/stage/WaterGate/win_x64"
        LIBRARY_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/stage/WaterGate/win_x64"
        ARCHIVE_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/stage/WaterGate/win_x64"
    )
endforeach()

target_include_directories(WaterGate PRIVATE "${XPSDK_INCLUDE_DIR}")
target_link_libraries(WaterGate PRIVATE "${XPSDK_LIBRARY}")

target_compile_definitions(WaterGate PRIVATE
    IBM=1
    XPLM200
    XPLM210
    XPLM300
    XPLM301
    XPLM302
    XPLM303
    XPLM400
    XPLM410
    XPLM420
    XPLM430
    XPLM440
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(WaterGate PRIVATE /W4 /permissive- /utf-8 /EHsc /MP)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_custom_command(TARGET WaterGate POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/resources"
                "$<TARGET_FILE_DIR:WaterGate>/../resources"
        COMMENT "Staging WaterGate runtime resources"
    )
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
