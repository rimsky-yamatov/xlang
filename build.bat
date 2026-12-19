@echo off
setlocal enabledelayedexpansion
rem Builds x.exe and the bundled TinyCC on Windows without `make`.
rem Requires MinGW-w64 gcc on PATH (https://winlibs.com).
rem NOTE: this script has not been run on a real Windows host.

if not exist third_party\tinycc\win32\build-tcc.bat (
    echo TinyCC submodule is missing: run "git submodule update --init"
    exit /b 1
)

where gcc >nul 2>nul
if not %ERRORLEVEL%==0 (
    echo gcc not found on PATH. Install MinGW-w64 and retry.
    exit /b 1
)

set ROOT=%~dp0
set SOURCES=
for %%f in (src\*.c) do set SOURCES=!SOURCES! %%f

echo Building x.exe...
gcc -std=c11 -O2 -Wall -Isrc -DX_DEFAULT_RUNTIME_DIR=\"%ROOT:\=/%runtime\" -DX_DEFAULT_TOOLCHAIN_DIR=\"%ROOT:\=/%toolchain\" !SOURCES! -o x.exe
if not %ERRORLEVEL%==0 exit /b 1

if not exist toolchain\tcc\tcc.exe (
    echo Building bundled TinyCC...
    pushd third_party\tinycc\win32
    call build-tcc.bat -c gcc -t x86_64 -i "%ROOT%toolchain\tcc"
    popd
)
if not exist toolchain\tcc\tcc.exe (
    echo TinyCC build failed.
    exit /b 1
)
echo Built x.exe and toolchain\tcc\tcc.exe
