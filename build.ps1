#Requires -Version 5.1
[CmdletBinding()]
param(
    [switch]$Download,
    [string]$Dependencies = "$PSScriptRoot\.deps",
    [string]$DevCmd,
    [string]$QtRoot = $env:QT_ROOT,
    [string]$MpvRoot = $env:MPV_ROOT,
    [string]$BuildDir = "$PSScriptRoot\build",
    [string]$DistDir = "$PSScriptRoot\dist",
    [string]$CrtDir,
    [string]$VulkanDll = "$env:SystemRoot\System32\vulkan-1.dll",
    [ValidateRange(1,64)][int]$Jobs = 8,
    [switch]$Test,
    [switch]$NoPackage,
    [switch]$NoZip,
    [switch]$Spike
)
$ErrorActionPreference = 'Stop'
if (![Environment]::Is64BitProcess) { throw 'Run this script with x64 PowerShell.' }
if ($Test -and $Spike) { throw 'Use a separate build directory for the render probe.' }

function Expand-BuildPath([string]$Path) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
}
$Dependencies = Expand-BuildPath $Dependencies
$BuildDir = Expand-BuildPath $BuildDir
if (!$QtRoot) { $QtRoot = "$Dependencies\qt" }
if (!$MpvRoot) { $MpvRoot = "$Dependencies\mpv" }
$QtRoot = Expand-BuildPath $QtRoot
$MpvRoot = Expand-BuildPath $MpvRoot

function Invoke-BuildTool([string]$Program,[string[]]$Options) {
    & $Program @Options
    if ($LASTEXITCODE) { throw "$Program exited with code $LASTEXITCODE." }
}

function Import-BuildTools {
    if (!$DevCmd -and $env:VSCMD_ARG_TGT_ARCH -eq 'x64' -and (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
        return
    }
    $entry = $DevCmd
    if (!$entry) {
        $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
        if (Test-Path -LiteralPath $vswhere) {
            $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
            if ($vs) { $entry = Join-Path $vs 'Common7\Tools\VsDevCmd.bat' }
        }
    }
    if (!$entry) { throw 'Install VS 2022 C++ x64 Build Tools and a Windows SDK, or supply -DevCmd.' }
    $env:CARMENTA_BUILD_DEV = (Get-Item -LiteralPath $entry).FullName
    $options = switch ([IO.Path]::GetFileName($entry)) {
        'VsDevCmd.bat' { '-arch=x64 -host_arch=x64 -no_logo' }
        'vcvarsall.bat' { 'x64' }
        default { '' }
    }
    $cmdLine = 'call "%CARMENTA_BUILD_DEV%" ' + $options + ' >nul && set'
    $settings = & $env:ComSpec /d /c $cmdLine
    if ($LASTEXITCODE) { throw "Could not initialize: $entry" }
    foreach ($item in $settings) {
        if ($item -match '^([^=]+)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1],$Matches[2],'Process')
        }
    }
}

# Only the development bootstrapper has network access. Do not extract or execute
# a download before its SHA-256 matches. Use .part files to keep failed attempts separate.
function Get-BuildAsset([string]$Name,[string]$Hash,[string[]]$Urls) {
    $cache = "$Dependencies\archives"
    $file = Join-Path $cache $Name
    if (Test-Path -LiteralPath $file) {
        if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -eq $Hash) { return $file }
        throw "SHA-256 mismatch in local cache: $file"
    }
    if (!$Download) { throw "Missing $file. Specify local dependencies or opt in with -Download." }
    [void][IO.Directory]::CreateDirectory($cache)
    $part = "$file.$([guid]::NewGuid().ToString('N')).part"
    try {
        foreach ($url in $Urls) {
            Write-Host "Fetching $Name from $([uri]::new($url).Host)"
            & curl.exe --fail --silent --show-error --location --retry 2 --connect-timeout 20 --max-time 900 --proto '=https' --proto-redir '=https' --output $part $url
            if (!$LASTEXITCODE -and (Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash -eq $Hash) {
                [IO.File]::Move($part,$file)
                return $file
            }
            Write-Warning "Transfer or SHA-256 check failed: $Name"
        }
        throw "Could not retrieve a verified copy of $Name."
    } finally {
        if ([IO.File]::Exists($part)) { [IO.File]::Delete($part) }
    }
}

function Install-BuildArchive([string]$Location,[string[]]$Archives,[string]$SevenZip) {
    if (Test-Path -LiteralPath $Location) { throw "Will not replace an incomplete SDK. Select a fresh path: $Location" }
    $temp = "$Location.$([guid]::NewGuid().ToString('N')).extract"
    [void][IO.Directory]::CreateDirectory($temp)
    foreach ($archive in $Archives) {
        if ($SevenZip) { Invoke-BuildTool $SevenZip @('x','-y','-bso0','-bsp0',"-o$temp",$archive) }
        else {
            Add-Type -AssemblyName System.IO.Compression.FileSystem
            [IO.Compression.ZipFile]::ExtractToDirectory($archive,$temp)
        }
    }
    [IO.Directory]::Move($temp,$Location)
}

function Initialize-BuildDependencies {
    $needQt = !(Test-Path -LiteralPath "$QtRoot\lib\cmake\Qt6Quick\Qt6QuickConfig.cmake")
    $needMpv = !(Test-Path -LiteralPath "$MpvRoot\include\mpv\client.h")
    if ($needQt -or $needMpv) {
        $seven = Get-BuildAsset '7zr.exe' '256FECA8E274E5DA655E2A284FABAFD9F554365EB164862089DACD4E8276D282' @(
            'https://github.com/ip7z/7zip/releases/download/26.04/7zr.exe',
            'https://www.7-zip.org/a/7zr.exe')
    }
    if ($needQt) {
        $prefix = 'online/qtsdkrepository/windows_x86/desktop/qt6_683/qt6_683/qt.qt6.683.win64_msvc2022_64/6.8.3-0-202503201308'
        $suffix = '-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'
        $archives = foreach ($module in 'qtbase','qtdeclarative') {
            $path = $prefix + $module + $suffix
            $hash = if ($module -eq 'qtbase') { '41688269FAC0565DB956C66D9EECAE777D16197E0C02CD81B88640C1F5D73D3F' }
                else { 'C2F9F481BF6E8FB004530F20B820FBC77D4EE6DCCA24D1EA1D1863D99C5DABF1' }
            Get-BuildAsset "$module.7z" $hash @("https://download.qt.io/$path",
                "https://mirrors.tuna.tsinghua.edu.cn/qt/$path","https://mirrors.ustc.edu.cn/qtproject/$path")
        }
        Install-BuildArchive $QtRoot $archives $seven
        [IO.File]::WriteAllLines("$QtRoot\bin\qt.conf",@('[Paths]','Prefix=..'),[Text.Encoding]::ASCII)
    }
    if ($needMpv) {
        $archive = Get-BuildAsset 'mpv.7z' '9F7CB0C52E4E1297AA5AB2E33FE59273B81646A8D93B9361042D8D4C875D3AF5' @(
            'https://github.com/shinchiro/mpv-winbuild-cmake/releases/download/20261210/mpv-dev-x86_64-20261210-git-afd386480c.7z')
        Install-BuildArchive $MpvRoot @($archive) $seven
    }
    # PyPI Windows wheels are ordinary ZIPs. The native binaries need no Python.
    $cmakeFolder = "$Dependencies\cmake-3.31.6"
    $ninjaFolder = "$Dependencies\ninja-1.11.1.4"
    $env:PATH = "$cmakeFolder\cmake\data\bin;$ninjaFolder\ninja-1.11.1.4.data\scripts;$Dependencies\deps\cmake\data\bin;$Dependencies\deps\bin;$env:PATH"
    if (!(Get-Command cmake.exe -ErrorAction SilentlyContinue)) {
        $archive = Get-BuildAsset 'cmake-3.31.6.whl' 'BBAED969CEF3C427F4F17591FEB28DB4AE595E3A4BBD45CB35522CEE14DF6A32' @(
            'https://files.pythonhosted.org/packages/18/58/909d6d99acb4e0886d0f660cf4e0fb26f586590e370b2e4ce7a10d06b145/cmake-3.31.6-py3-none-win_amd64.whl')
        Install-BuildArchive $cmakeFolder @($archive) ''
    }
    if (!(Get-Command ninja.exe -ErrorAction SilentlyContinue)) {
        $archive = Get-BuildAsset 'ninja-1.11.1.4.whl' '4617B3C12FF64B611A7D93FD9E378275512BB36EFF8BABFF7C83F5116B4F8D66' @(
            'https://files.pythonhosted.org/packages/5b/10/9b8fe9ac004847490cc7b54896124c01ce2d87d95dc60aabd0b8591addff/ninja-1.11.1.4-py3-none-win_amd64.whl')
        Install-BuildArchive $ninjaFolder @($archive) ''
    }
}

$previous = [Environment]::GetEnvironmentVariables('Process')
try {
    Import-BuildTools
    foreach ($tool in 'cl.exe','lib.exe','link.exe','rc.exe','mt.exe') {
        if (!(Get-Command $tool -ErrorAction SilentlyContinue)) { throw "Missing build tool: $tool" }
    }
    Initialize-BuildDependencies
    $env:PATH = "$QtRoot\bin;$MpvRoot;$env:PATH"
    $env:QML_IMPORT_PATH = "$QtRoot\qml"
    $env:QT_PLUGIN_PATH = "$QtRoot\plugins"
    $probe = if ($Spike) { 'ON' } else { 'OFF' }
    Invoke-BuildTool cmake.exe @('-S',$PSScriptRoot,'-B',$BuildDir,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',
        "-DCMAKE_PREFIX_PATH=$QtRoot","-DQt6_DIR=$QtRoot\lib\cmake\Qt6","-DMPV_ROOT=$MpvRoot","-DCARMENTA_SPIKE=$probe")
    $buildOptions = @('--build',$BuildDir,'--parallel',"$Jobs")
    if ($Spike) { $buildOptions += @('--target','Spike') }
    elseif (!$Test) { $buildOptions += @('--target','Carmenta') }
    Invoke-BuildTool cmake.exe $buildOptions
    if ($Test) { Invoke-BuildTool ctest.exe @('--test-dir',$BuildDir,'--output-on-failure','--no-tests=error') }
    if (!$Spike -and !$NoPackage) {
        & "$PSScriptRoot\tools\package.ps1" -BuildDir $BuildDir -DistDir $DistDir -QtRoot $QtRoot -CrtDir $CrtDir -VulkanDll $VulkanDll -NoZip:$NoZip
    }
} finally {
    foreach ($key in [Environment]::GetEnvironmentVariables('Process').Keys) {
        if (!$previous.ContainsKey($key)) { [Environment]::SetEnvironmentVariable($key,$null,'Process') }
    }
    foreach ($key in $previous.Keys) {
        if ([Environment]::GetEnvironmentVariable($key,'Process') -cne $previous[$key]) {
            [Environment]::SetEnvironmentVariable($key,$previous[$key],'Process')
        }
    }
}
