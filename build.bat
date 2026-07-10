@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d d:\steam\steamapps\common\Starfield\customlanding\build
ninja 2>&1
echo BUILD_EXIT_CODE=%ERRORLEVEL%
