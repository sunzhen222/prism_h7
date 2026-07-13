@echo off
setlocal EnableExtensions

set "SCRIPT_DIR=%~dp0"
set "SCRIPT_DIR=%SCRIPT_DIR:~0,-1%"
set "BUILD_FOLDER=%SCRIPT_DIR%\build"
set "BUILD_TYPE=Debug"
set "BUILD_REBUILD=false"

for %%i in (%*) do (
    if /I "%%~i"=="rebuild" set "BUILD_REBUILD=true"
    if /I "%%~i"=="Debug" set "BUILD_TYPE=Debug"
    if /I "%%~i"=="Release" set "BUILD_TYPE=Release"
    if /I "%%~i"=="RelWithDebInfo" set "BUILD_TYPE=RelWithDebInfo"
    if /I "%%~i"=="MinSizeRel" set "BUILD_TYPE=MinSizeRel"
)

if "%BUILD_REBUILD%"=="true" (
    if exist "%BUILD_FOLDER%" rd /s /q "%BUILD_FOLDER%"
)

if not exist "%BUILD_FOLDER%" mkdir "%BUILD_FOLDER%"

cmake -S "%SCRIPT_DIR%" -B "%BUILD_FOLDER%" -G "Ninja" -DCMAKE_BUILD_TYPE=%BUILD_TYPE%
if errorlevel 1 goto :error

cmake --build "%BUILD_FOLDER%"
if errorlevel 1 goto :error

echo Build completed: %BUILD_FOLDER%\prism_h7.elf
endlocal
exit /b 0

:error
set "EXIT_CODE=%errorlevel%"
echo Build failed with exit code %EXIT_CODE%.
endlocal & exit /b %EXIT_CODE%
