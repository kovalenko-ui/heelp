@echo off
setlocal
set "ROOT=%~dp0"
set "SRC=%ROOT%SysSweep_Native.cpp"
set "OUT=%ROOT%SysSweep_Native.exe"

where g++ >nul 2>nul
if %errorlevel%==0 (
  g++ -O2 -municode -mwindows -static -o "%OUT%" "%SRC%" -lcomctl32 -lshell32 -luser32 -lgdi32
  if %errorlevel%==0 (echo [OK] %OUT% & pause & exit /b 0)
)

where cl >nul 2>nul
if %errorlevel%==0 (
  cl /O2 /EHsc /MT /DUNICODE /D_UNICODE "%SRC%" /Fe:"%OUT%" /link /SUBSYSTEM:WINDOWS comctl32.lib shell32.lib user32.lib gdi32.lib
  if %errorlevel%==0 (echo [OK] %OUT% & pause & exit /b 0)
)

echo [ERROR] No compiler (g++ or cl.exe) on this PC.
echo Use GitHub Actions (.github\workflows\build.yml) to build SysSweep_Native.exe.
pause
exit /b 1
