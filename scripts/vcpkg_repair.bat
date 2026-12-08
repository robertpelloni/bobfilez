@echo off
rem Single-instance vcpkg manifest install. Two rules learned the hard
rem way (2026-12-07/08): (1) run EXACTLY ONE install at a time - the
rem toolchain spawns installs at configure and build time and parallel
rem instances deadlock on .vcpkg-root; (2) pin VS 2019 BuildTools - this
rem repo's vcpkg wedges probing a VS 18 (Insiders) install. Manifest
rem mode refuses `vcpkg remove` of manifest deps: to repair a corrupted
rem store, delete build-msvc/vcpkg_installed and reinstall.
set "VCPKG_VISUAL_STUDIO_PATH=C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools"
set "VCPKG_ROOT=C:\Users\hyper\workspace\bobfilez\vcpkg"
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d C:\Users\hyper\workspace\bobfilez
vcpkg\vcpkg.exe install --triplet x64-windows --x-wait-for-lock --x-manifest-root=C:\Users\hyper\workspace\bobfilez --x-install-root=C:\Users\hyper\workspace\bobfilez\build-msvc\vcpkg_installed
