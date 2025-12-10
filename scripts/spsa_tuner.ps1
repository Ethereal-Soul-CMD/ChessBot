# SPSA tuner for eval/search params.
# It generates +/- perturbations each iteration, builds two binaries,
# plays them against each other, and updates the center vector.
#
# Usage (from x64 Native Tools prompt, repo root):
#   powershell -ExecutionPolicy Bypass -File scripts/spsa_tuner.ps1 `
#     -cutechess "C:\Program Files (x86)\Cute Chess\cutechess-cli.exe" `
#     -iterations 60 `
#     -gamesPerMatch 12

param(
    [int]$iterations = 60,
    [int]$gamesPerMatch = 12,
    [string]$cutechess = "cutechess-cli",
    [string]$buildDir = "build",
    [string]$binPlus = "build/src/plus_engine.exe",
    [string]$binMinus = "build/src/minus_engine.exe"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$absBuild = Join-Path $root $buildDir
$binPlus = Join-Path $root $binPlus
$binMinus = Join-Path $root $binMinus

# Parameter vector (center) with bounds
$params = @(
    @{ name="kingStormSlope";    v=8;   lo=4;  hi=12 }
    @{ name="kingStormExtra";    v=9;   lo=4;  hi=12 }
    @{ name="kingOpenFileOpp";   v=22;  lo=12; hi=30 }
    @{ name="kingOpenFileEmpty"; v=33;  lo=24; hi=44 }
    @{ name="kingDefenderNear";  v=6;   lo=2;  hi=10 }
    @{ name="castledPawnPush";   v=5;   lo=2;  hi=10 }
    @{ name="uncastledPenalty";  v=27;  lo=12; hi=36 }
    @{ name="doubledPawnPenalty";v=17;  lo=8;  hi=24 }
    @{ name="isolatedPawnPenalty";v=14; lo=8;  hi=22 }
    @{ name="backwardPawnPenalty";v=12; lo=6;  hi=20 }
    @{ name="spaceBonus";        v=4;   lo=2;  hi=8 }
    @{ name="p1";                v=12;  lo=8;  hi=20 }
    @{ name="p2";                v=22;  lo=12; hi=32 }
    @{ name="p3";                v=40;  lo=28; hi=60 }
    @{ name="p4";                v=70;  lo=50; hi=90 }
    @{ name="p5";                v=110; lo=80; hi=140 }
    @{ name="p6";                v=160; lo=120;hi=200 }
    @{ name="passedBlockPenalty";v=13;  lo=8;  hi=20 }
    @{ name="passedSupportBonus";v=15;  lo=8;  hi=20 }
    @{ name="connectedPasser";   v=13;  lo=8;  hi=20 }
    @{ name="knightOutpost";     v=15;  lo=6;  hi=24 }
    @{ name="knightTropismNear"; v=10;  lo=4;  hi=16 }
    @{ name="bishopTropismNear"; v=5;   lo=2;  hi=12 }
    @{ name="queenTropismNear";  v=9;   lo=4;  hi=16 }
    @{ name="bpOpen";            v=43;  lo=24; hi=60 }
    @{ name="bpEnd";             v=20;  lo=10; hi=40 }
    @{ name="tempo";             v=9;   lo=6;  hi=14 }
    @{ name="tradeMinLead";      v=123; lo=80; hi=200 }
    @{ name="tradeDiv";          v=37;  lo=20; hi=60 }
    @{ name="lmrFactorNum";      v=21;  lo=16; hi=28 }
    @{ name="lmrFactorDen";      v=10;  lo=8;  hi=12 }
    @{ name="futilityBase";      v=70;  lo=40; hi=90 }
    @{ name="futilitySlope";     v=35;  lo=20; hi=50 }
    @{ name="nullMoveR";         v=2;   lo=2;  hi=3 }
)

# SPSA hyperparameters
$alpha = 0.602
$gamma = 0.101
$a = 2.0     # learning-rate scale
$c = 2.0     # perturbation scale
$A = 10.0    # stability offset

function Clip([double]$x, [double]$lo, [double]$hi) {
    if ($x -lt $lo) { return $lo }
    if ($x -gt $hi) { return $hi }
    return $x
}

function Write-TuneHeader($vals) {
@"
#pragma once
inline void apply_tune_params(EvalParams& e, SearchParams& s) {
    e.kingStormSlope    = $($vals.kingStormSlope);
    e.kingStormExtra    = $($vals.kingStormExtra);
    e.kingOpenFileOpp   = $($vals.kingOpenFileOpp);
    e.kingOpenFileEmpty = $($vals.kingOpenFileEmpty);
    e.kingDefenderNear  = $($vals.kingDefenderNear);
    e.castledPawnPush   = $($vals.castledPawnPush);
    e.uncastledPenalty  = $($vals.uncastledPenalty);

    e.doubledPawnPenalty   = $($vals.doubledPawnPenalty);
    e.isolatedPawnPenalty  = $($vals.isolatedPawnPenalty);
    e.backwardPawnPenalty  = $($vals.backwardPawnPenalty);
    e.spaceBonus           = $($vals.spaceBonus);

    e.passedBonus[0] = 0;
    e.passedBonus[1] = $($vals.p1);
    e.passedBonus[2] = $($vals.p2);
    e.passedBonus[3] = $($vals.p3);
    e.passedBonus[4] = $($vals.p4);
    e.passedBonus[5] = $($vals.p5);
    e.passedBonus[6] = $($vals.p6);
    e.passedBonus[7] = 0;
    e.passedBlockPenalty   = $($vals.passedBlockPenalty);
    e.passedSupportBonus   = $($vals.passedSupportBonus);
    e.connectedPasser      = $($vals.connectedPasser);

    e.knightOutpost     = $($vals.knightOutpost);
    e.knightTropismNear = $($vals.knightTropismNear);
    e.bishopTropismNear = $($vals.bishopTropismNear);
    e.queenTropismNear  = $($vals.queenTropismNear);

    e.bpOpen = $($vals.bpOpen);
    e.bpEnd  = $($vals.bpEnd);
    e.tempo  = $($vals.tempo);

    e.tradeMinLead = $($vals.tradeMinLead);
    e.tradeDiv     = $($vals.tradeDiv);

    s.lmrFactorNum = $($vals.lmrFactorNum);
    s.lmrFactorDen = $($vals.lmrFactorDen);
    s.futilityBase = $($vals.futilityBase);
    s.futilitySlope= $($vals.futilitySlope);
    s.nullMoveR    = $($vals.nullMoveR);
}
"@ | Set-Content -NoNewline -Encoding UTF8 src/tune_params.h
}

function Build-Engine($outfile) {
    Push-Location $root
    try {
        cmake --build $absBuild --config Release | Out-Null
        Copy-Item "$absBuild/src/chess_engine.exe" $outfile -Force
    } finally {
        Pop-Location
    }
}

function Run-Match($engineA, $engineB) {
    $args = @(
        "-engine", "name=A", "cmd=$engineA",
        "-engine", "name=B", "cmd=$engineB",
        "-each", "proto=uci", "tc=5+0.05",
        "-games", $gamesPerMatch,
        "-draw", "movenumber=60", "movecount=4", "score=5",
        "-repeat"
    )
    $output = & $cutechess @args 2>&1
    $line = ($output | Select-String -Pattern "Score of A vs B:").Line
    if (-not $line) { Write-Host $output; throw "Could not parse cutechess output." }
    $m = [regex]::Match($line, "Score of A vs B:\s+(\d+)\s+-\s+(\d+)\s+-\s+(\d+)")
    if (-not $m.Success) { Write-Host $output; throw "Unexpected score format: $line" }
    $w=[double]$m.Groups[1].Value
    $l=[double]$m.Groups[2].Value
    $d=[double]$m.Groups[3].Value
    $score = ($w + 0.5*$d) / ($w+$l+$d)
    return $score
}

Write-Host "SPSA start: iterations=$iterations, gamesPerMatch=$gamesPerMatch"
$lastProgress = Get-Date

for ($k=0; $k -lt $iterations; $k++) {
    $ak = $a / [math]::Pow($A + $k + 1, $alpha)
    $ck = $c / [math]::Pow($k + 1, $gamma)

    $delta = @()
    $thetaPlus = @{}
    $thetaMinus = @{}
    foreach ($p in $params) {
        $sign = (Get-Random -Minimum 0 -Maximum 2) * 2 - 1  # +/-1
        $delta += $sign
        $thetaPlus[$p.name]  = [int](Clip ($p.v + $ck * $sign) $p.lo $p.hi)
        $thetaMinus[$p.name] = [int](Clip ($p.v - $ck * $sign) $p.lo $p.hi)
    }

    # Build plus
    Write-TuneHeader $thetaPlus
    Build-Engine $binPlus
    # Build minus
    Write-TuneHeader $thetaMinus
    Build-Engine $binMinus

    # Play match plus vs minus
    $score = Run-Match $binPlus $binMinus

    # Gradient estimate and update
    for ($i=0; $i -lt $params.Count; $i++) {
        $g = (($score - 0.5) / $ck) * $delta[$i]
        $newVal = Clip ($params[$i].v - $ak * $g) $params[$i].lo $params[$i].hi
        $params[$i].v = [int][math]::Round($newVal)
    }

    $pct = [math]::Round(100.0 * ($k+1) / $iterations, 1)
    $now = Get-Date
    if (($now - $lastProgress).TotalSeconds -ge 300 -or $k -eq 0) {
        Write-Host ("Progress: {0}/{1} ({2:N1}%) score={3:N3}" -f ($k+1), $iterations, $pct, $score)
        $lastProgress = $now
    }
}

# Write final center to tune_params.h and snapshot
$final = @{}
foreach ($p in $params) { $final[$p.name] = $p.v }
Write-TuneHeader $final
Copy-Item src/tune_params.h src/tune_params_best.h -Force
Write-Host "SPSA done. Final params written to src/tune_params.h and src/tune_params_best.h"
