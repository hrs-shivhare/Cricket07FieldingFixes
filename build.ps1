param(
    [string]$Zig,
    # Optional alternative to Zig: an i686-w64-mingw32-clang from llvm-mingw.
    [string]$Clang,
    [string]$GameDirectory
)

$ErrorActionPreference = 'Stop'
$common = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-msse2', '-mfpmath=sse')
if ($Clang) {
    $compiler = (Resolve-Path -LiteralPath $Clang).Path
    $cc = @()
    # Newer clang releases than Zig 0.15.2's add this warning for a retained global.
    $flags = $common + @('-Wno-unknown-warning-option', '-Wno-unused-but-set-global')
} else {
    $compiler = if ($Zig) {
        (Resolve-Path -LiteralPath $Zig).Path
    } else {
        (Get-Command -Name zig -CommandType Application).Source
    }
    $cc = @('cc')
    $flags = @('-target', 'x86-windows-gnu') + $common
}

$dist = Join-Path $PSScriptRoot 'dist'
$src = Join-Path $PSScriptRoot 'src'
$plugin = Join-Path $dist 'Cricket07FieldingFixes.asi'
$fielding = Join-Path $src 'fielding.c'

New-Item -ItemType Directory -Force -Path $dist | Out-Null
& $compiler @cc @flags -shared (Join-Path $src 'plugin.c') $fielding (Join-Path $src 'exports.def') -lkernel32 -o $plugin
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
    & $compiler @cc @flags (Join-Path $tests 'native_test.c') $fielding -lkernel32 -o $nativeTest
    if ($LASTEXITCODE -ne 0) { throw 'Native fixture compilation failed.' }
    & $nativeTest $plugin $gameExe
    if ($LASTEXITCODE -ne 0) { throw 'Native fixture failed.' }
    & $nativeTest $plugin $gameExe 'lbw-disabled'
    if ($LASTEXITCODE -ne 0) { throw 'LBW-disabled fixture failed.' }

    # Another plugin (such as Cricket 07 Reborn) hooked the shared calls first.
    $foreign = Join-Path $bin 'foreign_hook.dll'
    & $compiler @cc @flags -shared (Join-Path $tests 'foreign_hook.c') -lkernel32 -o $foreign
    if ($LASTEXITCODE -ne 0) { throw 'Foreign plugin fixture compilation failed.' }
    & $nativeTest $plugin $gameExe 'chained' $foreign
    if ($LASTEXITCODE -ne 0) { throw 'Chained-hook fixture failed.' }
    foreach ($variant in @('bytes', 'anon')) {
        & $nativeTest $plugin $gameExe 'refuse' $variant
        if ($LASTEXITCODE -ne 0) { throw "Refusal fixture ($variant) failed." }
    }

    $reactionTest = Join-Path $bin 'reaction_test.exe'
    & $compiler @cc @flags (Join-Path $tests 'reaction_test.c') $fielding -lkernel32 -o $reactionTest
    if ($LASTEXITCODE -ne 0) { throw 'Reaction fixture compilation failed.' }
    & $reactionTest $gameExe
    if ($LASTEXITCODE -ne 0) { throw 'Reaction fixture failed.' }

    if ((Get-FileHash -LiteralPath $gameExe -Algorithm SHA256).Hash -ne $initialHash) {
        throw 'Cricket07.exe changed during fixture validation.'
    }
}
