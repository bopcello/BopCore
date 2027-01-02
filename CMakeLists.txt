cmake_minimum_required(VERSION 3.16)
project(BopCore VERSION 6.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(BopCore WIN32
    src/main.cpp
    src/arm_cpu.cpp
    src/arm_asm.cpp
    src/core/catalog.cpp
    src/core/component_db.cpp
    src/core/db_resolver.cpp
    src/core/pack_manager.cpp
    src/core/lang_handler.cpp
    src/core/compiler_runner.cpp
    src/core/debug_controller.cpp
    src/core/gdb_rsp_client.cpp
    src/core/pin_database.cpp
    src/core/project_manager.cpp
    src/core/industry_importer.cpp
    src/core/pin_router.cpp
    src/engines/arm7_engine.cpp
    src/engines/mcs51_engine.cpp
    src/engines/avr8_engine.cpp
    src/engines/z80_engine.cpp
    src/engines/riscv_engine.cpp
    src/engines/universal_engine.cpp
    src/circuit/circuit_sim.cpp
    src/circuit/circuit_units.cpp
    src/circuit/circuit_importer.cpp
    src/circuit/ngspice_backend.cpp
    src/circuit/scope_engine.cpp
    src/bridge/bridge_manager.cpp
    src/bridge/usb_driver_hub.cpp
    src/bridge/keyboard_matrix.cpp
    src/ui/library_dialog.cpp
    src/ui/sensor_panel.cpp
    src/ui/circuit_panel.cpp
    src/ui/component_explorer.cpp
    src/ui/project_panel.cpp
    third_party/pugixml/pugixml.cpp
    third_party/miniz/miniz.c
    third_party/sqlite3/sqlite3.c
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_impl_win32.cpp
    third_party/imgui/imgui_impl_dx11.cpp
    third_party/imgui-node-editor/crude_json.cpp
    third_party/imgui-node-editor/imgui_canvas.cpp
    third_party/imgui-node-editor/imgui_node_editor.cpp
    third_party/imgui-node-editor/imgui_node_editor_api.cpp
)

target_include_directories(BopCore PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/third_party/include
    ${CMAKE_SOURCE_DIR}/third_party/imgui
    ${CMAKE_SOURCE_DIR}/third_party/imgui-node-editor
    ${CMAKE_SOURCE_DIR}/third_party/pugixml
    ${CMAKE_SOURCE_DIR}/third_party/miniz
    ${CMAKE_SOURCE_DIR}/third_party/sqlite3
)

if(WIN32)
    target_link_libraries(BopCore PRIVATE
        comctl32
        comdlg32
        gdi32
        d3d11
        dxgi
        d3dcompiler
        dwmapi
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
