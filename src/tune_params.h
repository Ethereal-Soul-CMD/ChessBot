#pragma once
inline void apply_tune_params(EvalParams& e, SearchParams& s) {
    e.kingStormSlope    = 11;
    e.kingStormExtra    = 9;
    e.kingOpenFileOpp   = 23;
    e.kingOpenFileEmpty = 38;
    e.kingDefenderNear  = 5;
    e.castledPawnPush   = 8;
    e.uncastledPenalty  = 26;

    e.doubledPawnPenalty   = 18;
    e.isolatedPawnPenalty  = 11;
    e.backwardPawnPenalty  = 9;
    e.spaceBonus           = 4;

    e.passedBonus[0] = 0;
    e.passedBonus[1] = 19;
    e.passedBonus[2] = 21;
    e.passedBonus[3] = 37;
    e.passedBonus[4] = 73;
    e.passedBonus[5] = 105;
    e.passedBonus[6] = 159;
    e.passedBonus[7] = 0;
    e.passedBlockPenalty   = 12;
    e.passedSupportBonus   = 14;
    e.connectedPasser      = 8;

    e.knightOutpost     = 14;
    e.knightTropismNear = 11;
    e.bishopTropismNear = 6;
    e.queenTropismNear  = 12;

    e.bpOpen = 44;
    e.bpEnd  = 19;
    e.tempo  = 8;

    e.tradeMinLead = 124;
    e.tradeDiv     = 36;

    s.lmrFactorNum = 28;
    s.lmrFactorDen = 9;
    s.futilityBase = 73;
    s.futilitySlope= 34;
    s.nullMoveR    = 3;
}