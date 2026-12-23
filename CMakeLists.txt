cmake_minimum_required(VERSION 3.16)
project(BopCore VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(BopCore WIN32
    src/main.cpp
    src/arm_cpu.cpp
    src/arm_asm.cpp
    src/core/catalog.cpp
    src/core/pack_manager.cpp
    src/core/lang_handler.cpp
    src/core/compiler_runner.cpp
    src/core/gdb_rsp_client.cpp
    src/engines/arm7_engine.cpp
    src/engines/mcs51_engine.cpp
    src/engines/avr8_engine.cpp
    src/engines/z80_engine.cpp
    src/engines/riscv_engine.cpp
    src/engines/universal_engine.cpp
    src/circuit/circuit_sim.cpp
    src/bridge/bridge_manager.cpp
    src/bridge/usb_driver_hub.cpp
    src/ui/library_dialog.cpp
    src/ui/sensor_panel.cpp
    src/ui/circuit_panel.cpp
)

target_include_directories(BopCore PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/third_party/include
)

if(WIN32)
    target_link_libraries(BopCore PRIVATE
        comctl32
        comdlg32
        gdi32
        winhttp
        bcrypt
        shell32
        winmm
        vfw32
        ws2_32
        bthprops
        setupapi
    )
    if(MINGW)
        target_link_options(BopCore PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()
