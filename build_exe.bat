@echo off
rem Builds "dist\V-LD3 Radar.exe" from vld3_app.py (needs Python 3.9 or newer, installed and on PATH).
cd /d "%~dp0"
set PY=python
where py >nul 2>nul && set PY=py

echo Installing the build tools...
%PY% -m pip install --upgrade pyinstaller pyserial customtkinter esptool pillow
if errorlevel 1 (
  echo.
  echo Could not install the packages. Is Python installed and on PATH?
  pause
  exit /b 1
)

if not exist icon.ico (
  echo.
  echo Creating icon.ico...
  %PY% make_icon.py
)
if not exist icon.ico (
  echo Could not create icon.ico.
  pause
  exit /b 1
)

echo.
echo Building the exe. This takes a minute or two...
%PY% -m PyInstaller --noconfirm --clean --onefile --windowed --icon icon.ico --add-data "icon.ico;." --name "V-LD3 Radar" --collect-all customtkinter --collect-all esptool vld3_app.py
if errorlevel 1 (
  echo.
  echo The build failed. See the messages above.
  pause
  exit /b 1
)

echo.
echo Done: %~dp0dist\V-LD3 Radar.exe
pause
