@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d "D:\steam\steamapps\common\Starfield\customlanding\build"
cmake --build . --config Release > "D:\steam\steamapps\common\Starfield\customlanding\build_output.txt" 2>&1
echo EXIT_CODE=%errorlevel% >> "D:\steam\steamapps\common\Starfield\customlanding\build_output.txt"
