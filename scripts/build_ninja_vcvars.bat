@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d C:\Users\hyper\workspace\bobfilez\build-msvc
rem Priority throttling is applied by the caller (PowerShell sets
rem BelowNormal on this process), not via `start` here — `start`
rem detached ninja's output and masked its exit code.
ninja fo_core fo_cli fo_tests fo_c_api_smoke fo_autonomous_dev_protocol_test fo_benchmarks
