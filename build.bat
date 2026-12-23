@echo off
set RES_OBJ=
if exist "windows\installer\resources\app_icon.ico" (
    if not exist "build" mkdir build
    windres src\app.rc -O coff -o build\app_res.o
    if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
    set RES_OBJ=build\app_res.o
)

g++ -O2 -std=c++17 -Wall -Wextra -Ithird_party/include -Isrc -mwindows -static -static-libgcc -static-libstdc++ ^
    src/main.cpp src/arm_cpu.cpp src/arm_asm.cpp ^
    src/core/catalog.cpp src/core/pack_manager.cpp src/core/lang_handler.cpp src/core/compiler_runner.cpp src/core/gdb_rsp_client.cpp ^
    src/engines/arm7_engine.cpp src/engines/mcs51_engine.cpp src/engines/avr8_engine.cpp ^
    src/engines/z80_engine.cpp src/engines/riscv_engine.cpp src/engines/universal_engine.cpp ^
    src/circuit/circuit_sim.cpp ^
    src/bridge/bridge_manager.cpp src/bridge/usb_driver_hub.cpp ^
    src/ui/library_dialog.cpp src/ui/sensor_panel.cpp src/ui/circuit_panel.cpp ^
    %RES_OBJ% ^
    -lcomctl32 -lcomdlg32 -lgdi32 -lwinhttp -lbcrypt -lshell32 -lwinmm -lvfw32 -lws2_32 -lbthprops -lsetupapi ^
    -o BopCore.exe
if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
echo Built BopCore.exe successfully.
echo NOTE: Keep Scintilla.dll and Lexilla.dll next to BopCore.exe.
