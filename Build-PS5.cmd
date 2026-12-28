@echo off
rem Build the SMM2 PS5 title on Windows, without Docker or WSL2 (recomp\ps5\windows\build.py). Build-PS5.cmd --help
setlocal
set "SMM2_PY=%~dp0builder\python\python.exe"
if defined SMM2_BUILDER set "SMM2_PY=%SMM2_BUILDER%\python\python.exe"
if not exist "%SMM2_PY%" (
    echo ERRO: Python nao encontrado em "%SMM2_PY%". A pasta builder deve ficar ao lado deste arquivo.
    exit /b 2
)
"%SMM2_PY%" -X utf8 -B "%~dp0recomp\ps5\windows\build.py" %*
exit /b %ERRORLEVEL%
