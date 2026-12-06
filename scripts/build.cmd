@echo off
setlocal
cd /d "%~dp0.."
if not defined QNX_SDK set "QNX_SDK=%USERPROFILE%\Documents\QNX\SDB80"
call "%QNX_SDK%\qnxsdp-env.bat"
if errorlevel 1 exit /b 1
cmake -S . -B build/qnx -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-x86_64.cmake -DCMAKE_BUILD_TYPE=Debug
if errorlevel 1 exit /b 1
cmake --build build/qnx
exit /b %errorlevel%
