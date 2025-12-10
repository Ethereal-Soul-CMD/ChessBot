#pragma once

#include <cstdint>
#include <string>

namespace chess {

using Square = int;           // 0..63
using Move   = std::uint32_t; // encoded move type

// ---------------------------------------------------------------------
// Basic enums
// ---------------------------------------------------------------------

enum Color {
    WHITE = 0,
    BLACK = 1
};

enum Piece {
    EMPTY    = 0,
    W_PAWN   = 1,
    W_KNIGHT = 2,
    W_BISHOP = 3,
    W_ROOK   = 4,
    W_QUEEN  = 5,
    W_KING   = 6,
    B_PAWN   = -1,
    B_KNIGHT = -2,
    B_BISHOP = -3,
    B_ROOK   = -4,
    B_QUEEN  = -5,
    B_KING   = -6
};

enum CastlingRights {
    CASTLE_WHITE_K = 1,
    CASTLE_WHITE_Q = 2,
    CASTLE_BLACK_K = 4,
    CASTLE_BLACK_Q = 8
};

// ---------------------------------------------------------------------
// Board + undo
// ---------------------------------------------------------------------

struct Board {
    // 0 = a1, 1 = b1, ..., 7 = h1, 8 = a2, ..., 63 = h8
    int   squares[64];      // Piece codes as in enum Piece
    Color sideToMove;       // who moves
    int   castlingRights;   // bitmask of CastlingRights
    int   epSquare;         // en-passant target square (0..63) or -1
    int   halfmoveClock;    // for 50-move rule
    int   fullmoveNumber;   // starts at 1

    // Zobrist hash of the current position (for TT / repetition)
    std::uint64_t zobristKey = 0;
};

struct UndoInfo {
    // For simplicity & safety we just store the entire previous board.
    Board prev;
};

// ---------------------------------------------------------------------
// Core board manipulation / I/O
// ---------------------------------------------------------------------

// Set board to the standard chess start position.
void set_startpos(Board& b);

// Load a position from FEN. Returns true on success, false on error.
bool load_fen(Board& b, const std::string& fen, std::string& error);

// Return a human-readable ASCII representation of the board (for console).
std::string board_to_string(const Board& b);

// ---------------------------------------------------------------------
// Move encoding helpers
// ---------------------------------------------------------------------
//
// Move bits (0-based):
//  0..5   from square (0..63)
//  6..11  to square (0..63)
//  12..15 promotion piece code:
//        0 = none, 1 = knight, 2 = bishop, 3 = rook, 4 = queen
//  16     capture flag
//  17     castle flag
//  18     en passant flag
//  19     double pawn push flag
//  (rest unused)

inline Move make_move_code(int from, int to, int promo = 0,
                           bool isCapture = false,
                           bool isCastle = false,
                           bool isEnPassant = false,
                           bool isDoublePush = false)
{
    Move m = 0;
    m |= (from & 0x3F);
    m |= ((to & 0x3F) << 6);
    m |= ((promo & 0xF) << 12);
    if (isCapture)    m |= (1u << 16);
    if (isCastle)     m |= (1u << 17);
    if (isEnPassant)  m |= (1u << 18);
    if (isDoublePush) m |= (1u << 19);
    return m;
}

inline int  move_from(Move m)        { return  m        & 0x3F; }
inline int  move_to(Move m)          { return (m >> 6)  & 0x3F; }
inline int  move_promo(Move m)       { return (m >> 12) & 0xF;  }
inline bool move_is_capture(Move m)  { return (m & (1u << 16)) != 0; }
inline bool move_is_castle(Move m)   { return (m & (1u << 17)) != 0; }
inline bool move_is_ep(Move m)       { return (m & (1u << 18)) != 0; }
inline bool move_is_double(Move m)   { return (m & (1u << 19)) != 0; }

// ---------------------------------------------------------------------
// Public API used by main.cpp / uci.cpp
// ---------------------------------------------------------------------

// Perft: counts legal nodes, using full legal move generation.
std::uint64_t perft(Board& b, int depth);

// UCI helpers
Move        parse_uci_move(const Board& b, const std::string& s);
std::string move_to_uci(Move m);

// Static evaluation in centipawns (positive is good for White).
int  evaluate(const Board& b);

// Top-level search: find best move at given depth or until time (ms) budget.
// If timeMs < 0, depth is used; otherwise iterative deepening until time budget.
Move find_best_move(Board& b, int depth, int timeMs = -1);

// Apply a move to the board, storing previous state in ui.
void make_move(Board& b, Move m, UndoInfo& ui);

// Undo a move (using stored previous state).
void unmake_move(Board& b, const UndoInfo& ui);

// Simple self-test (perft sanity, etc.).
void run_selftest();

// ---------------------------------------------------------------------
// Engine-global helpers (for UCI options etc.)
// ---------------------------------------------------------------------

// Resize / clear the transposition table to about `mb` megabytes.
void engine_set_hash_mb(int mb);

// Set Syzygy tablebase search path (semicolon-separated on Windows).
void engine_set_tb_path(const std::string& path);

// Set draw bias (contempt) in centipawns; positive pushes away from draws.
void engine_set_contempt(int cp);

// Clear TT / history at the start of a new game.
void engine_new_game();

// Recompute zobristKey from board contents (used internally & for safety).
std::uint64_t recompute_hash(Board& b);

} // namespace chess
