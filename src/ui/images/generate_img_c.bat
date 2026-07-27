@echo off
pushd "%~dp0"

python update_images.py clean
if errorlevel 1 goto error

python ..\..\..\third\lvgl\scripts\LVGLImage.py --cf RGB565 --ofmt C --output . .\resource\RGB565
if errorlevel 1 goto error

python ..\..\..\third\lvgl\scripts\LVGLImage.py --cf RGB565A8 --ofmt C --output . .\resource\RBG565A8
if errorlevel 1 goto error

python update_images.py externalize
if errorlevel 1 goto error

python update_images.py declare
if errorlevel 1 goto error

..\..\..\tools\AStyle.exe -A3nrUpHcQ --lineend=linux .\*.c .\*.h
set "exitCode=%errorlevel%"
popd
exit /b %exitCode%

:error
set "exitCode=%errorlevel%"
popd
exit /b %exitCode%
