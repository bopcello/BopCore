@echo off
if not exist "component_database\components.sqlite" (
    if exist "component_database\chunks\manifest.json" (
        echo Reconstructing component database from chunks...
        python scripts\db\assemble_database.py --if-missing
        if %ERRORLEVEL% NEQ 0 (
            echo ERROR: Failed to reconstruct component_database\components.sqlite from chunks.
            exit /b %ERRORLEVEL%
        )
    ) else (
        echo ERROR: Missing component_database\components.sqlite and component_database\chunks\manifest.json.
        exit /b 1
    )
)
set RES_OBJ=
if exist "windows\installer\resources\app_icon.ico" (
    if not exist "build" mkdir build
    windres src\app.rc -O coff -o build\app_res.o
    if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
    set RES_OBJ=build\app_res.o
)

if not exist "build\obj_tp" mkdir build\obj_tp
if not exist "build\obj_tp\pugixml.o" (
    g++ -O2 -std=c++17 -c third_party/pugixml/pugixml.cpp -o build/obj_tp/pugixml.o
    if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
)
if not exist "build\obj_tp\miniz.o" (
    gcc -O2 -c third_party/miniz/miniz.c -o build/obj_tp/miniz.o
    if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
)
if not exist "build\obj_tp\sqlite3.o" (
    gcc -O2 -DSQLITE_THREADSAFE=1 -c third_party/sqlite3/sqlite3.c -o build/obj_tp/sqlite3.o
    if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
)
for %%F in (imgui imgui_draw imgui_tables imgui_widgets imgui_impl_win32 imgui_impl_dx11) do (
    if not exist "build\obj_tp\%%F.o" (
        g++ -O2 -std=c++17 -Ithird_party/imgui -c third_party/imgui/%%F.cpp -o build/obj_tp/%%F.o
        if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
    )
)
for %%F in (crude_json imgui_canvas imgui_node_editor imgui_node_editor_api) do (
    if not exist "build\obj_tp\%%F.o" (
        g++ -O2 -std=c++17 -Ithird_party/imgui -Ithird_party/imgui-node-editor -c third_party/imgui-node-editor/%%F.cpp -o build/obj_tp/%%F.o
        if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
    )
)

g++ -O2 -std=c++17 -Wall -Wextra -Ithird_party/include -Ithird_party/imgui -Ithird_party/imgui-node-editor -Ithird_party/pugixml -Ithird_party/miniz -Isrc -mwindows -static -static-libgcc -static-libstdc++ ^
    src/main.cpp src/arm_cpu.cpp src/arm_asm.cpp ^
    src/core/catalog.cpp src/core/component_db.cpp src/core/db_resolver.cpp src/core/pack_manager.cpp src/core/lang_handler.cpp src/core/compiler_runner.cpp src/core/gdb_rsp_client.cpp ^
    src/core/debug_controller.cpp ^
    src/core/pin_database.cpp src/core/project_manager.cpp src/core/industry_importer.cpp src/core/pin_router.cpp ^
    src/engines/arm7_engine.cpp src/engines/mcs51_engine.cpp src/engines/avr8_engine.cpp ^
    src/engines/z80_engine.cpp src/engines/riscv_engine.cpp src/engines/universal_engine.cpp ^
    src/circuit/circuit_sim.cpp src/circuit/circuit_importer.cpp src/circuit/circuit_units.cpp src/circuit/ngspice_backend.cpp src/circuit/scope_engine.cpp ^
    src/bridge/bridge_manager.cpp src/bridge/usb_driver_hub.cpp src/bridge/keyboard_matrix.cpp ^
    src/ui/library_dialog.cpp src/ui/sensor_panel.cpp src/ui/circuit_panel.cpp src/ui/component_explorer.cpp src/ui/project_panel.cpp ^
    build/obj_tp/pugixml.o build/obj_tp/miniz.o build/obj_tp/sqlite3.o ^
    build/obj_tp/imgui.o build/obj_tp/imgui_draw.o build/obj_tp/imgui_tables.o build/obj_tp/imgui_widgets.o build/obj_tp/imgui_impl_win32.o build/obj_tp/imgui_impl_dx11.o ^
    build/obj_tp/crude_json.o build/obj_tp/imgui_canvas.o build/obj_tp/imgui_node_editor.o build/obj_tp/imgui_node_editor_api.o ^
    %RES_OBJ% ^
    -lcomctl32 -lcomdlg32 -lgdi32 -ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lwinhttp -lbcrypt -lshell32 -lwinmm -lvfw32 -lws2_32 -lbthprops -lsetupapi ^
    -o BopCore.exe
if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
echo Built BopCore.exe successfully.
echo NOTE: Keep Scintilla.dll and Lexilla.dll next to BopCore.exe.
