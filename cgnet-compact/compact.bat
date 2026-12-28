@echo off
chcp 65001 >nul
set "PY="
py -3 -c "import sys;sys.exit(sys.version_info<(3,8))" >nul 2>nul && set "PY=py -3"
if not defined PY python -c "import sys;sys.exit(sys.version_info<(3,8))" >nul 2>nul && set "PY=python"
if not defined PY goto nopython
if "%~1"=="" goto nomap
%PY% -X utf8 "%~dp0cgnet_compact.py" %*
goto end
:nopython
echo Нужен Python 3.8 или новее: https://www.python.org/downloads/
goto end
:nomap
echo Перетащите файл карты .cgnet на значок этого файла.
:end
echo.
pause
