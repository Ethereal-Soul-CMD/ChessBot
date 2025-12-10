# Simple hill-climb tuner for overnight runs.
# It rewrites src/tune_params.h with random candidates, rebuilds, and plays
# matches vs the current best. If the candidate scores > 0.5 it becomes best.
#
# Prereqs:
# - cutechess-cli accessible (set $cutechess below)
# - cmake configured in ./build (run cmake -B build once)
# - HAVE_TUNE_PARAMS enabled on build (see Build-Engine function)
#
# Usage:
#   pwsh -File scripts/simple_tuner.ps1 -iterations 10

param(
    [int]$iterations = 10,
    [int]$gamesPerMatch = 20,
    [string]$cutechess = "cutechess-cli",
    [string]$buildDir = "build",
    [string]$bestBin = "build/src/best_engine.exe",
    [string]$candBin = "build/src/chess_engine.exe"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$absBuild = Join-Path $root $buildDir
$bestBin = Join-Path $root $bestBin
$candBin = Join-Path $root $candBin

$start = Get-Date
$lastProgress = $start
Write-Host "Tuner start: iterations=$iterations, gamesPerMatch=$gamesPerMatch"

function Write-TuneHeader($p) {
@"
#pragma once
inline void apply_tune_params(EvalParams& e, SearchParams& s) {
    e.kingStormSlope    = $($p.kingStormSlope);
    e.kingStormExtra    = $($p.kingStormExtra);
    e.kingOpenFileOpp   = $($p.kingOpenFileOpp);
    e.kingOpenFileEmpty = $($p.kingOpenFileEmpty);
    e.kingDefenderNear  = $($p.kingDefenderNear);
    e.castledPawnPush   = $($p.castledPawnPush);
    e.uncastledPenalty  = $($p.uncastledPenalty);

    e.doubledPawnPenalty   = $($p.doubledPawnPenalty);
    e.isolatedPawnPenalty  = $($p.isolatedPawnPenalty);
    e.backwardPawnPenalty  = $($p.backwardPawnPenalty);
    e.spaceBonus           = $($p.spaceBonus);

    e.passedBonus[0] = 0;
    e.passedBonus[1] = $($p.p1);
    e.passedBonus[2] = $($p.p2);
    e.passedBonus[3] = $($p.p3);
    e.passedBonus[4] = $($p.p4);
    e.passedBonus[5] = $($p.p5);
    e.passedBonus[6] = $($p.p6);
    e.passedBonus[7] = 0;
    e.passedBlockPenalty   = $($p.passedBlockPenalty);
    e.passedSupportBonus   = $($p.passedSupportBonus);
    e.connectedPasser      = $($p.connectedPasser);

    e.knightOutpost     = $($p.knightOutpost);
    e.knightTropismNear = $($p.knightTropismNear);
    e.bishopTropismNear = $($p.bishopTropismNear);
    e.queenTropismNear  = $($p.queenTropismNear);

    e.bpOpen = $($p.bpOpen);
    e.bpEnd  = $($p.bpEnd);
    e.tempo  = $($p.tempo);

    e.tradeMinLead = $($p.tradeMinLead);
    e.tradeDiv     = $($p.tradeDiv);

    s.lmrFactorNum = $($p.lmrFactorNum);
    s.lmrFactorDen = $($p.lmrFactorDen);
    s.futilityBase = $($p.futilityBase);
    s.futilitySlope= $($p.futilitySlope);
    s.nullMoveR    = $($p.nullMoveR);
}
"@ | Set-Content -NoNewline -Encoding UTF8 src/tune_params.h
}

function Build-Engine {
    Push-Location $root
    try {
        cmake --build $absBuild --config Release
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
    if (-not $line) {
        Write-Host $output
        throw "Could not parse cutechess output."
    }
    $m = [regex]::Match($line, "Score of A vs B:\s+(\d+)\s+-\s+(\d+)\s+-\s+(\d+)")
    if (-not $m.Success) {
        Write-Host $output
        throw "Unexpected score format: $line"
    }
    $w=[double]$m.Groups[1].Value
    $l=[double]$m.Groups[2].Value
    $d=[double]$m.Groups[3].Value
    $score = ($w + 0.5*$d) / ($w+$l+$d)
    return $score
}

function RandInt($lo,$hi){ Get-Random -Minimum $lo -Maximum ($hi+1) }

function Sample-Params {
    return @{
        kingStormSlope    = RandInt 6 10
        kingStormExtra    = RandInt 4 10
        kingOpenFileOpp   = RandInt 18 30
        kingOpenFileEmpty = RandInt 28 40
        kingDefenderNear  = RandInt 3 7
        castledPawnPush   = RandInt 4 10
        uncastledPenalty  = RandInt 18 30

        doubledPawnPenalty   = RandInt 10 18
        isolatedPawnPenalty  = RandInt 12 20
        backwardPawnPenalty  = RandInt 10 18
        spaceBonus           = RandInt 3 6

        p1 = 12; p2 = 22; p3 = 40; p4 = 70; p5 = 110; p6 = 160
        passedBlockPenalty   = RandInt 12 20
        passedSupportBonus   = RandInt 8 16
        connectedPasser      = RandInt 10 18

        knightOutpost     = RandInt 8 16
        knightTropismNear = RandInt 5 10
        bishopTropismNear = RandInt 4 10
        queenTropismNear  = RandInt 6 10

        bpOpen = RandInt 30 50
        bpEnd  = RandInt 20 35
        tempo  = RandInt 8 12

        tradeMinLead = RandInt 120 200
        tradeDiv     = RandInt 20 40

        lmrFactorNum = RandInt 18 24
        lmrFactorDen = 10
        futilityBase = RandInt 50 80
        futilitySlope= RandInt 24 36
        nullMoveR    = 2
    }
}

# Ensure best binary exists (build once from current params)
if (-not (Test-Path $bestBin)) {
    Write-Host "Building initial best..."
    Build-Engine
    Copy-Item $candBin $bestBin -Force
}

for ($i=1; $i -le $iterations; $i++) {
    $pct = [math]::Round(100.0 * $i / $iterations, 1)
    $now = Get-Date
    if (($now - $lastProgress).TotalSeconds -ge 300 -or $i -eq 1) {
        Write-Host ("Progress: {0}/{1} ({2:N1}%)" -f $i, $iterations, $pct)
        $lastProgress = $now
    }
    $p = Sample-Params
    Write-TuneHeader $p
    Build-Engine
    $score = Run-Match $candBin $bestBin
    Write-Host ("Score vs best: {0:N3}" -f $score)
    if ($score -gt 0.5) {
        Write-Host "New best accepted."
        Copy-Item $candBin $bestBin -Force
        Copy-Item src/tune_params.h src/tune_params_best.h -Force
    } else {
        Write-Host "Rejected."
    }
}

Write-Host "Done. Best params are in src/tune_params_best.h (if created)."
