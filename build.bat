@echo off
set RES_OBJ=
if exist "windows\installer\resources\app_icon.ico" (
    if not exist "build" mkdir build
    windres src\app.rc -O coff -o build\app_res.o
    if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
    set RES_OBJ=build\app_res.o
)

g++ -O2 -std=c++17 -Wall -Wextra -Ithird_party/include -mwindows -static -static-libgcc -static-libstdc++ ^
    src/main.cpp src/arm_cpu.cpp src/arm_asm.cpp %RES_OBJ% ^
    -lcomctl32 -lcomdlg32 -lgdi32 ^
    -o LPC2148_uVision.exe
if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%
echo Built LPC2148_uVision.exe successfully.
echo NOTE: Keep Scintilla.dll and Lexilla.dll next to LPC2148_uVision.exe.
