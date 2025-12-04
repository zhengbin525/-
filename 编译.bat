@echo off
REM ============================================================================
REM GPU硬件加速远程控制系统 - 编译脚本
REM ============================================================================

setlocal enabledelayedexpansion

echo.
echo ============================================================================
echo GPU硬件加速远程控制系统 编译脚本
echo ============================================================================
echo.

REM 定义路径
set "PROJECT_ROOT=d:\远程控制"
set "BEIKONGDUAN_DIR=%PROJECT_ROOT%\beikongduan"
set "KONGZHIDUAN_DIR=%PROJECT_ROOT%\kongzhiduan"
set "MSBUILD=C:\Program Files\Microsoft Visual Studio\18\Insiders\MSBuild\Current\Bin\MSBuild.exe"

REM 检查MSBuild是否存在
if not exist "%MSBUILD%" (
    echo [ERROR] MSBuild not found at: %MSBUILD%
    echo Please ensure Visual Studio 2022+ is installed
    exit /b 1
)

echo [INFO] Found MSBuild: %MSBUILD%
echo [INFO] Project Root: %PROJECT_ROOT%
echo.

REM 选择编译配置
echo 请选择编译配置:
echo 1. Release x64 (推荐生产环境)
echo 2. Debug x64 (调试用)
echo 3. 两者都编译
set /p choice=请输入选择 (1-3): 

REM 编译beikongduan
echo.
echo ============================================================================
echo [STEP 1] 编译 beikongduan (被控制端 - 屏幕捕获/编码)
echo ============================================================================
echo.

if "%choice%"=="1" goto build_bei_release
if "%choice%"=="2" goto build_bei_debug
if "%choice%"=="3" goto build_bei_both
goto build_bei_release

:build_bei_both
echo [BUILD] Release x64...
cd /d "%BEIKONGDUAN_DIR%"
"%MSBUILD%" beikongduan.sln /p:Configuration=Release /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Release x64 build failed
    exit /b 1
)
echo [SUCCESS] Release x64 build completed
echo.

echo [BUILD] Debug x64...
cd /d "%BEIKONGDUAN_DIR%"
"%MSBUILD%" beikongduan.sln /p:Configuration=Debug /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Debug x64 build failed
    exit /b 1
)
echo [SUCCESS] Debug x64 build completed
echo.
goto build_kong

:build_bei_release
echo [BUILD] Release x64...
cd /d "%BEIKONGDUAN_DIR%"
"%MSBUILD%" beikongduan.sln /p:Configuration=Release /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Release x64 build failed
    exit /b 1
)
echo [SUCCESS] Release x64 build completed
echo.
goto build_kong

:build_bei_debug
echo [BUILD] Debug x64...
cd /d "%BEIKONGDUAN_DIR%"
"%MSBUILD%" beikongduan.sln /p:Configuration=Debug /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Debug x64 build failed
    exit /b 1
)
echo [SUCCESS] Debug x64 build completed
echo.

REM 编译kongzhiduan
:build_kong
echo ============================================================================
echo [STEP 2] 编译 kongzhiduan (控制端 - 接收/解码)
echo ============================================================================
echo.

if "%choice%"=="1" goto build_kong_release
if "%choice%"=="2" goto build_kong_debug
if "%choice%"=="3" goto build_kong_both
goto build_kong_release

:build_kong_both
echo [BUILD] Release x64...
cd /d "%KONGZHIDUAN_DIR%"
"%MSBUILD%" kongzhiduan.sln /p:Configuration=Release /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Release x64 build failed
    exit /b 1
)
echo [SUCCESS] Release x64 build completed
echo.

echo [BUILD] Debug x64...
cd /d "%KONGZHIDUAN_DIR%"
"%MSBUILD%" kongzhiduan.sln /p:Configuration=Debug /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Debug x64 build failed
    exit /b 1
)
echo [SUCCESS] Debug x64 build completed
echo.
goto summary

:build_kong_release
echo [BUILD] Release x64...
cd /d "%KONGZHIDUAN_DIR%"
"%MSBUILD%" kongzhiduan.sln /p:Configuration=Release /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Release x64 build failed
    exit /b 1
)
echo [SUCCESS] Release x64 build completed
echo.
goto summary

:build_kong_debug
echo [BUILD] Debug x64...
cd /d "%KONGZHIDUAN_DIR%"
"%MSBUILD%" kongzhiduan.sln /p:Configuration=Debug /p:Platform=x64
if errorlevel 1 (
    echo [ERROR] Debug x64 build failed
    exit /b 1
)
echo [SUCCESS] Debug x64 build completed
echo.

REM 显示编译结果总结
:summary
echo ============================================================================
echo 编译完成总结
echo ============================================================================
echo.

if "%choice%"=="1" (
    if exist "%BEIKONGDUAN_DIR%\x64\Release\beikongduan.exe" (
        echo [✓] beikongduan.exe (Release x64) 编译成功
        for %%F in ("%BEIKONGDUAN_DIR%\x64\Release\beikongduan.exe") do (
            echo    位置: %%F
            echo    大小: %%~zF 字节
        )
    ) else (
        echo [✗] beikongduan.exe (Release x64) 编译失败
    )
    echo.
    if exist "%KONGZHIDUAN_DIR%\x64\Release\kongzhiduan.exe" (
        echo [✓] kongzhiduan.exe (Release x64) 编译成功
        for %%F in ("%KONGZHIDUAN_DIR%\x64\Release\kongzhiduan.exe") do (
            echo    位置: %%F
            echo    大小: %%~zF 字节
        )
    ) else (
        echo [✗] kongzhiduan.exe (Release x64) 编译失败
    )
)

if "%choice%"=="2" (
    if exist "%BEIKONGDUAN_DIR%\x64\Debug\beikongduan.exe" (
        echo [✓] beikongduan.exe (Debug x64) 编译成功
        for %%F in ("%BEIKONGDUAN_DIR%\x64\Debug\beikongduan.exe") do (
            echo    位置: %%F
            echo    大小: %%~zF 字节
        )
    ) else (
        echo [✗] beikongduan.exe (Debug x64) 编译失败
    )
    echo.
    if exist "%KONGZHIDUAN_DIR%\x64\Debug\kongzhiduan.exe" (
        echo [✓] kongzhiduan.exe (Debug x64) 编译成功
        for %%F in ("%KONGZHIDUAN_DIR%\x64\Debug\kongzhiduan.exe") do (
            echo    位置: %%F
            echo    大小: %%~zF 字节
        )
    ) else (
        echo [✗] kongzhiduan.exe (Debug x64) 编译失败
    )
)

if "%choice%"=="3" (
    if exist "%BEIKONGDUAN_DIR%\x64\Release\beikongduan.exe" (
        echo [✓] beikongduan.exe (Release x64) 编译成功
    ) else (
        echo [✗] beikongduan.exe (Release x64) 编译失败
    )
    if exist "%BEIKONGDUAN_DIR%\x64\Debug\beikongduan.exe" (
        echo [✓] beikongduan.exe (Debug x64) 编译成功
    ) else (
        echo [✗] beikongduan.exe (Debug x64) 编译失败
    )
    echo.
    if exist "%KONGZHIDUAN_DIR%\x64\Release\kongzhiduan.exe" (
        echo [✓] kongzhiduan.exe (Release x64) 编译成功
    ) else (
        echo [✗] kongzhiduan.exe (Release x64) 编译失败
    )
    if exist "%KONGZHIDUAN_DIR%\x64\Debug\kongzhiduan.exe" (
        echo [✓] kongzhiduan.exe (Debug x64) 编译成功
    ) else (
        echo [✗] kongzhiduan.exe (Debug x64) 编译失败
    )
)

echo.
echo ============================================================================
echo 编译日志可查看: BUILD_SUCCESS_REPORT.md
echo 下一步: 运行可执行文件或参考 GPU_HARDWARE_QUICK_START.md 进行集成
echo ============================================================================
echo.

endlocal
exit /b 0
