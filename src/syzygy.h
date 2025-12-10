#pragma once

#include <string>

#include "board.h"

namespace chess {

// Initialize tablebases at a path (semicolon-separated on Windows).
// Empty path disables TB probing.
void engine_set_tb_path(const std::string& path);

// Attempt a root probe. Returns true if a TB move was found. wdlOut is the
// Syzygy WDL (0 loss, 1 blessed loss, 2 draw, 3 cursed win, 4 win).
bool syzygy_probe_root(const Board& b, Move& best, int& wdlOut);

// Probe WDL at the current node (no best move); returns true if available.
bool syzygy_probe_wdl(const Board& b, int& wdlOut);

} // namespace chess
