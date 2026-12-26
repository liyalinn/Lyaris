param(
    [switch]$Portable,
    [switch]$NoTest
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $root 'build'
New-Item -ItemType Directory -Force -Path $build | Out-Null

function Find-Tool([string]$name) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $winget = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
    if (Test-Path $winget) {
        $found = Get-ChildItem -Path $winget -Recurse -Filter "$name.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found) { return $found.FullName }
    }
    throw "Required toolchain binary '$name' not found in PATH or WinGet packages."
}

$gcc     = Find-Tool 'gcc'
$windres = Find-Tool 'windres'
$objdump = Find-Tool 'objdump'

$archFlags = if ($Portable) { @('-march=x86-64', '-mtune=generic') } else { @('-march=native', '-mtune=native') }
$commonFlags = @(
    '-std=c11', '-D_WIN32_WINNT=0x0A00', '-DNTDDI_VERSION=0x0A00000B',
    '-Wall', '-Wextra', '-Werror',
    '-ffunction-sections', '-fdata-sections', '-fno-ident',
    '-fno-asynchronous-unwind-tables', '-fno-unwind-tables',
    '-fmerge-all-constants',
    '-fno-align-functions', '-fno-align-loops', '-fno-align-jumps', '-fno-align-labels'
) + $archFlags

Write-Host "[1/5] Building CRT-free taskbar COM tap (lyaris_tb.dll)..."
$tbDll = Join-Path $build 'lyaris_tb.dll'
& $gcc -std=c11 -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A00000B @archFlags -shared -Oz -flto -s -nostdlib -fno-ident `
    -Wall -Wextra -Werror `
    -fmerge-all-constants `
    -fno-align-functions -fno-align-loops -fno-align-jumps -fno-align-labels `
    -ffunction-sections -fdata-sections `
    -e DllMain `
    (Join-Path $root 'src\taskbar.c') `
    -o $tbDll `
    '-Wl,--kill-at,--gc-sections' `
    -lkernel32 -luser32 -lole32 -loleaut32
if ($LASTEXITCODE -ne 0) { throw "taskbar.c build failed" }
$tbBytes = [System.IO.File]::ReadAllBytes($tbDll)

$rle = New-Object System.Collections.Generic.List[byte] ($tbBytes.Length)
$idx = 0
while ($idx -lt $tbBytes.Length) {
    if ($tbBytes[$idx] -eq 0) {
        $run = 0
        while ($idx -lt $tbBytes.Length -and $tbBytes[$idx] -eq 0 -and $run -lt 255) {
            $run++; $idx++
        }
        $rle.Add(0)
        $rle.Add([byte]$run)
    } else {
        $rle.Add($tbBytes[$idx])
        $idx++
    }
}
$rleArr = $rle.ToArray()
Write-Host ("      lyaris_tb.dll = {0:N0} bytes ({1:N0} bytes zero-RLE)" -f $tbBytes.Length, $rleArr.Length)

Write-Host "[2/5] Generating src/tb_dll_embed.h..."
$embedH = Join-Path $root 'src\tb_dll_embed.h'
$sb = New-Object System.Text.StringBuilder ($rleArr.Length * 5 + 256)
[void]$sb.AppendLine("#ifndef LYARIS_TB_DLL_EMBED_H")
[void]$sb.AppendLine("#define LYARIS_TB_DLL_EMBED_H")
[void]$sb.AppendLine("#include <stddef.h>")
[void]$sb.AppendLine("#include <stdint.h>")
[void]$sb.AppendLine("static const size_t kTaskbarDllLen = $($tbBytes.Length)u;")
[void]$sb.AppendLine("static const size_t kTaskbarDllRleLen = $($rleArr.Length)u;")
[void]$sb.AppendLine("static const uint8_t kTaskbarDllRle[$($rleArr.Length)] = {")
for ($i = 0; $i -lt $rleArr.Length; $i += 16) {
    $end = [Math]::Min($i + 16, $rleArr.Length)
    [void]$sb.Append("    ")
    for ($j = $i; $j -lt $end; $j++) {
        [void]$sb.AppendFormat("0x{0:X2},", $rleArr[$j])
    }
    [void]$sb.AppendLine()
}
[void]$sb.AppendLine("};")
[void]$sb.AppendLine("#endif")
[System.IO.File]::WriteAllText($embedH, $sb.ToString())

Write-Host "[3/5] Compiling Windows resources (assets/lyaris.rc)..."
$resObj = Join-Path $build 'lyaris_res.o'
& $windres -I (Join-Path $root 'assets') (Join-Path $root 'assets\lyaris.rc') -O coff -o $resObj
if ($LASTEXITCODE -ne 0) { throw "windres failed" }

if (-not $NoTest) {
    Write-Host "[4/5] Building & running unit test suite..."
    $crtTestExe = Join-Path $build 'test_crt.exe'
    & $gcc @commonFlags -D_CRTIMP= -O2 -nostdlib -fno-builtin -fno-tree-loop-distribute-patterns `
        -e TestCrtEntry `
        (Join-Path $root 'tests\test_crt.c') `
        (Join-Path $root 'src\crt.c') `
        -o $crtTestExe -lkernel32
    if ($LASTEXITCODE -ne 0) { throw "crt test compilation failed" }
    & $crtTestExe
    if ($LASTEXITCODE -ne 0) { throw "crt unit tests failed" }

    $testExe = Join-Path $build 'test_lyaris.exe'
    & $gcc @commonFlags -O2 `
        (Join-Path $root 'tests\test_lyaris.c') `
        (Join-Path $root 'src\core.c') `
        (Join-Path $root 'src\util.c') `
        (Join-Path $root 'src\config.c') `
        (Join-Path $root 'src\store.c') `
        (Join-Path $root 'src\search.c') `
        -o $testExe -ladvapi32 -lkernel32 -luser32
    if ($LASTEXITCODE -ne 0) { throw "test compilation failed" }
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }
}

Write-Host "[5/5] Building CRT-free pure-C lyaris.exe..."
$freeFlags = $commonFlags + @('-D_CRTIMP=')

$coreObj = Join-Path $build 'core.o'
& $gcc @freeFlags -Oz -flto=auto -c (Join-Path $root 'src\core.c') -o $coreObj
if ($LASTEXITCODE -ne 0) { throw "core.c compile failed" }

$crtObj = Join-Path $build 'crt.o'
& $gcc @freeFlags -Oz -fno-lto -fno-builtin -fno-tree-loop-distribute-patterns `
    -c (Join-Path $root 'src\crt.c') -o $crtObj
if ($LASTEXITCODE -ne 0) { throw "crt.c compile failed" }

$coldSources = @('util.c', 'config.c', 'store.c', 'search.c', 'shell.c', 'ui.c', 'main.c')
$coldObjs = @()
foreach ($src in $coldSources) {
    $obj = Join-Path $build ($src -replace '\.c$', '.o')
    & $gcc @freeFlags -Oz -flto=auto -c (Join-Path $root "src\$src") -o $obj
    if ($LASTEXITCODE -ne 0) { throw "$src compile failed" }
    $coldObjs += $obj
}

$exeOut = Join-Path $build 'lyaris.exe'
& $gcc -mwindows -nostdlib -Oz -flto -flto-partition=one -s `
    -e LyarisEntry `
    $coreObj @coldObjs $crtObj $resObj `
    -o $exeOut `
    '-Wl,--gc-sections,--nxcompat,--dynamicbase,--high-entropy-va' `
    -lgdi32 -luser32 -ldwmapi -ladvapi32 -lkernel32
if ($LASTEXITCODE -ne 0) { throw "lyaris.exe link failed" }

$size = (Get-Item $exeOut).Length
Write-Host ""
Write-Host ("Built {0} ({1:N0} bytes = {2:N1} KB)" -f $exeOut, $size, ($size / 1024.0))

$imports = & $objdump -p $exeOut | Select-String 'DLL Name:' | ForEach-Object { ($_ -split 'DLL Name:\s+')[1].Trim() }
Write-Host ("PE Imports ({0}): {1}" -f $imports.Count, ($imports -join ', '))
$allowed = @('advapi32.dll', 'dwmapi.dll', 'gdi32.dll', 'kernel32.dll', 'user32.dll')
foreach ($dll in $imports) {
    if ($allowed -notcontains $dll.ToLowerInvariant()) {
        throw "UNEXPECTED static import detected: $dll"
    }
}
Write-Host "PE Import audit PASSED (CRT-free: only 5 core Windows DLLs)."
