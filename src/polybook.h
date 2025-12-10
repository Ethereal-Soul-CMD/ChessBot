#pragma once

#include <random>
#include <string>

#include "board.h"

namespace chess {

// Return a book move if available (0 if none). Uses the given RNG for
// weighted selection among book candidates.
Move probe_polybook(const Board& b, const std::string& bookFile, std::mt19937_64& rng);

} // namespace chess
