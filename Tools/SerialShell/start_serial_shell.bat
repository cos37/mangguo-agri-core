@echo off
setlocal
cd /d "%~dp0"
rem Prefer the bundled pure-Python pyserial in vendor\serial (no global install needed).
set "PYTHONPATH=%~dp0vendor;%PYTHONPATH%"
rem UTF-8 for redirected console output/logs (Tk UI itself is Unicode).
set "PYTHONIOENCODING=utf-8"

set "PY="
py -3 -c "import tkinter, serial" >nul 2>nul && set "PY=py -3"
if not defined PY (
    python -c "import tkinter, serial" >nul 2>nul && set "PY=python"
)
if not defined PY (
    echo.
    echo [!] Python 3 + Tkinter + pyserial was not found.
    echo     1^) Install Python 3 from python.org ^(Tkinter is included^) and enable "Add to PATH".
    echo     2^) If only pyserial is missing, run:
    echo        py -3 -m pip install --target "%~dp0vendor" pyserial
    echo.
    if /i not "%~1"=="--smoke-test" pause
    exit /b 1
)

%PY% "%~dp0serial_shell.py" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" if "%~1"=="" pause
exit /b %RC%
