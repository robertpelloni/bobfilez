@echo off
rem Pin vcpkg to the known-good VS 2019 BuildTools: its VS scan otherwise
rem picks VS 18 (Insiders), whose vcvarsall.bat exits 143 under vcpkg's
rem environment probe (observed 2026-12-07; Dec 3 builds predate that VS).
set "VCPKG_VISUAL_STUDIO_PATH=C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools"
set "VCPKG_ROOT=C:\Users\hyper\workspace\bobfilez\vcpkg"
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d C:\Users\hyper\workspace\bobfilez
vcpkg\vcpkg.exe install --debug --triplet x64-windows --x-wait-for-lock --x-manifest-root=C:\Users\hyper\workspace\bobfilez --x-install-root=C:\Users\hyper\workspace\bobfilez\build-msvc\vcpkg_installed
