#Requires -Version 5.1
[CmdletBinding()]
param(
    [string]$BuildDir = "$PSScriptRoot\..\build",
    [string]$DistDir = "$PSScriptRoot\..\dist",
    [string]$QtRoot = $env:QT_ROOT,
    [string]$CrtDir,
    [string]$VulkanDll = "$env:SystemRoot\System32\vulkan-1.dll",
    [switch]$NoZip
)
$ErrorActionPreference = 'Stop'
if (-not [Environment]::Is64BitProcess) { throw 'Use x64 PowerShell.' }
$source = (Get-Item -LiteralPath "$PSScriptRoot\..").FullName
$BuildDir = (Get-Item -LiteralPath $BuildDir).FullName
$DistDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($DistDir)
if (!$QtRoot) { $QtRoot = "$source\.deps\qt" }
if (!$CrtDir -and $env:VCToolsRedistDir) {
    $CrtDir = Join-Path $env:VCToolsRedistDir 'x64\Microsoft.VC143.CRT'
}
if (!$CrtDir) { throw 'Supply -CrtDir pointing to x64\Microsoft.VC143.CRT or use a VS developer shell.' }

# Build the ZIP from this explicit set, never by archiving a development directory.
$files = [ordered]@{}
$files['Carmenta.exe'] = "$BuildDir\Carmenta.exe"
$files['libmpv-2.dll'] = "$BuildDir\libmpv-2.dll"
$files['vulkan-1.dll'] = $VulkanDll
foreach ($name in 'Core','Gui','Network','OpenGL','Qml','QmlMeta','QmlModels','QmlWorkerScript','Quick') {
    $files["Qt6$name.dll"] = "$QtRoot\bin\Qt6$name.dll"
}
foreach ($name in 'msvcp140','msvcp140_1','msvcp140_2','vcruntime140','vcruntime140_1') {
    $files["$name.dll"] = "$CrtDir\$name.dll"
}
$files['plugins/platforms/qwindows.dll'] = "$QtRoot\plugins\platforms\qwindows.dll"
$modules = @{
    'QML' = ''
    'QtQml' = 'qmlplugin'
    'QtQml/Models' = 'modelsplugin'
    'QtQml/WorkerScript' = 'workerscriptplugin'
    'QtQuick' = 'qtquick2plugin'
    'QtQuick/Window' = 'quickwindowplugin'
}
foreach ($mod in $modules.Keys) {
    $plugin = $modules[$mod]
    $files["qml/$mod/qmldir"] = "$QtRoot/qml/$mod/qmldir"
    if ($plugin) { $files["qml/$mod/$plugin.dll"] = "$QtRoot/qml/$mod/$plugin.dll" }
}
foreach ($name in 'README.md','LICENSE','LICENSE.md') {
    if (Test-Path -LiteralPath "$source\$name" -PathType Leaf) { $files[$name] = "$source\$name" }
}
foreach ($dir in 'licenses','docs') {
    if (Test-Path -LiteralPath "$source\$dir" -PathType Container) {
        foreach ($doc in Get-ChildItem -LiteralPath "$source\$dir" -File) {
            if ($dir -eq 'licenses' -or $doc.Extension -in '.md','.txt' -or $doc.Name -in 'queue-grid.png','ai-compare.png') {
                $files["$dir/$($doc.Name)"] = $doc.FullName
            }
        }
    }
}
if (!$files.Contains('licenses/NOTICE.md')) { throw 'The license bundle is missing.' }
function Assert-X64Image([string]$FilePath) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($FilePath))
    try {
        if ($reader.ReadUInt16() -ne 0x5a4d) { throw "Expected a Windows binary: $FilePath" }
        $reader.BaseStream.Position = 60
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
            throw "Expected an AMD64 PE image: $FilePath"
        }
    } finally { $reader.Dispose() }
}
foreach ($key in @($files.Keys)) {
    $file = Get-Item -LiteralPath $files[$key]
    if ($file.PSIsContainer -or !$file.Length) { throw "Missing deployment input: $key" }
    $files[$key] = $file.FullName
    if ($key -match '\.(dll|exe)$') { Assert-X64Image $file.FullName }
}
$qtVersion = [Diagnostics.FileVersionInfo]::GetVersionInfo($files['Qt6Core.dll']).FileVersion
if ($qtVersion -notmatch '^6\.8\.3(\.|$)') { throw "Expected Qt 6.8.3, found $qtVersion" }
$vc = [Diagnostics.FileVersionInfo]::GetVersionInfo($files['vcruntime140.dll'])
if ($vc.FileMajorPart -ne 14 -or $vc.FileMinorPart -lt 44) { throw 'Expected a VC 14.44 or newer x64 release CRT.' }
$vulkan = [Diagnostics.FileVersionInfo]::GetVersionInfo($files['vulkan-1.dll'])
Write-Host "Qt $qtVersion, CRT $($vc.FileVersion), Vulkan Loader $($vulkan.FileVersion)"

# In a developer shell, verify DLL imports of the executable, plugins and all shipped libraries.
$dump = Get-Command dumpbin.exe -CommandType Application -ErrorAction SilentlyContinue
if ($dump) {
    $bins = @($files.Keys | Where-Object { $_ -match '\.(dll|exe)$' } | ForEach-Object { $files[$_] })
    $imports = & $dump.Source /nologo /dependents @bins
    if ($LASTEXITCODE) { throw 'dumpbin failed.' }
    foreach ($line in $imports) {
        if ($line -match '^\s+([\w.\-]+\.dll)\s*$') {
            $name = $Matches[1]
            if ($files.Contains($name) -or $name -match '^(api-|ext-)') { continue }
            if ($name -match '^(Qt6|msvcp|vcruntime|concrt|libmpv|vulkan-)' -or
                !(Test-Path -LiteralPath "$env:SystemRoot\System32\$name" -PathType Leaf)) {
                throw "Missing dependency: $name"
            }
        }
    }
}

$dest = Join-Path $DistDir 'Carmenta'
if ((Test-Path -LiteralPath $dest) -and (Get-ChildItem -LiteralPath $dest -Force | Select-Object -First 1)) {
    if (!(Test-Path -LiteralPath "$dest\qt.conf") -or !(Test-Path -LiteralPath "$dest\Carmenta.exe")) {
        throw "Refusing to overwrite an unrelated folder: $dest"
    }
}
[void][IO.Directory]::CreateDirectory($dest)
foreach ($key in $files.Keys) {
    $target = Join-Path $dest $key
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
    [IO.File]::Copy($files[$key],$target,$true)
}
$files['qt.conf'] = "$dest\qt.conf"
[IO.File]::WriteAllLines("$dest\qt.conf",@('[Paths]','Prefix=.','Plugins=plugins','QmlImports=qml'),[Text.Encoding]::ASCII)
$total = ($files.Values | ForEach-Object { (Get-Item -LiteralPath $_).Length } | Measure-Object -Sum).Sum
Write-Host "Portable: $dest ($total bytes)"
if (!$NoZip) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $level = [IO.Compression.CompressionLevel]::Optimal
    if ([Enum]::GetNames([IO.Compression.CompressionLevel]) -contains 'SmallestSize') {
        $level = [IO.Compression.CompressionLevel]::SmallestSize
    }
    $zipPath = Join-Path $DistDir 'Carmenta-win-x64.zip'
    $temporaryZip = "$zipPath.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        $zip = [IO.Compression.ZipFile]::Open($temporaryZip,[IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($key in $files.Keys) {
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                    $zip,(Join-Path $dest $key),"Carmenta/$key",$level)
            }
        } finally { $zip.Dispose() }
        if ([IO.File]::Exists($zipPath)) { [IO.File]::Replace($temporaryZip,$zipPath,[NullString]::Value) }
        else { [IO.File]::Move($temporaryZip,$zipPath) }
    } finally {
        if ([IO.File]::Exists($temporaryZip)) { [IO.File]::Delete($temporaryZip) }
    }
    Write-Host "ZIP: $zipPath ($((Get-Item -LiteralPath $zipPath).Length) bytes)"
}
