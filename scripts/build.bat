@echo off
rem Incremental build of ledsimtool (and the unit tests).
rem Usage: scripts\build.bat [make targets...]   default: all test
setlocal
set "PATH=C:\msys64\ucrt64\bin;C:\msys64\usr\bin;%PATH%"
cd /d "%~dp0.."
if "%~1"=="" (
    mingw32-make -j%NUMBER_OF_PROCESSORS% all test
) else (
    mingw32-make -j%NUMBER_OF_PROCESSORS% %*
)
exit /b %ERRORLEVEL%
