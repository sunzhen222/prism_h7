@echo off
setlocal EnableDelayedExpansion

SET SCRIPT_DIR=%~dp0
SET SCRIPT_DIR=%SCRIPT_DIR:~0,-1%
SET build_simulator=false
SET build_rebuild=false
SET build_copy=false
SET build_flash=false
SET build_font_test=false
SET build_full=false
SET build_demo=false
SET target_min_bytes=7680000
SET target_max_bytes=8192000


for %%i in (%*) do (
    if /I "%%i"=="simulator" (
        set build_simulator=true
    )
    if /I "%%i"=="rebuild" (
        set build_rebuild=true
    )
    if /I "%%i"=="copy" (
        set build_copy=true
    )
    if /I "%%i"=="flash" (
        set build_flash=true
    )
    if /I "%%i"=="fonttest" (
        set build_font_test=true
    )
    if /I "%%i"=="full" (
        set build_full=true
    )
    if /I "%%i"=="demo" (
        set build_demo=true
    )
)

SET DEMO_ARGS=-DPRISM_LV_DEMO=OFF
if "%build_demo%"=="true" (
    SET DEMO_ARGS=-DPRISM_LV_DEMO=ON
)

if "%build_simulator%"=="true" (
    SET BUILD_FOLDER=%SCRIPT_DIR%\simulator_build
) else (
    SET BUILD_FOLDER=%SCRIPT_DIR%\build
)

if "%build_simulator%"=="true" (
    taskkill /F /IM prism_h7.exe >nul 2>&1
)

if "%build_rebuild%"=="true" (
    rd /s /q %BUILD_FOLDER%
)

if not exist %BUILD_FOLDER% (
    mkdir %BUILD_FOLDER%
)

touch "%SCRIPT_DIR%\src\core\software_version.c"

pushd %BUILD_FOLDER%

del /q prism_h7.elf >nul 2>&1
del /q prism_h7.bin >nul 2>&1
del /q prism_h7.hex >nul 2>&1
del /q update.bin >nul 2>&1
del /q firmware.ota >nul 2>&1
del /q font.ota >nul 2>&1
del /q font.bin >nul 2>&1
del /q images.ota >nul 2>&1
del /q images.bin >nul 2>&1
del /q sounds.ota >nul 2>&1
del /q sounds.bin >nul 2>&1
del /q prism_h7.exe >nul 2>&1

if "%build_simulator%"=="true" (
    cmake .. -G "Ninja" -DCMAKE_BUILD_TYPE=simulator %DEMO_ARGS%
    if errorlevel 1 (
        popd
        endlocal
        exit /b 1
    )
    cmake --build .
    if errorlevel 1 (
        popd
        endlocal
        exit /b 1
    )
    python "%SCRIPT_DIR%\tools\font\generate_font.py" "%SCRIPT_DIR%\src\ui\fonts\SourceHanSansSC-Normal.otf" "font.bin"
    if errorlevel 1 (
        popd
        endlocal
        exit /b 1
    )
    if exist prism_h7.exe (
        if "%build_font_test%"=="true" (
            start "" prism_h7.exe --music-font-test
        ) else (
            start "" prism_h7.exe
        )
    )
    popd
    endlocal
    exit /b 0
)

python "%SCRIPT_DIR%\tools\sounds\generate_sounds.py" "%SCRIPT_DIR%\resource\sounds" "%SCRIPT_DIR%\src\application\sounds.h" "sounds.bin"
if errorlevel 1 (
    popd
    endlocal
    exit /b 1
)

cmake .. -G "Ninja" %DEMO_ARGS%
if errorlevel 1 (
    popd
    endlocal
    exit /b 1
)
cmake --build .
if errorlevel 1 (
    popd
    endlocal
    exit /b 1
)
if exist prism_h7.bin (
    copy /Y /B "%SCRIPT_DIR%\tools\ota_file_maker\key.json" "key.json"
    if errorlevel 1 (
        popd
        endlocal
        exit /b 1
    )
    "%SCRIPT_DIR%\tools\ota_file_maker\OTA_File_Maker_Console.exe" mcu prism_h7.bin firmware.ota 0x08020000 aes
    if errorlevel 1 (
        popd
        endlocal
        exit /b 1
    )
    if "%build_full%"=="true" (
        python "%SCRIPT_DIR%\tools\font\generate_font.py" "%SCRIPT_DIR%\src\ui\fonts\SourceHanSansSC-Normal.otf" "font.bin"
        if errorlevel 1 (
            popd
            endlocal
            exit /b 1
        )
        "%SCRIPT_DIR%\tools\ota_file_maker\OTA_File_Maker_Console.exe" mcu font.bin font.ota 0x90000000 aes
        if errorlevel 1 (
            popd
            endlocal
            exit /b 1
        )
        python "%SCRIPT_DIR%\src\ui\images\update_images.py" pack "images.bin"
        if errorlevel 1 (
            popd
            endlocal
            exit /b 1
        )
        "%SCRIPT_DIR%\tools\ota_file_maker\OTA_File_Maker_Console.exe" mcu images.bin images.ota 0x90400000 aes
        if errorlevel 1 (
            popd
            endlocal
            exit /b 1
        )
        "%SCRIPT_DIR%\tools\ota_file_maker\OTA_File_Maker_Console.exe" mcu sounds.bin sounds.ota 0x90700000 aes
        if errorlevel 1 (
            popd
            endlocal
            exit /b 1
        )
        copy /B /Y "firmware.ota"+"font.ota"+"images.ota"+"sounds.ota" "update.bin"
        if errorlevel 1 (
            popd
            endlocal
            exit /b 1
        )
    ) else (
        copy /B /Y "firmware.ota" "update.bin"
        if errorlevel 1 (
            popd
            endlocal
            exit /b 1
        )
    )
    if "%build_copy%"=="true" (
        set target_drive=
        for /f "usebackq delims=" %%d in (`powershell -NoProfile -Command "$min=%target_min_bytes%;$max=%target_max_bytes%;Get-CimInstance Win32_LogicalDisk | Where-Object { $_.DriveType -in 2,3 -and $_.Size -ge $min -and $_.Size -le $max } | Select-Object -ExpandProperty DeviceID -First 1"`) do set target_drive=%%d
        if defined target_drive (
            echo Copy update.bin to !target_drive!\update.bin
            copy /b "update.bin" "!target_drive!\update.bin"
        ) else (
            echo [WARN] No drive found in !target_min_bytes!~!target_max_bytes! bytes. Skip copy.
        )
    )
)

if exist prism_h7.hex (
    if "%build_flash%"=="true" (
        JLink -CommanderScript "../program.jlink"
    )
)

popd
endlocal
