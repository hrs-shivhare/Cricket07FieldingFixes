param(
    [string]$Zig,
    [string]$GameDirectory
)

$ErrorActionPreference = 'Stop'
$zigExe = if ($Zig) {
    (Resolve-Path -LiteralPath $Zig).Path
} else {
    (Get-Command -Name zig -CommandType Application).Source
}

$dist = Join-Path $PSScriptRoot 'dist'
$src = Join-Path $PSScriptRoot 'src'
$plugin = Join-Path $dist 'Cricket07FieldingFixes.asi'
$fielding = Join-Path $src 'fielding.c'
$flags = @('-target', 'x86-windows-gnu', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-msse2', '-mfpmath=sse')

New-Item -ItemType Directory -Force -Path $dist | Out-Null
& $zigExe cc @flags -shared (Join-Path $src 'plugin.c') $fielding (Join-Path $src 'exports.def') -lkernel32 -o $plugin
if ($LASTEXITCODE -ne 0) { throw 'Plugin compilation failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Cricket07FieldingFixes.ini') -Destination $dist -Force
Get-FileHash -LiteralPath $plugin -Algorithm SHA256

if ($GameDirectory) {
    $gameExe = (Resolve-Path -LiteralPath (Join-Path $GameDirectory 'Cricket07.exe')).Path
    $initialHash = (Get-FileHash -LiteralPath $gameExe -Algorithm SHA256).Hash
    if ($initialHash -ne 'D776DBA0CC506B968F7D228E036CF42AEB4ABE45A8D1AD0D7226CDEBF91553A2') {
        Write-Warning 'Executable hash differs from the stock reference. The fixtures expect the stock layout.'
    }

    $tests = Join-Path $PSScriptRoot 'tests'
    $bin = Join-Path $tests 'bin'
    New-Item -ItemType Directory -Force -Path $bin | Out-Null

    $nativeTest = Join-Path $bin 'native_test.exe'
    & $zigExe cc @flags (Join-Path $tests 'native_test.c') $fielding -lkernel32 -o $nativeTest
    if ($LASTEXITCODE -ne 0) { throw 'Native fixture compilation failed.' }
    & $nativeTest $plugin $gameExe
    if ($LASTEXITCODE -ne 0) { throw 'Native fixture failed.' }
    & $nativeTest $plugin $gameExe 'lbw-disabled'
    if ($LASTEXITCODE -ne 0) { throw 'LBW-disabled fixture failed.' }

    $reactionTest = Join-Path $bin 'reaction_test.exe'
    & $zigExe cc @flags (Join-Path $tests 'reaction_test.c') $fielding -lkernel32 -o $reactionTest
    if ($LASTEXITCODE -ne 0) { throw 'Reaction fixture compilation failed.' }
    & $reactionTest $gameExe
    if ($LASTEXITCODE -ne 0) { throw 'Reaction fixture failed.' }

    if ((Get-FileHash -LiteralPath $gameExe -Algorithm SHA256).Hash -ne $initialHash) {
        throw 'Cricket07.exe changed during fixture validation.'
    }
}
