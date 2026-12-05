@echo off
rem Clean build: remove build\ and rebuild everything.
setlocal
set "PATH=C:\msys64\ucrt64\bin;C:\msys64\usr\bin;%PATH%"
cd /d "%~dp0.."
mingw32-make clean || exit /b 1
call "%~dp0build.bat" %*
exit /b %ERRORLEVEL%
