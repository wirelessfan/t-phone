@echo off
setlocal
python "%~dp0tools\build_mod.py" %*
exit /b %errorlevel%
