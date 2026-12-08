@echo off
set "GAME_EXE=PathOfNeo"
cd /d "%~dp0"
set "OUT=out\build\release"
if not exist "%OUT%\%GAME_EXE%.exe" call build.bat || exit /b 1
rem the configure step writes where the SDK is
if not exist "%OUT%\sdk_dir.txt" cmake --preset release >nul || exit /b 1
if not exist "%OUT%\sdk_dir.txt" echo %OUT%\sdk_dir.txt was not written, update the SDK. && exit /b 1
set /p SDK=<out\build\release\sdk_dir.txt
rem the release file says the system and processor (and the version, given as release.bat 1.2.0): launchers pick it by those
set "ZIP=%GAME_EXE%-Windows-x64.zip"
if not "%~1"=="" set "ZIP=%GAME_EXE%-v%~1-Windows-x64.zip"
del /q "%ZIP%" 2>nul
rem an empty assets folder beside the exe, where the game (files or .iso) goes
rd /s /q "%OUT%\release" 2>nul
mkdir "%OUT%\release\assets"
rem recomplauncher.json at the top of the zip, beside the exe: RecompLauncher reads it from the release only
7z a "%ZIP%" ".\%OUT%\%GAME_EXE%.exe" ".\%OUT%\release\assets" .\recomplauncher.json .\README.md "%SDK%\THIRD_PARTY.txt"
