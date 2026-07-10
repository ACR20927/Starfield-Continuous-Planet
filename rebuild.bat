@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d d:\steam\steamapps\common\Starfield\customlanding\build
echo === Reconfiguring CMake ===
cmake .. -G "Ninja Multi-Config" 2>&1
echo === CMAKE_EXIT_CODE=%ERRORLEVEL% ===
echo === Building Debug ===
ninja -f build-Debug.ninja 2>&1
echo === BUILD_EXIT_CODE=%ERRORLEVEL% ===
