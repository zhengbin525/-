#!/usr/bin/env powershell

# ============================================================================
# GPU硬件加速远程控制系统 - PowerShell编译脚本
# ============================================================================

param(
    [ValidateSet('Release', 'Debug', 'Both')]
    [string]$Configuration = 'Release',
    
    [ValidateSet('x64', 'Win32')]
    [string]$Platform = 'x64'
)

# 配置
$ProjectRoot = 'd:\远程控制'
$BeiKongDuanDir = Join-Path $ProjectRoot 'beikongduan'
$KongZhiDuanDir = Join-Path $ProjectRoot 'kongzhiduan'
$MSBuildPath = 'C:\Program Files\Microsoft Visual Studio\18\Insiders\MSBuild\Current\Bin\MSBuild.exe'

# 颜色定义
$SuccessColor = 'Green'
$ErrorColor = 'Red'
$WarningColor = 'Yellow'
$InfoColor = 'Cyan'

function Write-Header {
    param([string]$Message)
    Write-Host "============================================================================" -ForegroundColor $InfoColor
    Write-Host $Message -ForegroundColor $InfoColor
    Write-Host "============================================================================" -ForegroundColor $InfoColor
    Write-Host ""
}

function Write-Success {
    param([string]$Message)
    Write-Host "[✓] $Message" -ForegroundColor $SuccessColor
}

function Write-Error {
    param([string]$Message)
    Write-Host "[✗] $Message" -ForegroundColor $ErrorColor
}

function Write-Warning {
    param([string]$Message)
    Write-Host "[!] $Message" -ForegroundColor $WarningColor
}

function Write-Info {
    param([string]$Message)
    Write-Host "[*] $Message" -ForegroundColor $InfoColor
}

function Build-Project {
    param(
        [string]$ProjectPath,
        [string]$ProjectName,
        [string]$Configuration,
        [string]$Platform
    )
    
    Write-Host ""
    Write-Header "$ProjectName 编译中..."
    Write-Info "项目路径: $ProjectPath"
    Write-Info "配置: $Configuration"
    Write-Info "平台: $Platform"
    Write-Info "开始编译..."
    Write-Host ""
    
    Push-Location $ProjectPath
    
    try {
        & $MSBuildPath "${ProjectName}.sln" `
            "/p:Configuration=$Configuration" `
            "/p:Platform=$Platform" `
            "/v:minimal"
        
        if ($LASTEXITCODE -eq 0) {
            Write-Success "$ProjectName 编译成功"
            
            # 检查输出文件
            $ExeName = "${ProjectName}.exe"
            $OutputPath = Join-Path $ProjectPath "x64\$Configuration\$ExeName"
            
            if (Test-Path $OutputPath) {
                $FileSize = (Get-Item $OutputPath).Length / 1MB
                Write-Info "输出文件: $OutputPath"
                Write-Info "文件大小: {0:F2} MB" -f $FileSize
            }
            
            return $true
        } else {
            Write-Error "$ProjectName 编译失败 (错误代码: $LASTEXITCODE)"
            return $false
        }
    } catch {
        Write-Error "编译异常: $_"
        return $false
    } finally {
        Pop-Location
    }
}

# 主程序
function Main {
    # 检查MSBuild
    if (-not (Test-Path $MSBuildPath)) {
        Write-Error "MSBuild 不存在: $MSBuildPath"
        Write-Warning "请确保已安装 Visual Studio 2022 或更高版本"
        exit 1
    }
    
    Write-Header "GPU硬件加速远程控制系统 编译脚本"
    Write-Info "MSBuild 路径: $MSBuildPath"
    Write-Info "项目根目录: $ProjectRoot"
    Write-Host ""
    
    $Configs = @()
    if ($Configuration -eq 'Release' -or $Configuration -eq 'Both') {
        $Configs += 'Release'
    }
    if ($Configuration -eq 'Debug' -or $Configuration -eq 'Both') {
        $Configs += 'Debug'
    }
    
    $Results = @{
        'beikongduan' = @{}
        'kongzhiduan' = @{}
    }
    
    # 编译每个项目和配置
    foreach ($Config in $Configs) {
        $BeiResult = Build-Project -ProjectPath $BeiKongDuanDir -ProjectName 'beikongduan' -Configuration $Config -Platform $Platform
        $Results['beikongduan'][$Config] = $BeiResult
        
        $KongResult = Build-Project -ProjectPath $KongZhiDuanDir -ProjectName 'kongzhiduan' -Configuration $Config -Platform $Platform
        $Results['kongzhiduan'][$Config] = $KongResult
    }
    
    # 显示编译结果总结
    Write-Header "编译完成总结"
    
    $AllSuccess = $true
    foreach ($Config in $Configs) {
        Write-Host "配置: $Config | 平台: $Platform" -ForegroundColor $InfoColor
        
        if ($Results['beikongduan'][$Config]) {
            Write-Success "beikongduan 编译成功"
        } else {
            Write-Error "beikongduan 编译失败"
            $AllSuccess = $false
        }
        
        if ($Results['kongzhiduan'][$Config]) {
            Write-Success "kongzhiduan 编译成功"
        } else {
            Write-Error "kongzhiduan 编译失败"
            $AllSuccess = $false
        }
        Write-Host ""
    }
    
    # 最终结果
    if ($AllSuccess) {
        Write-Success "所有项目编译成功！"
        Write-Info "可执行文件位置:"
        Write-Host "  被控制端: $BeiKongDuanDir\x64\$($Configs[-1])\beikongduan.exe"
        Write-Host "  控制端:   $KongZhiDuanDir\x64\$($Configs[-1])\kongzhiduan.exe"
        exit 0
    } else {
        Write-Error "部分项目编译失败，请检查日志"
        exit 1
    }
}

# 执行主程序
Main
