@echo off
setlocal
cd /d "%~dp0"
set "PYTHONPATH=%~dp0;%~dp0vendor;%PYTHONPATH%"
rem Keep stderr test output (Chinese docstrings) UTF-8 when redirected to a log file.
set "PYTHONIOENCODING=utf-8"
set "PY="
py -3 -c "import tkinter, serial" >nul 2>nul && set "PY=py -3"
if not defined PY (
    python -c "import tkinter, serial" >nul 2>nul && set "PY=python"
)
if not defined PY (
    echo [!] Python 3 + Tkinter + pyserial not found.
    exit /b 1
)
%PY% "%~dp0tests\run_tests.py" %*
exit /b %ERRORLEVEL%
