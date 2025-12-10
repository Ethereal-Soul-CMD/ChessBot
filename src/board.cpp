#include "board.h"
#include "syzygy.h"
#include "nnue/nnue.h"

#include <iostream>
#include <sstream>
#include <vector>
#include <cctype>
#include <algorithm>
#include <cassert>
#include <random>
#include <chrono>
#include <array>
#include <limits>
#include <cmath>

namespace chess {

// ---------------------------------------------------------------------
// Utilities
// ---------------------------------------------------------------------

static inline int file_of(Square s) { return s & 7; }        // 0..7
static inline int rank_of(Square s) { return s >> 3; }       // 0..7

static inline bool on_board(int f, int r) {
    return f >= 0 && f < 8 && r >= 0 && r < 8;
}

static inline int piece_type_index(int p) {
    switch (std::abs(p)) {
    case W_PAWN: return 0;
    case W_KNIGHT: return 1;
    case W_BISHOP: return 2;
    case W_ROOK: return 3;
    case W_QUEEN: return 4;
    case W_KING: return 5;
    default: return 0;
    }
}

static Color color_of(int piece) {
    if (piece > 0) return WHITE;
    if (piece < 0) return BLACK;
    return WHITE; // default; caller should check EMPTY
}

static bool is_white(int piece) { return piece > 0; }
static bool is_black(int piece) { return piece < 0; }

// Forward decls
static int piece_count(const Board& b);

// ---------------------------------------------------------------------
// Zobrist hashing
// ---------------------------------------------------------------------

// Index 0..11 for (W_PAWN..W_KING, B_PAWN..B_KING)
static int piece_index(int p) {
    switch (p) {
    case W_PAWN:   return 0;
    case W_KNIGHT: return 1;
    case W_BISHOP: return 2;
    case W_ROOK:   return 3;
    case W_QUEEN:  return 4;
    case W_KING:   return 5;
    case B_PAWN:   return 6;
    case B_KNIGHT: return 7;
    case B_BISHOP: return 8;
    case B_ROOK:   return 9;
    case B_QUEEN:  return 10;
    case B_KING:   return 11;
    default:       return -1;
    }
}

static std::uint64_t Z_PIECE[12][64];
static std::uint64_t Z_SIDE;
static std::uint64_t Z_CASTLING[16];
static std::uint64_t Z_EPFILE[8];
static bool Z_INited = false;

static std::mt19937_64& rng() {
    static std::mt19937_64 gen(
        static_cast<std::uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count()
        )
    );
    return gen;
}

static std::uint64_t rand64() {
    return rng()();
}

static void init_zobrist() {
    if (Z_INited) return;
    Z_INited = true;
    for (int p = 0; p < 12; ++p) {
        for (int sq = 0; sq < 64; ++sq) {
            Z_PIECE[p][sq] = rand64();
        }
    }
    Z_SIDE = rand64();
    for (int i = 0; i < 16; ++i) {
        Z_CASTLING[i] = rand64();
    }
    for (int f = 0; f < 8; ++f) {
        Z_EPFILE[f] = rand64();
    }
}

std::uint64_t recompute_hash(Board& b) {
    init_zobrist();
    std::uint64_t h = 0;

    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        int idx = piece_index(p);
        if (idx >= 0) {
            h ^= Z_PIECE[idx][sq];
        }
    }

    if (b.sideToMove == BLACK) {
        h ^= Z_SIDE;
    }

    int cr = b.castlingRights & 0xF;
    h ^= Z_CASTLING[cr];

    if (b.epSquare != -1) {
        int f = file_of(b.epSquare);
        if (f >= 0 && f < 8) {
            h ^= Z_EPFILE[f];
        }
    }

    b.zobristKey = h;
    return h;
}

// ---------------------------------------------------------------------
// Board initialization / FEN / printing
// ---------------------------------------------------------------------

void set_startpos(Board& b) {
    // Clear
    for (int i = 0; i < 64; ++i) b.squares[i] = EMPTY;

    // White pieces
    b.squares[0] = W_ROOK;   b.squares[1] = W_KNIGHT; b.squares[2] = W_BISHOP; b.squares[3] = W_QUEEN;
    b.squares[4] = W_KING;   b.squares[5] = W_BISHOP; b.squares[6] = W_KNIGHT; b.squares[7] = W_ROOK;
    for (int f = 0; f < 8; ++f) b.squares[8 + f] = W_PAWN;

    // Black pieces
    for (int f = 0; f < 8; ++f) b.squares[48 + f] = B_PAWN;
    b.squares[56] = B_ROOK;  b.squares[57] = B_KNIGHT; b.squares[58] = B_BISHOP; b.squares[59] = B_QUEEN;
    b.squares[60] = B_KING;  b.squares[61] = B_BISHOP; b.squares[62] = B_KNIGHT; b.squares[63] = B_ROOK;

    b.sideToMove     = WHITE;
    b.castlingRights = CASTLE_WHITE_K | CASTLE_WHITE_Q | CASTLE_BLACK_K | CASTLE_BLACK_Q;
    b.epSquare       = -1;
    b.halfmoveClock  = 0;
    b.fullmoveNumber = 1;

    recompute_hash(b);
}

std::string board_to_string(const Board& b) {
    std::ostringstream oss;
    for (int r = 7; r >= 0; --r) {
        oss << (r + 1) << " ";
        for (int f = 0; f < 8; ++f) {
            int sq = r * 8 + f;
            int p = b.squares[sq];
            char c = '.';
            switch (p) {
            case W_PAWN:   c = 'P'; break;
            case W_KNIGHT: c = 'N'; break;
            case W_BISHOP: c = 'B'; break;
            case W_ROOK:   c = 'R'; break;
            case W_QUEEN:  c = 'Q'; break;
            case W_KING:   c = 'K'; break;
            case B_PAWN:   c = 'p'; break;
            case B_KNIGHT: c = 'n'; break;
            case B_BISHOP: c = 'b'; break;
            case B_ROOK:   c = 'r'; break;
            case B_QUEEN:  c = 'q'; break;
            case B_KING:   c = 'k'; break;
            default:       c = '.'; break;
            }
            oss << c << " ";
        }
        oss << "\n";
    }
    oss << "  a b c d e f g h\n";
    oss << "Side to move: " << (b.sideToMove == WHITE ? "w" : "b") << "\n";
    oss << "Castling: ";
    if (b.castlingRights == 0) oss << "-";
    if (b.castlingRights & CASTLE_WHITE_K) oss << "K";
    if (b.castlingRights & CASTLE_WHITE_Q) oss << "Q";
    if (b.castlingRights & CASTLE_BLACK_K) oss << "k";
    if (b.castlingRights & CASTLE_BLACK_Q) oss << "q";
    oss << "\nEP: ";
    if (b.epSquare == -1) oss << "-\n";
    else {
        char file = 'a' + file_of(b.epSquare);
        char rank = '1' + rank_of(b.epSquare);
        oss << file << rank << "\n";
    }
    return oss.str();
}

bool load_fen(Board& b, const std::string& fen, std::string& error) {
    init_zobrist();

    std::istringstream iss(fen);
    std::string boardPart, stmPart, castlePart, epPart;
    int halfmove = 0, fullmove = 1;

    if (!(iss >> boardPart)) { error = "Missing board part"; return false; }

    // Clear board
    for (int i = 0; i < 64; ++i) b.squares[i] = EMPTY;

    int sq = 56; // a8
    int idx = 0;
    for (char c : boardPart) {
        if (c == '/') {
            sq -= 16; // next rank down
            idx = 0;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            int n = c - '0';
            for (int i = 0; i < n; ++i) {
                if (sq + idx >= 64) { error = "Board overflow"; return false; }
                b.squares[sq + idx] = EMPTY;
                ++idx;
            }
        } else {
            int piece = EMPTY;
            switch (c) {
            case 'P': piece = W_PAWN; break;
            case 'N': piece = W_KNIGHT; break;
            case 'B': piece = W_BISHOP; break;
            case 'R': piece = W_ROOK; break;
            case 'Q': piece = W_QUEEN; break;
            case 'K': piece = W_KING; break;
            case 'p': piece = B_PAWN; break;
            case 'n': piece = B_KNIGHT; break;
            case 'b': piece = B_BISHOP; break;
            case 'r': piece = B_ROOK; break;
            case 'q': piece = B_QUEEN; break;
            case 'k': piece = B_KING; break;
            default: error = "Unknown piece char"; return false;
            }
            if (sq + idx >= 64) { error = "Board overflow"; return false; }
            b.squares[sq + idx] = piece;
            ++idx;
        }
    }

    if (!(iss >> stmPart)) { error = "Missing side-to-move part"; return false; }
    b.sideToMove = (stmPart == "w" ? WHITE : BLACK);

    if (!(iss >> castlePart)) { error = "Missing castling part"; return false; }
    b.castlingRights = 0;
    if (castlePart != "-") {
        for (char c : castlePart) {
            if (c == 'K') b.castlingRights |= CASTLE_WHITE_K;
            else if (c == 'Q') b.castlingRights |= CASTLE_WHITE_Q;
            else if (c == 'k') b.castlingRights |= CASTLE_BLACK_K;
            else if (c == 'q') b.castlingRights |= CASTLE_BLACK_Q;
        }
    }

    if (!(iss >> epPart)) { error = "Missing ep part"; return false; }
    if (epPart == "-") {
        b.epSquare = -1;
    } else {
        if (epPart.size() != 2) { error = "Bad ep square"; return false; }
        int file = epPart[0] - 'a';
        int rank = epPart[1] - '1';
        if (!on_board(file, rank)) { error = "ep offboard"; return false; }
        b.epSquare = rank * 8 + file;
    }

    if (!(iss >> halfmove >> fullmove)) {
        b.halfmoveClock  = 0;
        b.fullmoveNumber = 1;
    } else {
        b.halfmoveClock  = halfmove;
        b.fullmoveNumber = fullmove;
    }

    recompute_hash(b);
    return true;
}

// ---------------------------------------------------------------------
// Move generation helpers
// ---------------------------------------------------------------------

static bool is_square_attacked(const Board& b, int sq, Color bySide);

static void generate_pseudo_legal_moves(const Board& b, std::vector<Move>& moves) {
    moves.clear();
    Color us = b.sideToMove;
    Color them = (us == WHITE ? BLACK : WHITE);

    auto add_move = [&](int from, int to, int promo, bool cap, bool castle, bool ep, bool dbl) {
        moves.push_back(make_move_code(from, to, promo, cap, castle, ep, dbl));
    };

    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        if (p == EMPTY) continue;
        if (color_of(p) != us) continue;

        int f = file_of(sq);
        int r = rank_of(sq);

        // Pawns
        if ((us == WHITE && p == W_PAWN) || (us == BLACK && p == B_PAWN)) {
            int dir = (us == WHITE ? 1 : -1);
            int startRank = (us == WHITE ? 1 : 6);
            int promoRank = (us == WHITE ? 6 : 1);  // rank before promotion rank

            int oneR = r + dir;
            if (on_board(f, oneR)) {
                int oneSq = oneR * 8 + f;
                if (b.squares[oneSq] == EMPTY) {
                    // quiet advance
                    if (oneR == promoRank + dir) {
                        // promotion
                        for (int promo : {1, 2, 3, 4}) {
                            add_move(sq, oneSq, promo, false, false, false, false);
                        }
                    } else {
                        // double push
                        if (r == startRank) {
                            int twoR = r + 2 * dir;
                            int twoSq = twoR * 8 + f;
                            if (on_board(f, twoR) && b.squares[twoSq] == EMPTY) {
                                add_move(sq, twoSq, 0, false, false, false, true);
                            }
                        }
                        add_move(sq, oneSq, 0, false, false, false, false);
                    }
                }
            }

            // captures (including en-passant)
            for (int df : {-1, 1}) {
                int cf = f + df;
                int cr = r + dir;
                if (!on_board(cf, cr)) continue;
                int toSq = cr * 8 + cf;
                int target = b.squares[toSq];

                bool isCap = (target != EMPTY && color_of(target) == them);
                bool isEP = (b.epSquare == toSq &&
                             target == EMPTY &&
                             b.epSquare != -1);

                if (!isCap && !isEP) continue;

                if (cr == promoRank + dir) {
                    for (int promo : {1, 2, 3, 4}) {
                        add_move(sq, toSq, promo, isCap || isEP, false, isEP, false);
                    }
                } else {
                    add_move(sq, toSq, 0, isCap || isEP, false, isEP, false);
                }
            }
        }
        // Knights
        else if (p == W_KNIGHT || p == B_KNIGHT) {
            static const int knightDeltas[8][2] = {
                { 1, 2}, { 2, 1}, {-1, 2}, {-2, 1},
                { 1,-2}, { 2,-1}, {-1,-2}, {-2,-1}
            };
            for (auto& d : knightDeltas) {
                int nf = f + d[0];
                int nr = r + d[1];
                if (!on_board(nf, nr)) continue;
                int toSq = nr * 8 + nf;
                int target = b.squares[toSq];
                if (target == EMPTY || color_of(target) == them) {
                    add_move(sq, toSq, 0, target != EMPTY, false, false, false);
                }
            }
        }
        // Bishops / Rooks / Queens
        else if (p == W_BISHOP || p == B_BISHOP ||
                 p == W_ROOK   || p == B_ROOK   ||
                 p == W_QUEEN  || p == B_QUEEN) {

            static const int bishopDirs[4][2] = {
                { 1, 1}, { 1,-1}, {-1, 1}, {-1,-1}
            };
            static const int rookDirs[4][2] = {
                { 1, 0}, {-1, 0}, { 0, 1}, { 0,-1}
            };

            auto slide = [&](const int deltas[][2], int count) {
                for (int i = 0; i < count; ++i) {
                    int df = deltas[i][0];
                    int dr = deltas[i][1];
                    int cf = f + df;
                    int cr = r + dr;
                    while (on_board(cf, cr)) {
                        int toSq = cr * 8 + cf;
                        int target = b.squares[toSq];
                        if (target == EMPTY) {
                            add_move(sq, toSq, 0, false, false, false, false);
                        } else {
                            if (color_of(target) == them) {
                                add_move(sq, toSq, 0, true, false, false, false);
                            }
                            break;
                        }
                        cf += df;
                        cr += dr;
                    }
                }
            };

            if (p == W_BISHOP || p == B_BISHOP) {
                slide(bishopDirs, 4);
            } else if (p == W_ROOK || p == B_ROOK) {
                slide(rookDirs, 4);
            } else {
                slide(bishopDirs, 4);
                slide(rookDirs, 4);
            }
        }
        // King
        else if (p == W_KING || p == B_KING) {
            static const int kingDeltas[8][2] = {
                { 1, 0}, { 1, 1}, { 0, 1}, {-1, 1},
                {-1, 0}, {-1,-1}, { 0,-1}, { 1,-1}
            };
            for (auto& d : kingDeltas) {
                int nf = f + d[0];
                int nr = r + d[1];
                if (!on_board(nf, nr)) continue;
                int toSq = nr * 8 + nf;
                int target = b.squares[toSq];
                if (target == EMPTY || color_of(target) == them) {
                    add_move(sq, toSq, 0, target != EMPTY, false, false, false);
                }
            }

            // Castling
            if (us == WHITE && r == 0 && f == 4) {
                // King side: e1g1, rook: h1f1
                if (b.castlingRights & CASTLE_WHITE_K) {
                    if (b.squares[5] == EMPTY && b.squares[6] == EMPTY) {
                        if (!is_square_attacked(b, 4, them) &&
                            !is_square_attacked(b, 5, them) &&
                            !is_square_attacked(b, 6, them)) {
                            add_move(sq, 6, 0, false, true, false, false);
                        }
                    }
                }
                // Queen side: e1c1, rook: a1d1
                if (b.castlingRights & CASTLE_WHITE_Q) {
                    if (b.squares[3] == EMPTY && b.squares[2] == EMPTY && b.squares[1] == EMPTY) {
                        if (!is_square_attacked(b, 4, them) &&
                            !is_square_attacked(b, 3, them) &&
                            !is_square_attacked(b, 2, them)) {
                            add_move(sq, 2, 0, false, true, false, false);
                        }
                    }
                }
            } else if (us == BLACK && r == 7 && f == 4) {
                // King side: e8g8
                if (b.castlingRights & CASTLE_BLACK_K) {
                    if (b.squares[61] == EMPTY && b.squares[62] == EMPTY) {
                        if (!is_square_attacked(b, 60, them) &&
                            !is_square_attacked(b, 61, them) &&
                            !is_square_attacked(b, 62, them)) {
                            add_move(sq, 62, 0, false, true, false, false);
                        }
                    }
                }
                // Queen side: e8c8
                if (b.castlingRights & CASTLE_BLACK_Q) {
                    if (b.squares[59] == EMPTY && b.squares[58] == EMPTY && b.squares[57] == EMPTY) {
                        if (!is_square_attacked(b, 60, them) &&
                            !is_square_attacked(b, 59, them) &&
                            !is_square_attacked(b, 58, them)) {
                            add_move(sq, 58, 0, false, true, false, false);
                        }
                    }
                }
            }
        }
    }
}

static bool is_square_attacked(const Board& b, int sq, Color bySide) {
    Color us = bySide;
    Color them = (us == WHITE ? BLACK : WHITE);

    int f = file_of(sq);
    int r = rank_of(sq);

    // Pawns
    if (us == WHITE) {
        int rf = r - 1;
        if (rf >= 0) {
            for (int df : {-1, 1}) {
                int cf = f + df;
                if (!on_board(cf, rf)) continue;
                int psq = rf * 8 + cf;
                if (b.squares[psq] == W_PAWN) return true;
            }
        }
    } else {
        int rf = r + 1;
        if (rf < 8) {
            for (int df : {-1, 1}) {
                int cf = f + df;
                if (!on_board(cf, rf)) continue;
                int psq = rf * 8 + cf;
                if (b.squares[psq] == B_PAWN) return true;
            }
        }
    }

    // Knights
    static const int knightDeltas[8][2] = {
        { 1, 2}, { 2, 1}, {-1, 2}, {-2, 1},
        { 1,-2}, { 2,-1}, {-1,-2}, {-2,-1}
    };
    for (auto& d : knightDeltas) {
        int nf = f + d[0];
        int nr = r + d[1];
        if (!on_board(nf, nr)) continue;
        int s = nr * 8 + nf;
        int p = b.squares[s];
        if (us == WHITE && p == W_KNIGHT) return true;
        if (us == BLACK && p == B_KNIGHT) return true;
    }

    // Bishops / Queens (diagonals)
    static const int bishopDirs[4][2] = {
        { 1, 1}, { 1,-1}, {-1, 1}, {-1,-1}
    };
    for (auto& d : bishopDirs) {
        int cf = f + d[0];
        int cr = r + d[1];
        while (on_board(cf, cr)) {
            int s2 = cr * 8 + cf;
            int p = b.squares[s2];
            if (p != EMPTY) {
                if (us == WHITE && (p == W_BISHOP || p == W_QUEEN)) return true;
                if (us == BLACK && (p == B_BISHOP || p == B_QUEEN)) return true;
                break;
            }
            cf += d[0];
            cr += d[1];
        }
    }

    // Rooks / Queens (orthogonals)
    static const int rookDirs[4][2] = {
        { 1, 0}, {-1, 0}, { 0, 1}, { 0,-1}
    };
    for (auto& d : rookDirs) {
        int cf = f + d[0];
        int cr = r + d[1];
        while (on_board(cf, cr)) {
            int s2 = cr * 8 + cf;
            int p = b.squares[s2];
            if (p != EMPTY) {
                if (us == WHITE && (p == W_ROOK || p == W_QUEEN)) return true;
                if (us == BLACK && (p == B_ROOK || p == B_QUEEN)) return true;
                break;
            }
            cf += d[0];
            cr += d[1];
        }
    }

    // King
    static const int kingDeltas[8][2] = {
        { 1, 0}, { 1, 1}, { 0, 1}, {-1, 1},
        {-1, 0}, {-1,-1}, { 0,-1}, { 1,-1}
    };
    for (auto& d : kingDeltas) {
        int nf = f + d[0];
        int nr = r + d[1];
        if (!on_board(nf, nr)) continue;
        int s2 = nr * 8 + nf;
        int p = b.squares[s2];
        if (us == WHITE && p == W_KING) return true;
        if (us == BLACK && p == B_KING) return true;
    }

    return false;
}

static bool in_check(const Board& b, Color side) {
    int kingSq = -1;
    int kingPiece = (side == WHITE ? W_KING : B_KING);
    for (int sq = 0; sq < 64; ++sq) {
        if (b.squares[sq] == kingPiece) { kingSq = sq; break; }
    }
    if (kingSq == -1) return false; // malformed, but treat as not in check
    Color enemy = (side == WHITE ? BLACK : WHITE);
    return is_square_attacked(b, kingSq, enemy);
}

// ---------------------------------------------------------------------
// Make / unmake moves and legal move list
// ---------------------------------------------------------------------

static void do_move_in_place(Board& b, Move m) {
    int from  = move_from(m);
    int to    = move_to(m);
    int promo = move_promo(m);
    bool isCap     = move_is_capture(m);
    bool isCastle  = move_is_castle(m);
    bool isEP      = move_is_ep(m);
    bool isDouble  = move_is_double(m);

    int piece  = b.squares[from];
    int target = b.squares[to];

    // Update fullmove number and halfmove clock
    if (b.sideToMove == BLACK) {
        b.fullmoveNumber++;
    }
    if (piece == W_PAWN || piece == B_PAWN || isCap || isEP) {
        b.halfmoveClock = 0;
    } else {
        b.halfmoveClock++;
    }

    b.epSquare = -1;

    // Handle special moves
    if (isCastle && (piece == W_KING || piece == B_KING)) {
        // White
        if (piece == W_KING) {
            if (to == 6) {
                // e1g1: rook h1->f1
                b.squares[4] = EMPTY;
                b.squares[6] = W_KING;
                b.squares[7] = EMPTY;
                b.squares[5] = W_ROOK;
            } else if (to == 2) {
                // e1c1: rook a1->d1
                b.squares[4] = EMPTY;
                b.squares[2] = W_KING;
                b.squares[0] = EMPTY;
                b.squares[3] = W_ROOK;
            }
            // lose white castling rights
            b.castlingRights &= ~(CASTLE_WHITE_K | CASTLE_WHITE_Q);
        } else { // Black
            if (to == 62) {
                // e8g8
                b.squares[60] = EMPTY;
                b.squares[62] = B_KING;
                b.squares[63] = EMPTY;
                b.squares[61] = B_ROOK;
            } else if (to == 58) {
                // e8c8
                b.squares[60] = EMPTY;
                b.squares[58] = B_KING;
                b.squares[56] = EMPTY;
                b.squares[59] = B_ROOK;
            }
            b.castlingRights &= ~(CASTLE_BLACK_K | CASTLE_BLACK_Q);
        }
    } else {
        // Normal / capture / promotion / ep / pawn push
        // En-passant capture
        if (isEP) {
            if (piece == W_PAWN) {
                int capSq = to - 8;
                b.squares[capSq] = EMPTY;
            } else if (piece == B_PAWN) {
                int capSq = to + 8;
                b.squares[capSq] = EMPTY;
            }
        }

        // Move piece
        b.squares[from] = EMPTY;
        b.squares[to]   = piece;

        // Promotion
        if (promo != 0 && (piece == W_PAWN || piece == B_PAWN)) {
            int newPiece = EMPTY;
            if (b.sideToMove == WHITE) {
                if (promo == 1) newPiece = W_KNIGHT;
                else if (promo == 2) newPiece = W_BISHOP;
                else if (promo == 3) newPiece = W_ROOK;
                else if (promo == 4) newPiece = W_QUEEN;
            } else {
                if (promo == 1) newPiece = B_KNIGHT;
                else if (promo == 2) newPiece = B_BISHOP;
                else if (promo == 3) newPiece = B_ROOK;
                else if (promo == 4) newPiece = B_QUEEN;
            }
            b.squares[to] = newPiece;
        }

        // Double pawn push => set ep square
        if (isDouble && (piece == W_PAWN || piece == B_PAWN)) {
            if (piece == W_PAWN) {
                b.epSquare = to - 8;
            } else {
                b.epSquare = to + 8;
            }
        }

        // Update castling rights when king or rooks move/captured
        // White king/rook
        if (piece == W_KING) {
            b.castlingRights &= ~(CASTLE_WHITE_K | CASTLE_WHITE_Q);
        }
        if (piece == W_ROOK) {
            if (from == 0) b.castlingRights &= ~CASTLE_WHITE_Q;
            if (from == 7) b.castlingRights &= ~CASTLE_WHITE_K;
        }
        if (target == W_ROOK) {
            if (to == 0) b.castlingRights &= ~CASTLE_WHITE_Q;
            if (to == 7) b.castlingRights &= ~CASTLE_WHITE_K;
        }

        // Black king/rook
        if (piece == B_KING) {
            b.castlingRights &= ~(CASTLE_BLACK_K | CASTLE_BLACK_Q);
        }
        if (piece == B_ROOK) {
            if (from == 56) b.castlingRights &= ~CASTLE_BLACK_Q;
            if (from == 63) b.castlingRights &= ~CASTLE_BLACK_K;
        }
        if (target == B_ROOK) {
            if (to == 56) b.castlingRights &= ~CASTLE_BLACK_Q;
            if (to == 63) b.castlingRights &= ~CASTLE_BLACK_K;
        }
    }

    // Switch side
    b.sideToMove = (b.sideToMove == WHITE ? BLACK : WHITE);

    // Recompute hash (simple, but safe).
    recompute_hash(b);
}

void make_move(Board& b, Move m, UndoInfo& ui) {
    ui.prev = b; // full copy of board
    do_move_in_place(b, m);
}

void unmake_move(Board& b, const UndoInfo& ui) {
    b = ui.prev;
}

static void generate_legal_moves(const Board& b, std::vector<Move>& moves) {
    moves.clear();
    std::vector<Move> pseudo;
    generate_pseudo_legal_moves(b, pseudo);

    Color us = b.sideToMove;
    Board tmp = b;
    for (Move m : pseudo) {
        tmp = b;
        do_move_in_place(tmp, m);
        if (!in_check(tmp, us)) {
            moves.push_back(m);
        }
    }
}

// ---------------------------------------------------------------------
// Perft
// ---------------------------------------------------------------------

std::uint64_t perft(Board& b, int depth) {
    if (depth == 0) return 1;

    std::vector<Move> moves;
    generate_legal_moves(b, moves);

    if (depth == 1) {
        return static_cast<std::uint64_t>(moves.size());
    }

    std::uint64_t nodes = 0;
    Board copy;
    for (Move m : moves) {
        copy = b;
        do_move_in_place(copy, m);
        nodes += perft(copy, depth - 1);
    }
    return nodes;
}

// ---------------------------------------------------------------------
// UCI move parsing / printing
// ---------------------------------------------------------------------

static int piece_for_promo_char(char c, Color side) {
    (void)side; // same mapping for both colors here
    if (c == 'n') return 1;
    if (c == 'b') return 2;
    if (c == 'r') return 3;
    if (c == 'q') return 4;
    return 0;
}

Move parse_uci_move(const Board& b, const std::string& s) {
    if (s.size() < 4) return 0;

    int fromFile = s[0] - 'a';
    int fromRank = s[1] - '1';
    int toFile   = s[2] - 'a';
    int toRank   = s[3] - '1';
    if (!on_board(fromFile, fromRank) || !on_board(toFile, toRank)) return 0;

    int from = fromRank * 8 + fromFile;
    int to   = toRank   * 8 + toFile;

    std::vector<Move> moves;
    generate_legal_moves(b, moves);
    for (Move m : moves) {
        if (move_from(m) == from && move_to(m) == to) {
            int promoType = move_promo(m);
            if (s.size() == 5) {
                int wantPromo = piece_for_promo_char(
                    std::tolower(static_cast<unsigned char>(s[4])),
                    b.sideToMove
                );
                if (wantPromo == promoType) {
                    return m;
                }
            } else {
                if (promoType == 0) return m;
            }
        }
    }
    return 0;
}

std::string move_to_uci(Move m) {
    if (!m) return "0000";
    int from = move_from(m);
    int to   = move_to(m);
    int ff = file_of(from);
    int rf = rank_of(from);
    int tf = file_of(to);
    int rt = rank_of(to);

    std::string s;
    s.push_back('a' + ff);
    s.push_back('1' + rf);
    s.push_back('a' + tf);
    s.push_back('1' + rt);

    int promo = move_promo(m);
    if (promo != 0) {
        char c = 'q';
        if (promo == 1) c = 'n';
        else if (promo == 2) c = 'b';
        else if (promo == 3) c = 'r';
        else if (promo == 4) c = 'q';
        s.push_back(c);
    }
    return s;
}

// ---------------------------------------------------------------------
// Evaluation (material + PST)
// ---------------------------------------------------------------------

static int piece_value(int p) {
    switch (p) {
    case W_PAWN:   case B_PAWN:   return 100;
    case W_KNIGHT: case B_KNIGHT: return 320;
    case W_BISHOP: case B_BISHOP: return 330;
    case W_ROOK:   case B_ROOK:   return 500;
    case W_QUEEN:  case B_QUEEN:  return 900;
    case W_KING:   case B_KING:   return 0;
    default: return 0;
    }
}

// Mild draw-avoidance; positive biases the side to move away from draws.
static int g_contempt = 20;

// very basic PSTs (same as you had before)
static const int pawn_pst[64] = {
      0,  0,  0,  0,  0,  0,  0,  0,
     50, 50, 50, 50, 50, 50, 50, 50,
     10, 10, 20, 30, 30, 20, 10, 10,
      5,  5, 10, 25, 25, 10,  5,  5,
      0,  0,  0, 20, 20,  0,  0,  0,
      5, -5,-10,  0,  0,-10, -5,  5,
      5, 10, 10,-20,-20, 10, 10,  5,
      0,  0,  0,  0,  0,  0,  0,  0
};

static const int knight_pst[64] = {
    -50,-40,-30,-30,-30,-30,-40,-50,
    -40,-20,  0,  0,  0,  0,-20,-40,
    -30,  0, 10, 15, 15, 10,  0,-30,
    -30,  5, 15, 20, 20, 15,  5,-30,
    -30,  0, 15, 20, 20, 15,  0,-30,
    -30,  5, 10, 15, 15, 10,  5,-30,
    -40,-20,  0,  5,  5,  0,-20,-40,
    -50,-40,-30,-30,-30,-30,-40,-50
};

static const int bishop_pst[64] = {
    -20,-10,-10,-10,-10,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5, 10, 10,  5,  0,-10,
    -10,  5,  5, 10, 10,  5,  5,-10,
    -10,  0, 10, 10, 10, 10,  0,-10,
    -10, 10, 10, 10, 10, 10, 10,-10,
    -10,  5,  0,  0,  0,  0,  5,-10,
    -20,-10,-10,-10,-10,-10,-10,-20
};

static const int rook_pst[64] = {
      0,  0,  0,  0,  0,  0,  0,  0,
      5, 10, 10, 10, 10, 10, 10,  5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
      0,  0,  0,  5,  5,  0,  0,  0
};

static const int queen_pst[64] = {
    -20,-10,-10, -5, -5,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5,  5,  5,  5,  0,-10,
     -5,  0,  5,  5,  5,  5,  0, -5,
      0,  0,  5,  5,  5,  5,  0, -5,
    -10,  5,  5,  5,  5,  5,  0,-10,
    -10,  0,  5,  0,  0,  0,  0,-10,
    -20,-10,-10, -5, -5,-10,-10,-20
};

static const int king_pst[64] = {
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -20,-30,-30,-40,-40,-30,-30,-20,
    -10,-20,-20,-20,-20,-20,-20,-10,
     20, 20,  0,  0,  0,  0, 20, 20,
     20, 30, 10,  0,  0, 10, 30, 20
};

static const int king_pst_eg[64] = {
     -5,  0,  0,  0,  0,  0,  0, -5,
      0,  5,  5,  5,  5,  5,  5,  0,
      0,  5, 10, 10, 10, 10,  5,  0,
      0,  5, 10, 15, 15, 10,  5,  0,
      0,  5, 10, 15, 15, 10,  5,  0,
      0,  5, 10, 10, 10, 10,  5,  0,
      0,  5,  5,  5,  5,  5,  5,  0,
     -5,  0,  0,  0,  0,  0,  0, -5
};

static const int king_attack_weight[6] = { 0, 6, 12, 12, 20, 0 }; // P,N,B,R,Q (K ignored)
static const int king_danger_table[64] = {
      0,   0,   0,   0,   5,  10,  15,  20,
     25,  30,  35,  40,  42,  44,  46,  48,
     50,  55,  60,  65,  68,  71,  74,  77,
     80,  84,  88,  92,  96, 100, 105, 110,
    115, 120, 126, 132, 138, 145, 152, 160,
    168, 176, 184, 193, 202, 211, 220, 229,
    238, 247, 256, 265, 274, 283, 292, 300,
    308, 316, 324, 332, 340, 348, 356, 364
};

// Tunable evaluation parameters (defaults = current hand tuning)
struct EvalParams {
    // King safety
    int kingStormSlope      = 8;
    int kingStormExtra      = 6;
    int kingOpenFileOpp     = 20;
    int kingOpenFileEmpty   = 34;
    int kingDefenderNear    = 4;
    int castledPawnPush     = 6;
    int uncastledPenalty    = 20;
    // Pawn structure
    int doubledPawnPenalty  = 12;
    int isolatedPawnPenalty = 15;
    int backwardPawnPenalty = 12;
    int spaceBonus          = 4;
    int passedBonus[8]      = { 0, 15, 25, 45, 70, 110, 160, 0 };
    int passedBlockPenalty  = 15;
    int passedSupportBonus  = 10;
    int connectedPasser     = 12;
    // Outposts / tropism
    int knightOutpost       = 10;
    int knightTropismNear   = 6;
    int bishopTropismNear   = 5;
    int queenTropismNear    = 8;
    // Bishop pair
    int bpOpen              = 40;
    int bpEnd               = 25;
    // Tempo
    int tempo               = 10;
    // Trade when ahead
    int tradeMinLead        = 150;
    int tradeDiv            = 30;
};
static EvalParams g_evalParams;

// Tunable search parameters (safe to adjust via tuner)
struct SearchParams {
    int lmrFactorNum = 22;  // numerator for LMR reduction scaling (higher = more reduction)
    int lmrFactorDen = 10;  // denominator
    int futilityBase = 60;  // base futility margin per ply
    int futilitySlope= 30;  // extra per depth
    int nullMoveR    = 2;   // null-move reduction
};
static SearchParams g_searchParams;

// Optional tuner hook: override params from tune_params.h if present
#ifdef HAVE_TUNE_PARAMS
void apply_tune_params(EvalParams& e, SearchParams& s);
#include "tune_params.h"
#endif

int evaluate(const Board& b) {
    // If NNUE is enabled and ready, try it first.
    int nnScore = 0;
    if (nnue_enabled() && nnue_ready()) {
        if (nnue_evaluate(b, nnScore)) {
            return nnScore;
        }
    }

    int score = 0;
#ifdef HAVE_TUNE_PARAMS
    apply_tune_params(g_evalParams, g_searchParams);
#endif
    int whiteMaterial = 0, blackMaterial = 0;
    int whiteBishops = 0, blackBishops = 0;
    int whitePawnsPerFile[8] = {0}, blackPawnsPerFile[8] = {0};
    int whitePawnsLight = 0, whitePawnsDark = 0;
    int blackPawnsLight = 0, blackPawnsDark = 0;
    int whiteLightBishops = 0, whiteDarkBishops = 0;
    int blackLightBishops = 0, blackDarkBishops = 0;
    int kingSq[2] = { -1, -1 };
    int phase = 0;
    int kingAttackUnits[2] = {0, 0};

    // Total pieces on board (for TB/complexity heuristics)
    int pcount = 0;
    for (int sq = 0; sq < 64; ++sq) {
        if (b.squares[sq] != EMPTY) ++pcount;
    }

    static const int knight_dirs[8][2] = { {1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2} };
    static const int bishop_dirs[4][2] = { {1,1},{1,-1},{-1,1},{-1,-1} };
    static const int rook_dirs[4][2]   = { {1,0},{-1,0},{0,1},{0,-1} };

    auto mobility_count = [&](int sq, const int dirs[][2], int n, bool slider, Color side) {
        int f = file_of(sq);
        int r = rank_of(sq);
        int count = 0;
        for (int i = 0; i < n; ++i) {
            int df = dirs[i][0], dr = dirs[i][1];
            int nf = f + df, nr = r + dr;
            while (on_board(nf, nr)) {
                int tp = b.squares[nr * 8 + nf];
                if ((side == WHITE && tp > 0) || (side == BLACK && tp < 0)) break;
                ++count;
                if (tp != EMPTY || !slider) break;
                nf += df; nr += dr;
            }
        }
        return count;
    };

    // Game phase (0 = endgame, phaseMax = opening)
    static const int piecePhase[7] = { 0, 0, 1, 1, 2, 4, 0 }; // NONE, P, N, B, R, Q, K
    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        int absP = std::abs(p);
        if (absP >= 0 && absP <= 6) phase += piecePhase[absP];
    }
    const int phaseMax = 24;
    if (phase > phaseMax) phase = phaseMax;
    auto scale_phase = [&](int mid, int end) {
        return (mid * phase + end * (phaseMax - phase)) / phaseMax;
    };

    auto is_passed = [&](int sq, Color side) {
        int f = file_of(sq);
        int r = rank_of(sq);
        int dir = (side == WHITE ? 1 : -1);
        for (int rf = r + dir; rf >= 0 && rf < 8; rf += dir) {
            for (int df = -1; df <= 1; ++df) {
                int cf = f + df;
                if (cf < 0 || cf > 7) continue;
                int tsq = rf * 8 + cf;
                int tp = b.squares[tsq];
                if (tp == EMPTY) continue;
                if (side == WHITE && tp == B_PAWN) return false;
                if (side == BLACK && tp == W_PAWN) return false;
            }
        }
        return true;
    };
    auto is_candidate = [&](int sq, Color side) {
        int f = file_of(sq);
        int r = rank_of(sq);
        int dir = (side == WHITE ? 1 : -1);
        int ahead = r + dir;
        if (ahead < 0 || ahead > 7) return false;
        // No enemy pawns directly ahead and adjacent two ranks up
        for (int rr = ahead; rr != ahead + dir * 2 && rr >= 0 && rr < 8; rr += dir) {
            for (int df = -1; df <= 1; ++df) {
                int cf = f + df;
                if (cf < 0 || cf > 7) continue;
                int tsq = rr * 8 + cf;
                int tp = b.squares[tsq];
                if (side == WHITE && tp == B_PAWN) return false;
                if (side == BLACK && tp == W_PAWN) return false;
            }
        }
        return true;
    };

    auto knight_outpost_bonus = [&](int sq, Color side) {
        int f = file_of(sq);
        int r = rank_of(sq);
        if (side == WHITE && r < 3) return 0;
        if (side == BLACK && r > 4) return 0;
        for (int df = -1; df <= 1; df += 2) {
            int cf = f + df;
            if (cf < 0 || cf > 7) continue;
            for (int rr = r + (side == WHITE ? 1 : -1); rr >= 0 && rr < 8; rr += (side == WHITE ? 1 : -1)) {
                int tp = b.squares[rr * 8 + cf];
                if (tp == EMPTY) continue;
                if ((side == WHITE && tp == B_PAWN) || (side == BLACK && tp == W_PAWN)) {
                    return 0;
                }
                break;
            }
        }
        return g_evalParams.knightOutpost;
    };

    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        if (p == EMPTY) continue;

        if (p > 0) whiteMaterial += piece_value(p); else blackMaterial += piece_value(-p);

        int base = piece_value(p);
        int pst  = 0;
        int r = rank_of(sq);
        int f = file_of(sq);
        int idxWhite = r * 8 + f;
        int idxBlack = (7 - r) * 8 + f; // mirrored for black

        switch (p) {
        case W_PAWN:   pst = pawn_pst[idxWhite]; break;
        case B_PAWN:   pst = -pawn_pst[idxBlack]; break;
        case W_KNIGHT: pst = knight_pst[idxWhite]; break;
        case B_KNIGHT: pst = -knight_pst[idxBlack]; break;
        case W_BISHOP: pst = bishop_pst[idxWhite]; break;
        case B_BISHOP: pst = -bishop_pst[idxBlack]; break;
        case W_ROOK:   pst = rook_pst[idxWhite]; break;
        case B_ROOK:   pst = -rook_pst[idxBlack]; break;
        case W_QUEEN:  pst = queen_pst[idxWhite]; break;
        case B_QUEEN:  pst = -queen_pst[idxBlack]; break;
        case W_KING: {
            int mid = king_pst[idxWhite];
            int eg  = king_pst_eg[idxWhite];
            pst = (mid * phase + eg * (phaseMax - phase)) / phaseMax;
            break;
        }
        case B_KING: {
            int mid = -king_pst[idxBlack];
            int eg  = -king_pst_eg[idxBlack];
            pst = (mid * phase + eg * (phaseMax - phase)) / phaseMax;
            break;
        }
        }

        if (p == W_BISHOP) ++whiteBishops;
        if (p == B_BISHOP) ++blackBishops;
        if (p == W_PAWN) {
            ++whitePawnsPerFile[file_of(sq)];
            if ((f + r) % 2 == 0) ++whitePawnsLight; else ++whitePawnsDark;
        }
        if (p == B_PAWN) {
            ++blackPawnsPerFile[file_of(sq)];
            if ((f + r) % 2 == 0) ++blackPawnsLight; else ++blackPawnsDark;
        }
        if (p == W_KING) kingSq[WHITE] = sq;
        if (p == B_KING) kingSq[BLACK] = sq;
        if (p == W_BISHOP) ((f + r) % 2 == 0 ? ++whiteLightBishops : ++whiteDarkBishops);
        if (p == B_BISHOP) ((f + r) % 2 == 0 ? ++blackLightBishops : ++blackDarkBishops);

        // Mobility + outposts + king tropism for non-pawns
        if (p == W_KNIGHT || p == B_KNIGHT) {
            int mob = mobility_count(sq, knight_dirs, 8, false, (p > 0 ? WHITE : BLACK));
            int mobScore = mob * scale_phase(5, 3);
            int outpost = knight_outpost_bonus(sq, (p > 0 ? WHITE : BLACK));
            int trop = 0;
            int enemyKsq = (p > 0 ? kingSq[BLACK] : kingSq[WHITE]);
            if (enemyKsq != -1) {
                int dist = std::abs(file_of(enemyKsq) - f) + std::abs(rank_of(enemyKsq) - r);
                if (dist <= 3) trop = g_evalParams.knightTropismNear;
                if (dist <= 2) kingAttackUnits[p > 0 ? WHITE : BLACK] += king_attack_weight[2];
            }
            score += (p > 0 ? mobScore + outpost + trop : -mobScore - outpost - trop);
        } else if (p == W_BISHOP || p == B_BISHOP) {
            int mob = mobility_count(sq, bishop_dirs, 4, true, (p > 0 ? WHITE : BLACK));
            int mobScore = mob * scale_phase(6, 4);
            int enemyKsq = (p > 0 ? kingSq[BLACK] : kingSq[WHITE]);
            int trop = 0;
            if (enemyKsq != -1) {
                int dist = std::max(std::abs(file_of(enemyKsq) - f), std::abs(rank_of(enemyKsq) - r));
                if (dist <= 3) trop = g_evalParams.bishopTropismNear;
                if (dist <= 2) kingAttackUnits[p > 0 ? WHITE : BLACK] += king_attack_weight[3];
            }
            score += (p > 0 ? mobScore + trop : -mobScore - trop);
        } else if (p == W_ROOK || p == B_ROOK) {
            int mob = mobility_count(sq, rook_dirs, 4, true, (p > 0 ? WHITE : BLACK));
            int mobScore = mob * scale_phase(3, 5);
            score += (p > 0 ? mobScore : -mobScore);
        } else if (p == W_QUEEN || p == B_QUEEN) {
            int mob = mobility_count(sq, knight_dirs, 8, false, (p > 0 ? WHITE : BLACK)) +
                      mobility_count(sq, bishop_dirs, 4, true, (p > 0 ? WHITE : BLACK)) +
                      mobility_count(sq, rook_dirs, 4, true, (p > 0 ? WHITE : BLACK));
            int mobScore = mob * scale_phase(2, 3);
            int enemyKsq = (p > 0 ? kingSq[BLACK] : kingSq[WHITE]);
            int trop = 0;
            if (enemyKsq != -1) {
                int dist = std::max(std::abs(file_of(enemyKsq) - f), std::abs(rank_of(enemyKsq) - r));
                if (dist <= 3) trop = g_evalParams.queenTropismNear;
                if (dist <= 2) kingAttackUnits[p > 0 ? WHITE : BLACK] += king_attack_weight[4];
            }
            score += (p > 0 ? mobScore + trop : -mobScore - trop);
        }

        if (p > 0) score += base + pst;
        else       score -= base + pst;
    }

    // Bishop pair (scaled by phase)
    auto bishop_pair_bonus = [&](int phaseVal) {
        int op = (g_evalParams.bpOpen * phaseVal + g_evalParams.bpEnd * (phaseMax - phaseVal)) / phaseMax;
        return op;
    };
    if (whiteBishops >= 2) score += bishop_pair_bonus(phase);
    if (blackBishops >= 2) score -= bishop_pair_bonus(phase);

    // Encourage trading when ahead materially
    int materialDiff = whiteMaterial - blackMaterial;
    if (std::abs(materialDiff) > g_evalParams.tradeMinLead) {
        score += materialDiff / g_evalParams.tradeDiv; // small nudge
    }
    // Extra nudge to simplify into TB range when ahead and few pieces remain
    if (pcount <= 6 && materialDiff > 0) {
        score += materialDiff / 80;
    }

    // Passed pawns (scaled)
    auto king_distance = [&](Color side, int targetSq) {
        int ks = kingSq[side];
        if (ks == -1) return 8;
        int df = std::abs(file_of(ks) - file_of(targetSq));
        int dr = std::abs(rank_of(ks) - rank_of(targetSq));
        return df + dr;
    };
    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        if (p == W_PAWN && is_passed(sq, WHITE)) {
            int r = rank_of(sq);
            int bonus = g_evalParams.passedBonus[r];
            int ahead = sq + 8;
            if (ahead < 64 && b.squares[ahead] != EMPTY) bonus -= g_evalParams.passedBlockPenalty;
            int behind = sq - 8;
            if (behind >= 0 && b.squares[behind] == W_PAWN) bonus += g_evalParams.passedSupportBonus;
            // Rook behind passer
            for (int rr = sq - 8; rr >= 0; rr -= 8) {
                if (b.squares[rr] == W_ROOK) { bonus += 15; break; }
                if (b.squares[rr] != EMPTY) break;
            }
            // Blockers
            for (int rr = r + 1; rr < 8; ++rr) {
                int tsq = rr * 8 + file_of(sq);
                if (b.squares[tsq] != EMPTY) { bonus -= g_evalParams.passedBlockPenalty; break; }
            }
            int qs = (sq % 8) + 56;
            int ownK = king_distance(WHITE, qs);
            int oppK = king_distance(BLACK, qs);
            if (ownK + 1 < oppK) bonus += (oppK - ownK) * 6;
            else if (oppK + 1 < ownK) bonus -= 8;
            int ek = kingSq[BLACK];
            if (ek != -1 && file_of(ek) == file_of(sq) && rank_of(ek) > rank_of(sq)) bonus -= 12;
            score += bonus;
            // Connected passed
            int f = file_of(sq);
            for (int df = -1; df <= 1; df += 2) {
                int cf = f + df;
                int cr = r;
                if (cf >= 0 && cf < 8) {
                    int csq = cr * 8 + cf;
                    if (b.squares[csq] == W_PAWN && is_passed(csq, WHITE)) {
                        score += g_evalParams.connectedPasser;
                    }
                }
            }
        } else if (p == W_PAWN && is_candidate(sq, WHITE)) {
            score += g_evalParams.connectedPasser; // reuse as candidate bonus
        } else if (p == B_PAWN && is_passed(sq, BLACK)) {
            int r = 7 - rank_of(sq);
            int bonus = g_evalParams.passedBonus[r];
            int ahead = sq - 8;
            if (ahead >= 0 && b.squares[ahead] != EMPTY) bonus -= g_evalParams.passedBlockPenalty;
            int behind = sq + 8;
            if (behind < 64 && b.squares[behind] == B_PAWN) bonus += g_evalParams.passedSupportBonus;
            for (int rr = sq + 8; rr < 64; rr += 8) {
                if (b.squares[rr] == B_ROOK) { bonus += 15; break; }
                if (b.squares[rr] != EMPTY) break;
            }
            for (int rr = r - 1; rr >= 0; --rr) {
                int tsq = rr * 8 + file_of(sq);
                if (b.squares[tsq] != EMPTY) { bonus -= g_evalParams.passedBlockPenalty; break; }
            }
            int qs = (sq % 8);
            int ownK = king_distance(BLACK, qs);
            int oppK = king_distance(WHITE, qs);
            if (ownK + 1 < oppK) bonus += (oppK - ownK) * 6;
            else if (oppK + 1 < ownK) bonus -= 8;
            int ek = kingSq[WHITE];
            if (ek != -1 && file_of(ek) == file_of(sq) && rank_of(ek) < rank_of(sq)) bonus -= 12;
            score -= bonus;
            // Connected passed
            int f = file_of(sq);
            for (int df = -1; df <= 1; df += 2) {
                int cf = f + df;
                int cr = 7 - r;
                if (cf >= 0 && cf < 8) {
                    int csq = (7 - cr) * 8 + cf;
                    if (b.squares[csq] == B_PAWN && is_passed(csq, BLACK)) {
                        score -= g_evalParams.connectedPasser;
                    }
                }
            }
        } else if (p == B_PAWN && is_candidate(sq, BLACK)) {
            score -= g_evalParams.connectedPasser;
        }
    }

    // Backward pawn penalties (simple)
    auto backward = [&](int f, Color side) {
        int dir = (side == WHITE ? 1 : -1);
        int startR = (side == WHITE ? 1 : 6);
        for (int r = (side == WHITE ? 1 : 6); r >= 0 && r < 8; r += dir) {
            int sq = r * 8 + f;
            int p = b.squares[sq];
            if ((side == WHITE && p != W_PAWN) || (side == BLACK && p != B_PAWN)) continue;
            bool support = false;
            for (int df = -1; df <= 1; df += 2) {
                int cf = f + df;
                if (cf < 0 || cf > 7) continue;
                for (int rr = r - dir; rr >= 0 && rr < 8; rr -= dir) {
                    int tsq = rr * 8 + cf;
                    int tp = b.squares[tsq];
                    if (tp == EMPTY) continue;
                    if (side == WHITE && tp == W_PAWN) support = true;
                    if (side == BLACK && tp == B_PAWN) support = true;
                    break;
                }
            }
            if (support) return 0;
            // Blocked by enemy pawn on same file ahead
            int front = sq + dir * 8;
            if (front >= 0 && front < 64) {
                int tp = b.squares[front];
                if ((side == WHITE && tp == B_PAWN) || (side == BLACK && tp == W_PAWN)) {
                    return 12;
                }
            }
        }
        return 0;
    };
    for (int f = 0; f < 8; ++f) {
        score -= backward(f, WHITE);
        score += backward(f, BLACK);
    }

    // Space bonus: pawns advanced in central files
    for (int f = 2; f <= 5; ++f) {
        for (int r = 3; r <= 5; ++r) {
            int sq = r * 8 + f;
            if (b.squares[sq] == W_PAWN) score += g_evalParams.spaceBonus;
            if (b.squares[sq] == B_PAWN) score -= g_evalParams.spaceBonus;
        }
    }

    // Pawn structure: doubled/isolated penalties
    for (int f = 0; f < 8; ++f) {
        if (whitePawnsPerFile[f] > 1) score -= g_evalParams.doubledPawnPenalty * (whitePawnsPerFile[f] - 1);
        if (blackPawnsPerFile[f] > 1) score += g_evalParams.doubledPawnPenalty * (blackPawnsPerFile[f] - 1);
        bool whiteIso = whitePawnsPerFile[f] > 0 &&
                        ((f == 0 || whitePawnsPerFile[f-1] == 0) &&
                         (f == 7 || whitePawnsPerFile[f+1] == 0));
        bool blackIso = blackPawnsPerFile[f] > 0 &&
                        ((f == 0 || blackPawnsPerFile[f-1] == 0) &&
                         (f == 7 || blackPawnsPerFile[f+1] == 0));
        if (whiteIso) score -= g_evalParams.isolatedPawnPenalty;
        if (blackIso) score += g_evalParams.isolatedPawnPenalty;
    }

    // Rooks on open/semi-open files
    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        if (p == W_ROOK || p == B_ROOK) {
            int f = file_of(sq);
            bool ownPawn = (p == W_ROOK) ? (whitePawnsPerFile[f] > 0) : (blackPawnsPerFile[f] > 0);
            bool oppPawn = (p == W_ROOK) ? (blackPawnsPerFile[f] > 0) : (whitePawnsPerFile[f] > 0);
            int bonus = 0;
            if (!ownPawn && !oppPawn) bonus = 20; // open file
            else if (!ownPawn && oppPawn) bonus = 10; // semi-open
            // Rook on 7th rank
            int r = rank_of(sq);
            if ((p == W_ROOK && r == 6) || (p == B_ROOK && r == 1)) bonus += 12;
            if (p == W_ROOK) score += bonus; else score -= bonus;
        }
        if (p == W_QUEEN || p == B_QUEEN) {
            int f = file_of(sq);
            bool ownPawn = (p == W_QUEEN) ? (whitePawnsPerFile[f] > 0) : (blackPawnsPerFile[f] > 0);
            bool oppPawn = (p == W_QUEEN) ? (blackPawnsPerFile[f] > 0) : (whitePawnsPerFile[f] > 0);
            if (!ownPawn && !oppPawn) {
                if (p == W_QUEEN) score += 6; else score -= 6;
            }
            // Avoid queen alone on a truly open king file when opposing heavy pieces contest it
            bool enemyHeavy = false;
            for (int r2 = 0; r2 < 8; ++r2) {
                int tp = b.squares[r2 * 8 + f];
                if ((p == W_QUEEN && (tp == B_ROOK || tp == B_QUEEN)) ||
                    (p == B_QUEEN && (tp == W_ROOK || tp == W_QUEEN))) {
                    enemyHeavy = true; break;
                }
            }
            if (!ownPawn && oppPawn && enemyHeavy) {
                if (p == W_QUEEN) score -= 4; else score += 4;
            }
        }
    }

    // Bad bishop penalties (pawns on same color)
    if (whiteLightBishops) score -= 3 * whitePawnsLight;
    if (whiteDarkBishops)  score -= 3 * whitePawnsDark;
    if (blackLightBishops) score += 3 * blackPawnsLight;
    if (blackDarkBishops)  score += 3 * blackPawnsDark;

    // King safety: penalize missing pawn shield/open files around king and account for enemy activity
    auto king_pawn_storm_penalty = [&](Color side) {
        int ksq = kingSq[side];
        if (ksq == -1) return 0;
        int kf = file_of(ksq);
        int kr = rank_of(ksq);
        bool kingSide = (kf >= 4); // assume usual castling side
        int files[3];
        if (kingSide) { files[0] = 5; files[1] = 6; files[2] = 7; }
        else          { files[0] = 0; files[1] = 1; files[2] = 2; }
        int penalty = 0;
        for (int i = 0; i < 3; ++i) {
            int f = files[i];
            int dir = (side == WHITE ? 1 : -1);
            int crest = (side == WHITE ? kr + 1 : kr - 1);
            for (int r = 0; r < 8; ++r) {
                int sq = r * 8 + f;
                int p = b.squares[sq];
                if ((side == WHITE && p != W_PAWN) || (side == BLACK && p != B_PAWN)) continue;
                int dist = (side == WHITE ? r - crest : crest - r);
                if (dist > 0) {
                    // Penalize pawns flung well past the king shield
                    penalty += g_evalParams.kingStormSlope * dist;
                    if (dist >= 2) penalty += g_evalParams.kingStormExtra;
                }
            }
        }
        return penalty;
    };

    auto pawn_shield_penalty = [&](Color side) {
        int ksq = kingSq[side];
        if (ksq == -1) return 0;
        int kf = file_of(ksq);
        int kr = rank_of(ksq);
        int dir = (side == WHITE ? 1 : -1);
        int penalty = 0;
        for (int df = -1; df <= 1; ++df) {
            int cf = kf + df;
            if (cf < 0 || cf > 7) continue;
            bool shield1 = false, shield2 = false;
            int rr1 = kr + dir;
            int rr2 = kr + 2 * dir;
            if (rr1 >= 0 && rr1 < 8) {
                int tp = b.squares[rr1 * 8 + cf];
                if ((side == WHITE && tp == W_PAWN) || (side == BLACK && tp == B_PAWN)) shield1 = true;
            }
            if (rr2 >= 0 && rr2 < 8) {
                int tp = b.squares[rr2 * 8 + cf];
                if ((side == WHITE && tp == W_PAWN) || (side == BLACK && tp == B_PAWN)) shield2 = true;
            }
            if (!shield1) penalty += 10;
            if (!shield1 && !shield2) penalty += 6;
        }
        return penalty;
    };
    auto king_open_file_penalty = [&](Color side) {
        int ksq = kingSq[side];
        if (ksq == -1) return 0;
        int kf = file_of(ksq);
        int penalty = 0;
        for (int df = -1; df <= 1; ++df) {
            int cf = kf + df;
            if (cf < 0 || cf > 7) continue;
            bool ownPawn = (side == WHITE ? whitePawnsPerFile[cf] : blackPawnsPerFile[cf]) > 0;
            bool oppPawn = (side == WHITE ? blackPawnsPerFile[cf] : whitePawnsPerFile[cf]) > 0;
            if (!ownPawn) penalty += oppPawn ? g_evalParams.kingOpenFileOpp : g_evalParams.kingOpenFileEmpty;
            int heavyHit = 0;
            for (int r = 0; r < 8; ++r) {
                int tp = b.squares[r * 8 + cf];
                if ((side == WHITE && (tp == B_ROOK || tp == B_QUEEN)) ||
                    (side == BLACK && (tp == W_ROOK || tp == W_QUEEN))) {
                    heavyHit = 1;
                    break;
                }
            }
            if (!ownPawn && heavyHit) penalty += 6;
        }
        return penalty;
    };
    auto king_defender_bonus = [&](Color side) {
        int ksq = kingSq[side];
        if (ksq == -1) return 0;
        int kf = file_of(ksq), kr = rank_of(ksq);
        int bonus = 0;
        for (int sq = 0; sq < 64; ++sq) {
            int p = b.squares[sq];
            if (p == EMPTY) continue;
            if ((side == WHITE && p < 0) || (side == BLACK && p > 0)) continue;
            int pt = std::abs(p);
            if (pt == W_PAWN || pt == W_KING) continue;
            int dist = std::abs(file_of(sq) - kf) + std::abs(rank_of(sq) - kr);
            if (dist <= 2) bonus += g_evalParams.kingDefenderNear; // small, stacks up
        }
        return bonus;
    };
    auto king_danger = [&](Color toMove) {
        Color enemy = (toMove == WHITE ? BLACK : WHITE);
        int ksq = kingSq[enemy];
        if (ksq == -1) return 0;
        int kf = file_of(ksq);
        int kr = rank_of(ksq);
        int danger = 0;
        for (int sq = 0; sq < 64; ++sq) {
            int p = b.squares[sq];
            if (p == EMPTY) continue;
            if ((toMove == WHITE && p < 0) || (toMove == BLACK && p > 0)) continue;
            int distTaxi = std::abs(file_of(sq) - kf) + std::abs(rank_of(sq) - kr);
            if (distTaxi <= 3) {
                int idx = std::abs(p);
                int w = 0;
                if (idx >= 1 && idx <= 5) w = king_attack_weight[idx];
                danger += w;
            }
            // bonus for rook/queen on open/half-open around king
            if ((p == W_ROOK || p == B_ROOK || p == W_QUEEN || p == B_QUEEN) && distTaxi <= 2) {
                danger += 6;
            }
        }
        int cover = pawn_shield_penalty(enemy) + king_open_file_penalty(enemy);
        int scaled = std::max(0, danger * 2 - cover);
        // scale by phase: more weight midgame
        scaled = (scaled * phase + scaled / 4 * (phaseMax - phase)) / phaseMax;
        return scaled;
    };

    score -= king_pawn_storm_penalty(WHITE);
    score += king_pawn_storm_penalty(BLACK);
    score -= pawn_shield_penalty(WHITE);
    score += pawn_shield_penalty(BLACK);
    score -= king_open_file_penalty(WHITE);
    score += king_open_file_penalty(BLACK);
    score += king_defender_bonus(WHITE);
    score -= king_defender_bonus(BLACK);
    // Extra penalty for advancing king-wing pawns when castled
    auto castled_pawn_push_penalty = [&](Color side) {
        int ksq = kingSq[side];
        if (ksq == -1) return 0;
        int penalty = 0;
        if ((side == WHITE && ksq == 6) || (side == BLACK && ksq == 62)) {
            // Kingside castled
            int pawns[] = {5,6,7};
            for (int f : pawns) {
                int sq = (side == WHITE ?  (rank_of(ksq)+1) * 8 + f : (rank_of(ksq)-1) * 8 + f);
                for (int r = 0; r < 8; ++r) {
                    int s = r * 8 + f;
                    int p = b.squares[s];
                    if ((side == WHITE && p == W_PAWN) || (side == BLACK && p == B_PAWN)) {
                        int dist = std::abs(rank_of(s) - rank_of(ksq));
                        if (dist >= 2) penalty += g_evalParams.castledPawnPush;
                        break;
                    }
                }
            }
        }
        if ((side == WHITE && ksq == 2) || (side == BLACK && ksq == 58)) {
            // Queenside castled
            int pawns[] = {0,1,2};
            for (int f : pawns) {
                for (int r = 0; r < 8; ++r) {
                    int s = r * 8 + f;
                    int p = b.squares[s];
                    if ((side == WHITE && p == W_PAWN) || (side == BLACK && p == B_PAWN)) {
                        int dist = std::abs(rank_of(s) - rank_of(ksq));
                        if (dist >= 2) penalty += g_evalParams.castledPawnPush;
                        break;
                    }
                }
            }
        }
        return penalty;
    };
    score -= castled_pawn_push_penalty(WHITE);
    score += castled_pawn_push_penalty(BLACK);
    // King danger uses accumulated attack units
    int kdW = kingAttackUnits[WHITE];
    int kdB = kingAttackUnits[BLACK];
    if (kdB > 0) {
        int idx = std::min<int>(kdB, 63);
        score += king_danger_table[idx];
    }
    if (kdW > 0) {
        int idx = std::min<int>(kdW, 63);
        score -= king_danger_table[idx];
    }

    // Penalize lingering uncastled kings in middlegame
    if (phase >= 12) {
        if (kingSq[WHITE] == 4 && (b.castlingRights & (CASTLE_WHITE_K | CASTLE_WHITE_Q))) score -= g_evalParams.uncastledPenalty;
        if (kingSq[BLACK] == 60 && (b.castlingRights & (CASTLE_BLACK_K | CASTLE_BLACK_Q))) score += g_evalParams.uncastledPenalty;
    }

    // Tiny tempo bonus
    if (b.sideToMove == WHITE) score += g_evalParams.tempo;
    else                       score -= g_evalParams.tempo;

    return score;
}

// ---------------------------------------------------------------------
// Search with transposition table
// ---------------------------------------------------------------------

static const int INF = 1000000;

static int quiesce(Board& b, int alpha, int beta, int ply);

static const int MAX_PLY = 128;
static std::array<std::array<std::array<int, 64>, 64>, 2> g_history{}; // side, from, to
static std::array<std::array<Move, 2>, MAX_PLY> g_killers{}; // two killers per ply
static bool g_timeAbortEnabled = false;
static std::chrono::steady_clock::time_point g_timeAbortPoint;
static std::array<std::uint64_t, MAX_PLY> g_stackKeys{};
static std::array<std::array<Move, 64>, 2> g_counterMoves{}; // side, from-square -> best reply
static std::array<std::array<std::array<int, 64>, 6>, 2> g_captureHistory{}; // side, victimType(0..5), to

struct TTEntry {
    std::uint64_t key = 0;
    int depth = -1;
    int score = 0;
    Move bestMove = 0;
    char flag = 0; // 0 = exact, 1 = lower bound, 2 = upper bound
    std::uint8_t age = 0;
    std::uint8_t pad[3] = {0, 0, 0};
};

struct TTBucket {
    TTEntry e[2];
};

static std::vector<TTEntry> g_tt;
static std::size_t          g_ttMask = 0;  // size-1, power of two
static std::uint8_t         g_ttGeneration = 0;

void engine_set_hash_mb(int mb) {
    if (mb < 1) mb = 1;
    if (mb > 2048) mb = 2048;

    std::size_t bytes = static_cast<std::size_t>(mb) * 1024ull * 1024ull;
    std::size_t entrySize = sizeof(TTEntry);
    std::size_t nEntries = 2; // keep even for 2-way buckets
    while ((nEntries * entrySize) < bytes && nEntries < (1ull << 30)) {
        nEntries <<= 1;
    }
    if (nEntries % 2) nEntries++;

    g_tt.assign(nEntries, TTEntry());
    g_ttMask = nEntries - 1;
}

void engine_new_game() {
    g_ttGeneration++;
    if (!g_tt.empty()) {
        std::fill(g_tt.begin(), g_tt.end(), TTEntry());
    }
    for (auto& s : g_history) {
        for (auto& fromTo : s) {
            fromTo.fill(0);
        }
    }
    for (auto& k : g_killers) {
        k[0] = k[1] = 0;
    }
    for (auto& cm : g_counterMoves) {
        cm.fill(0);
    }
    for (auto& side : g_captureHistory) {
        for (auto& vt : side) {
            vt.fill(0);
        }
    }
}

void engine_set_contempt(int cp) {
    g_contempt = cp;
}

static int piece_count(const Board& b) {
    int cnt = 0;
    for (int p : b.squares) {
        if (p != EMPTY) ++cnt;
    }
    return cnt;
}

static bool has_non_pawn_material(const Board& b, Color side) {
    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        if (p == EMPTY) continue;
        if (color_of(p) != side) continue;
        int ap = std::abs(p);
        if (ap != W_PAWN && ap != W_KING) return true;
    }
    return false;
}

static bool is_insufficient_material(const Board& b) {
    int whiteNonKing = 0, blackNonKing = 0;
    int whiteBishops = 0, blackBishops = 0;
    int whiteKnights = 0, blackKnights = 0;
    for (int p : b.squares) {
        switch (p) {
        case W_PAWN: case B_PAWN: return false;
        case W_ROOK: case B_ROOK: case W_QUEEN: case B_QUEEN: return false;
        case W_BISHOP: whiteBishops++; whiteNonKing++; break;
        case B_BISHOP: blackBishops++; blackNonKing++; break;
        case W_KNIGHT: whiteKnights++; whiteNonKing++; break;
        case B_KNIGHT: blackKnights++; blackNonKing++; break;
        default: break;
        }
    }
    if (whiteNonKing == 0 && blackNonKing == 0) return true; // KK
    if (whiteNonKing == 1 && whiteKnights == 1 && blackNonKing == 0) return true;
    if (blackNonKing == 1 && blackKnights == 1 && whiteNonKing == 0) return true;
    if (whiteNonKing == 1 && whiteBishops == 1 && blackNonKing == 0) return true;
    if (blackNonKing == 1 && blackBishops == 1 && whiteNonKing == 0) return true;
    if (whiteNonKing == 1 && whiteBishops == 1 && blackNonKing == 1 && blackBishops == 1) {
        // KB vs KB same color squares is draw; skip color check for simplicity
        return true;
    }
    return false;
}

static bool is_repetition(int ply) {
    std::uint64_t key = g_stackKeys[ply];
    for (int i = ply - 2; i >= 0; i -= 2) {
        if (g_stackKeys[i] == key) {
            return true;
        }
    }
    return false;
}

static int mvv_lva_score(const Board& b, Move m) {
    int to   = move_to(m);
    int from = move_from(m);
    int victim   = b.squares[to];
    int attacker = b.squares[from];
    return piece_value(std::abs(victim)) * 10 - piece_value(std::abs(attacker));
}

// SEE: static exchange evaluation on square 'to' for move m
static int see(const Board& b, Move m) {
    int to = move_to(m);
    int from = move_from(m);
    int moving = b.squares[from];
    int captured = b.squares[to];
    int promo = move_promo(m);

    auto pval = [&](int pc) { return piece_value(std::abs(pc)); };

    // Local board copy for attacker discovery
    int board[64];
    for (int i = 0; i < 64; ++i) board[i] = b.squares[i];

    // Handle en-passant capture
    int epCapSq = -1;
    if (move_is_ep(m)) {
        int dir = (moving > 0 ? -8 : 8);
        epCapSq = to + dir;
        captured = board[epCapSq];
    }

    // Apply initial move
    board[from] = EMPTY;
    if (epCapSq != -1) board[epCapSq] = EMPTY;
    int movedPiece = moving;
    if (promo) {
        static const int promoMap[5] = {0, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN};
        int tgt = promoMap[promo];
        if (moving < 0) tgt = -tgt;
        movedPiece = tgt;
    }
    board[to] = movedPiece;

    Color stm = b.sideToMove;

    auto on_board_sq = [](int sq) { return sq >= 0 && sq < 64; };
    auto is_slider_blocked = [&](int sq, int df, int dr) {
        int f = file_of(sq), r = rank_of(sq);
        int nf = f + df, nr = r + dr;
        while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
            int s = nr * 8 + nf;
            if (board[s] != EMPTY) return s;
            nf += df; nr += dr;
        }
        return -1;
    };

    auto least_attacker = [&](int sq, Color side) -> int {
        int bestSq = -1;
        int bestVal = 100000;
        // Pawns
        int dir = (side == WHITE ? -1 : 1);
        int rf = rank_of(sq), ff = file_of(sq);
        for (int df : {-1, 1}) {
            int nf = ff + df;
            int nr = rf + dir;
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                int s = nr * 8 + nf;
                int p = board[s];
                if ((side == WHITE && p == W_PAWN) || (side == BLACK && p == B_PAWN)) {
                    int v = pval(p);
                    if (v < bestVal) { bestVal = v; bestSq = s; }
                }
            }
        }
        // Knights
        static const int kdirs[8][2] = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
        for (auto &d : kdirs) {
            int nf = ff + d[0], nr = rf + d[1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                int s = nr * 8 + nf;
                int p = board[s];
                if ((side == WHITE && p == W_KNIGHT) || (side == BLACK && p == B_KNIGHT)) {
                    int v = pval(p);
                    if (v < bestVal) { bestVal = v; bestSq = s; }
                }
            }
        }
        // Bishops / Queens diagonals
        static const int bdirs[4][2] = {{1,1},{1,-1},{-1,1},{-1,-1}};
        for (auto &d : bdirs) {
            int block = is_slider_blocked(sq, d[0], d[1]);
            if (block != -1) {
                int p = board[block];
                if ((side == WHITE && (p == W_BISHOP || p == W_QUEEN)) ||
                    (side == BLACK && (p == B_BISHOP || p == B_QUEEN))) {
                    int v = pval(p);
                    if (v < bestVal) { bestVal = v; bestSq = block; }
                }
            }
        }
        // Rooks / Queens straight
        static const int rdirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (auto &d : rdirs) {
            int block = is_slider_blocked(sq, d[0], d[1]);
            if (block != -1) {
                int p = board[block];
                if ((side == WHITE && (p == W_ROOK || p == W_QUEEN)) ||
                    (side == BLACK && (p == B_ROOK || p == B_QUEEN))) {
                    int v = pval(p);
                    if (v < bestVal) { bestVal = v; bestSq = block; }
                }
            }
        }
        // King
        static const int kdir8[8][2] = {{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}};
        for (auto &d : kdir8) {
            int nf = ff + d[0], nr = rf + d[1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                int s = nr * 8 + nf;
                int p = board[s];
                if ((side == WHITE && p == W_KING) || (side == BLACK && p == B_KING)) {
                    int v = pval(p);
                    if (v < bestVal) { bestVal = v; bestSq = s; }
                }
            }
        }
        return bestSq;
    };

    int gains[32];
    int depth = 0;
    gains[depth] = pval(captured);
    Color side = (stm == WHITE ? BLACK : WHITE);

    while (true) {
        int atkSq = least_attacker(to, side);
        if (atkSq == -1) break;
        int atkPiece = board[atkSq];
        ++depth;
        gains[depth] = pval(atkPiece) - gains[depth - 1];
        board[atkSq] = EMPTY;
        board[to] = atkPiece;
        side = (side == WHITE ? BLACK : WHITE);
    }
    for (int d = depth - 1; d >= 0; --d) {
        gains[d] = -std::max(-gains[d], gains[d + 1]);
    }
    return gains[0];
}

static int quiesce(Board& b, int alpha, int beta, int ply) {
    if (g_timeAbortEnabled && std::chrono::steady_clock::now() >= g_timeAbortPoint) {
        int evalWhite = evaluate(b);
        return (b.sideToMove == WHITE) ? evalWhite : -evalWhite;
    }

    // TB cutoff in quiescence for low pieces (5-man set available)
    int pcount = piece_count(b);
    if (pcount <= 5) {
        int tbWdl = 0;
        if (syzygy_probe_wdl(b, tbWdl)) {
            static const int WDL_SCORES[5] = { -20000, -500, 0, 500, 20000 };
            int tbScore = WDL_SCORES[tbWdl];
            if (tbScore > 15000) tbScore -= ply;
            if (tbScore < -15000) tbScore += ply;
            return tbScore;
        }
    }

    g_stackKeys[ply] = b.zobristKey;
    if (is_repetition(ply) || b.halfmoveClock >= 100) {
        int drawBias = evaluate(b);
        drawBias = (b.sideToMove == WHITE ? drawBias : -drawBias);
        int drawScore = std::clamp(drawBias / 8, -100, 100);
        return drawScore;
    }
    if (is_insufficient_material(b)) {
        return 0;
    }

    int staticEvalWhite = evaluate(b);
    int standPat = (b.sideToMove == WHITE) ? staticEvalWhite : -staticEvalWhite;
    standPat += (b.sideToMove == WHITE ? g_contempt : -g_contempt);

    if (standPat >= beta) return standPat;
    if (standPat > alpha) alpha = standPat;

    // Quiescence futility: if even best capture unlikely to help and not in check
    if (!in_check(b, b.sideToMove)) {
        int futMargin = 120;
        if (standPat + futMargin <= alpha) {
            return standPat;
        }
    }

    bool inCheck = in_check(b, b.sideToMove);
    std::vector<Move> moves;
    generate_legal_moves(b, moves);

    if (!inCheck) {
        moves.erase(
            std::remove_if(moves.begin(), moves.end(), [](Move m) {
                return !(move_is_capture(m) || move_is_ep(m) || move_promo(m));
            }),
            moves.end()
        );
    }

    if (moves.empty()) {
        return standPat;
    }

    std::sort(moves.begin(), moves.end(), [&](Move a, Move b2) {
        int sa = mvv_lva_score(b, a) + (move_is_capture(a) ? see(b, a) / 10 : 0);
        int sb = mvv_lva_score(b, b2) + (move_is_capture(b2) ? see(b, b2) / 10 : 0);
        return sa > sb;
    });

    Board copy;
    for (Move m : moves) {
        copy = b;
        int victim   = b.squares[move_to(m)];
        int attacker = b.squares[move_from(m)];
        // SEE: skip losing captures in quiescence
        if (move_is_capture(m) && !move_is_ep(m)) {
            if (see(b, m) < -20) continue;
        }
        do_move_in_place(copy, m);
            int score = -quiesce(copy, -beta, -alpha, ply + 1);
            if (score > alpha) {
                alpha = score;
                if (alpha >= beta) break;
            }
        }

    return alpha;
}

// Basic alpha-beta with TT, null move, history/killers
static int search(Board& b, int depth, int alpha, int beta, int ply, bool allowNull = true) {
    auto norm_for_store = [&](int sc) {
        if (sc > 15000) return sc + ply;
        if (sc < -15000) return sc - ply;
        return sc;
    };
    auto norm_from_store = [&](int sc) {
        if (sc > 15000) return sc - ply;
        if (sc < -15000) return sc + ply;
        return sc;
    };
    if (g_timeAbortEnabled && std::chrono::steady_clock::now() >= g_timeAbortPoint) {
        int evalWhite = evaluate(b);
        return (b.sideToMove == WHITE) ? evalWhite : -evalWhite;
    }

    int cappedPly = (ply < MAX_PLY ? ply : MAX_PLY - 1);
    int pcount = piece_count(b);
    g_stackKeys[cappedPly] = b.zobristKey;
    if (is_repetition(cappedPly) || b.halfmoveClock >= 100) {
        int drawBias = evaluate(b);
        drawBias = (b.sideToMove == WHITE ? drawBias : -drawBias);
        int drawScore = std::clamp(drawBias / 8, -100, 100);
        return drawScore;
    }
    if (is_insufficient_material(b)) {
        return 0;
    }

    // Syzygy probe (WDL) if available
    int tbWdl = 0;
    // Only probe if we have table coverage; current bundle is 3-4-5-man, so guard at <=5.
    if (pcount <= 5 && syzygy_probe_wdl(b, tbWdl)) {
        // Map WDL to a centipawn-like score from side-to-move POV.
        static const int WDL_SCORES[5] = { -20000, -500, 0, 500, 20000 };
        int tbScore = WDL_SCORES[tbWdl];
        // Prefer quicker mates if this is a decisive result.
        if (tbScore > 15000) tbScore -= ply;
        if (tbScore < -15000) tbScore += ply;
        return tbScore;
    }

    int staticEvalWhite = evaluate(b);
    int staticEval = (b.sideToMove == WHITE) ? staticEvalWhite : -staticEvalWhite;

    if (depth == 0) return quiesce(b, alpha, beta, ply);

    bool inCheck = in_check(b, b.sideToMove);
    if (inCheck) {
        // Extend check positions a bit
        depth += 1;
    }

    std::uint64_t key = b.zobristKey;
    Move ttMove = 0;

    int alphaOrig = alpha;

    // TT probe (2-way bucket)
    if (!g_tt.empty()) {
        std::size_t base = (key & g_ttMask) & ~std::size_t(1);
        TTEntry *p0 = &g_tt[base];
        TTEntry *p1 = &g_tt[base + 1];
        TTEntry* pick = nullptr;
        if (p0->key == key) pick = p0;
        else if (p1->key == key) pick = p1;
        if (pick) {
            ttMove = pick->bestMove;
            if (pick->depth >= depth) {
                int stored = norm_from_store(pick->score);
                if (pick->flag == 0) { // exact
                    return stored;
                } else if (pick->flag == 1) { // lower bound
                    if (stored > alpha) alpha = stored;
                } else if (pick->flag == 2) { // upper bound
                    if (stored < beta) beta = stored;
                }
                if (alpha >= beta) {
                    return stored;
                }
            }
        }
    }

    // Syzygy steering inside search (WDL)
    if (pcount <= 5 && depth <= 8) {
        int tbWdlSearch = 0;
        if (syzygy_probe_wdl(b, tbWdlSearch)) {
            static const int WDL_SCORES[5] = { -20000, -500, 0, 500, 20000 };
            int tbScore = WDL_SCORES[tbWdlSearch];
            if (tbScore > 15000) tbScore -= ply;
            if (tbScore < -15000) tbScore += ply;
            if (tbScore >= beta) return tbScore;
            if (tbScore <= alpha) return tbScore;
        }
    }

    // IID to seed move ordering if no TT move
    if (ttMove == 0 && depth >= 3) {
        search(b, depth - 2, alpha, beta, ply, allowNull);
        if (!g_tt.empty()) {
            std::size_t base = (key & g_ttMask) & ~std::size_t(1);
            TTEntry &e0 = g_tt[base];
            TTEntry &e1 = g_tt[base + 1];
            if (e0.key == key) ttMove = e0.bestMove;
            else if (e1.key == key) ttMove = e1.bestMove;
        }
    }

    // Razoring / futility (frontier nodes, not in check)
    if (!inCheck) {
        if (depth == 1 && staticEval + 220 <= alpha) {
            int q = quiesce(b, alpha, beta, ply);
            if (q <= alpha) return q;
        }
        if (depth <= 3) {
            int margin = 100 * depth + 60;
            if (staticEval - margin >= beta) return staticEval;
        }
    }

    // Null move pruning (avoid when TB-eligible and shallow)
    if (allowNull && depth >= 3 && !inCheck && has_non_pawn_material(b, b.sideToMove) && b.halfmoveClock < 90 && pcount > 7) {
        bool tbEligible = (pcount <= 5);
        if (!tbEligible && staticEval >= beta && staticEval >= -15000) {
            Board nb = b;
            nb.sideToMove = (b.sideToMove == WHITE ? BLACK : WHITE);
            nb.epSquare = -1;
            nb.halfmoveClock++;
            recompute_hash(nb);
            int R = g_searchParams.nullMoveR;
            int score = -search(nb, depth - 1 - R, -beta, -beta + 1, ply + 1, false);
            if (score >= beta) {
                return beta;
            }
        }
    }

    std::vector<Move> moves;
    generate_legal_moves(b, moves);

    if (moves.empty()) {
        // Checkmate or stalemate
        if (inCheck) {
            // mate score (prefer faster mate)
            return -INF + ply;
        } else {
            return 0;
        }
    }

    // Move ordering scores
    std::vector<std::pair<int, Move>> scored;
    scored.reserve(moves.size());
    for (Move m : moves) {
        int score = 0;
        if (m == ttMove) score += 1'000'000;
        if (move_is_capture(m)) {
            score += 500'000 + mvv_lva_score(b, m);
            int vicIdx = piece_type_index(b.squares[move_to(m)]);
            int sideIndex = (b.sideToMove == WHITE ? 0 : 1);
            score += g_captureHistory[sideIndex][vicIdx][move_to(m)];
        } else {
            if (move_promo(m)) score += 400'000;
            if (m == g_killers[cappedPly][0]) score += 250'000;
            else if (m == g_killers[cappedPly][1]) score += 200'000;
            int sideIndex = (b.sideToMove == WHITE ? 0 : 1);
            score += g_history[sideIndex][move_from(m)][move_to(m)];
            Move cm = g_counterMoves[sideIndex][move_to(m)];
            if (cm == m) score += 150'000;
            // Prefer moves that improve static eval a bit (cheap heuristic)
            int from = move_from(m), to = move_to(m);
            int moved = b.squares[from];
            int captured = b.squares[to];
            if (captured == EMPTY) {
                int delta = piece_value(moved) / 20;
                score += delta;
            }
        }
        // Steering toward 5-man TB reachable positions
        int victim = b.squares[move_to(m)];
        int afterCount = pcount - (victim != EMPTY ? 1 : 0);
        if (afterCount <= 5) score += 180'000;
        scored.emplace_back(score, m);
    }
    std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b2) {
        return a.first > b2.first;
    });

    int bestScore = -INF;
    Move bestMove = scored[0].second;

    Board copy;
    int moveIdx = 0;
    for (const auto& sm : scored) {
        Move m = sm.second;
        copy = b;
        int victim   = b.squares[move_to(m)];
        int attacker = b.squares[move_from(m)];
        do_move_in_place(copy, m);

        int childDepth = depth - 1;
        bool isCapture = move_is_capture(m) || move_promo(m);
        int seeScore = isCapture ? see(b, m) : 0;
        bool givesCheck = in_check(copy, copy.sideToMove);
        // Singular-ish: give tt move a small extension only when depth high and node is PV-like and TT move is promising
        if (m == ttMove && depth >= 5 && !inCheck && alpha > alphaOrig && ttMove != 0) {
            childDepth += 1;
        }
        if (!inCheck && !isCapture && depth >= 3 && !givesCheck) {
            if (moveIdx >= 3) {
                int reduction = 1 + static_cast<int>(std::log(moveIdx + 1) * std::log(depth + 1) * g_searchParams.lmrFactorNum / g_searchParams.lmrFactorDen);
                if (depth <= 5 || seeScore < 0) reduction = std::max(0, reduction - 1); // gentler LMR in sharp nodes
                if (staticEval > beta - 80) reduction = std::max(0, reduction - 1);
                reduction = std::min(reduction, depth - 1);
                childDepth = std::max(1, childDepth - reduction);
            }
        }

        // Futility / pruning at leaf-ish nodes
        if (!inCheck) {
            // Drop clearly losing captures at shallow depth (SEE threshold, conservative)
            if (isCapture && depth <= 3) {
                if (seeScore < -80) {
                    ++moveIdx;
                    continue;
                }
            }
            if (childDepth <= 2) {
                int futMargin = g_searchParams.futilityBase * childDepth + g_searchParams.futilitySlope;
                if (staticEval + futMargin <= alpha) {
                    ++moveIdx;
                    continue;
                }
            }
            // Prune hopeless captures at very shallow depth (razor-like)
            if (childDepth == 1 && staticEval + 150 <= alpha && !move_is_capture(m)) {
                ++moveIdx;
                continue;
            }
        }

        int score = -search(copy, childDepth, -beta, -alpha, ply + 1, true);

        if (score > bestScore) {
            bestScore = score;
            bestMove  = m;
        }
        if (score > alpha) {
            alpha = score;
        }
        if (alpha >= beta) {
            // Update killers/history on quiet moves
            if (!move_is_capture(m) && !move_promo(m)) {
                g_killers[cappedPly][1] = g_killers[cappedPly][0];
                g_killers[cappedPly][0] = m;
                int sideIndex = (b.sideToMove == WHITE ? 0 : 1);
                g_counterMoves[sideIndex][move_to(m)] = m;
            } else if (move_is_capture(m)) {
                int vicIdx = piece_type_index(b.squares[move_to(m)]);
                int sideIndex = (b.sideToMove == WHITE ? 0 : 1);
                int &ch = g_captureHistory[sideIndex][vicIdx][move_to(m)];
                ch += depth * depth;
                if (ch > 32000) ch = 32000;
            }
            break; // alpha-beta cutoff
        }

        ++moveIdx;

        // Late move pruning: skip very late quiets at shallow depth based on static eval (not when checking)
        if (!inCheck && !isCapture && !givesCheck) {
            int lmpLimit = 2 + (depth * depth) / 2 + 2;
            if (depth <= 3 && moveIdx > lmpLimit && staticEval + 90 * depth <= alphaOrig) {
                continue;
            }
        }
    }

    // Update history for the best quiet move
    if (!move_is_capture(bestMove) && !move_promo(bestMove)) {
        int sideIndex = (b.sideToMove == WHITE ? 0 : 1);
        int &h = g_history[sideIndex][move_from(bestMove)][move_to(bestMove)];
        h += depth * depth;
        if (h > 32000) h = 32000;
    }

    // Store in TT (2-way bucket with depth/age replacement)
    if (!g_tt.empty()) {
        std::size_t base = (key & g_ttMask) & ~std::size_t(1);
        TTEntry *p0 = &g_tt[base];
        TTEntry *p1 = &g_tt[base + 1];
        TTEntry *dst = nullptr;
        if (p0->key == key) dst = p0;
        else if (p1->key == key) dst = p1;
        else {
            // Choose replacement: prefer empty, then older/shallower
            int sc0 = (p0->age == g_ttGeneration ? 0 : 1) + ((p0->depth < depth) ? 1 : 0);
            int sc1 = (p1->age == g_ttGeneration ? 0 : 1) + ((p1->depth < depth) ? 1 : 0);
            dst = (sc0 >= sc1) ? p0 : p1;
        }
        dst->key      = key;
        dst->depth    = depth;
        dst->score    = norm_for_store(bestScore);
        dst->bestMove = bestMove;
        if      (bestScore <= alphaOrig) dst->flag = 2; // upper bound
        else if (bestScore >= beta)      dst->flag = 1; // lower bound
        else                             dst->flag = 0; // exact
        dst->age = g_ttGeneration;
    }
    return bestScore;
}

Move find_best_move(Board& b, int depth, int timeMs) {
    // Light decay of histories to keep recent info relevant
    for (int s = 0; s < 2; ++s) {
        for (int from = 0; from < 64; ++from) {
            for (int to = 0; to < 64; ++to) {
                g_history[s][from][to] = g_history[s][from][to] * 99 / 100;
            }
        }
        for (int vt = 0; vt < 6; ++vt) {
            for (int sq = 0; sq < 64; ++sq) {
                g_captureHistory[s][vt][sq] = g_captureHistory[s][vt][sq] * 99 / 100;
            }
        }
    }

    g_ttGeneration++;
    if (g_ttGeneration == 0 && !g_tt.empty()) {
        // Wraparound: reset table ages to avoid stale collisions
        for (auto &e : g_tt) {
            e.age = 0;
            e.depth = 0;
            e.flag = 0;
            e.score = 0;
            e.bestMove = 0;
            e.key = 0;
        }
    }

    std::vector<Move> moves;
    generate_legal_moves(b, moves);
    if (moves.empty()) return 0;

    Move tbMove = 0;
    int tbWdl = 0;
    if (syzygy_probe_root(b, tbMove, tbWdl)) {
        return tbMove;
    }

    // Iterative deepening
    Move ttRoot = 0;
    if (!g_tt.empty()) {
        TTEntry &e = g_tt[b.zobristKey & g_ttMask];
        if (e.key == b.zobristKey) ttRoot = e.bestMove;
    }

    Move bestMove = moves[0];
    int  bestScore = 0;

    auto startTime = std::chrono::steady_clock::now();
    auto timeLimit = (timeMs > 0)
        ? startTime + std::chrono::milliseconds(static_cast<long long>(timeMs))
        : std::chrono::steady_clock::time_point::max();
    g_timeAbortEnabled = (timeMs > 0);
    g_timeAbortPoint = timeLimit;

    int prevScore = 0;

    for (int d = 1; d <= depth; ++d) {
        if (std::chrono::steady_clock::now() >= timeLimit) break;

        // Order moves: tt root first, then previous best
        std::vector<std::pair<int, Move>> scored;
        scored.reserve(moves.size());
        for (Move m : moves) {
            int s = 0;
            if (m == ttRoot) s += 1'000'000;
            if (m == bestMove) s += 900'000;
            if (move_is_capture(m)) s += 500'000 + mvv_lva_score(b, m);
            if (move_promo(m)) s += 200'000;
            // tiny random jitter to diversify roots
            s += static_cast<int>(rng()() % 50);
            scored.emplace_back(s, m);
        }
        std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b2) {
            return a.first > b2.first;
        });

        int window = 50 + d * 10;
        int alphaAsp = prevScore - window;
        int betaAsp  = prevScore + window;

        auto search_iteration = [&](int alphaWin, int betaWin) {
            int iterBest = -INF;
            Move iterBestMove = scored[0].second;
            Board copy;
            for (const auto& sm : scored) {
                if (std::chrono::steady_clock::now() >= timeLimit) break;
                Move m = sm.second;
                copy = b;
                do_move_in_place(copy, m);
                int score = -search(copy, d - 1, -betaWin, -alphaWin, 1, true);

                if (score > iterBest) {
                    iterBest = score;
                    iterBestMove = m;
                }
                if (score > alphaWin) alphaWin = score;
            }
            return std::pair<int, Move>{iterBest, iterBestMove};
        };

        auto res = search_iteration(alphaAsp, betaAsp);
        bestScore = res.first;
        bestMove  = res.second;

        if (bestScore <= alphaAsp || bestScore >= betaAsp) {
            res = search_iteration(-INF, INF);
            bestScore = res.first;
            bestMove  = res.second;
        }

        prevScore = bestScore;

        if (std::chrono::steady_clock::now() >= timeLimit) break;
    }

    g_timeAbortEnabled = false;
    return bestMove;
}

// ---------------------------------------------------------------------
// Self-test
// ---------------------------------------------------------------------

void run_selftest() {
    Board b;
    set_startpos(b);

    std::cout << "Selftest: startpos perft(1..4)\n";
    for (int d = 1; d <= 4; ++d) {
        Board c = b;
        std::uint64_t n = perft(c, d);
        std::cout << "  perft(" << d << ") = " << n << "\n";
    }
}

} // namespace chess
