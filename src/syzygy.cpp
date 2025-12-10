#include "syzygy.h"

#include <array>
#include <cstdint>
#include <string>

#include "syzygy/tbprobe.h"

namespace chess {

extern "C" unsigned TB_LARGEST;

namespace {

bool     g_tbReady   = false;
unsigned g_tbLargest = 0;

inline int file_of(int s) { return s & 7; }
inline int rank_of(int s) { return s >> 3; }
inline std::uint64_t sq_bb(int s) { return 1ull << s; }

} // namespace

void engine_set_tb_path(const std::string& path) {
    if (path.empty()) {
        g_tbReady = false;
        g_tbLargest = 0;
        return;
    }
    g_tbReady = tb_init(path.c_str());
    g_tbLargest = g_tbReady ? TB_LARGEST : 0u;
}

static void board_to_tb_bitboards(const Board& b,
                                  std::uint64_t& white,
                                  std::uint64_t& black,
                                  std::uint64_t& kings,
                                  std::uint64_t& queens,
                                  std::uint64_t& rooks,
                                  std::uint64_t& bishops,
                                  std::uint64_t& knights,
                                  std::uint64_t& pawns,
                                  int& pieces) {
    white = black = kings = queens = rooks = bishops = knights = pawns = 0;
    pieces = 0;

    for (int sq = 0; sq < 64; ++sq) {
        int p = b.squares[sq];
        if (p == EMPTY) continue;
        ++pieces;

        std::uint64_t bb = sq_bb(sq);
        if (p > 0) white |= bb;
        else       black |= bb;

        switch (p) {
        case W_KING:
        case B_KING:   kings   |= bb; break;
        case W_QUEEN:
        case B_QUEEN:  queens  |= bb; break;
        case W_ROOK:
        case B_ROOK:   rooks   |= bb; break;
        case W_BISHOP:
        case B_BISHOP: bishops |= bb; break;
        case W_KNIGHT:
        case B_KNIGHT: knights |= bb; break;
        case W_PAWN:
        case B_PAWN:   pawns   |= bb; break;
        default: break;
        }
    }
}

static int tb_prom_to_internal(int tbPromo) {
    // TB: 1=queen,2=rook,3=bishop,4=knight; engine: 1=knight,2=bishop,3=rook,4=queen
    switch (tbPromo) {
    case TB_PROMOTES_KNIGHT: return 1;
    case TB_PROMOTES_BISHOP: return 2;
    case TB_PROMOTES_ROOK:   return 3;
    case TB_PROMOTES_QUEEN:  return 4;
    default: return 0;
    }
}

bool syzygy_probe_root(const Board& b, Move& best, int& wdlOut) {
    best = 0;
    wdlOut = TB_RESULT_FAILED;
    if (!g_tbReady) return false;
    if (b.castlingRights != 0) return false;
    if (b.halfmoveClock >= 100) return false;

    std::uint64_t white, black, kings, queens, rooks, bishops, knights, pawns;
    int pieceCount = 0;
    board_to_tb_bitboards(b, white, black, kings, queens, rooks, bishops, knights, pawns, pieceCount);

    if (pieceCount == 0) return false;
    if (g_tbLargest == 0 || pieceCount > static_cast<int>(g_tbLargest)) return false;

    unsigned ep = (b.epSquare >= 0 ? static_cast<unsigned>(b.epSquare) : 0u);
    unsigned rule50 = static_cast<unsigned>(b.halfmoveClock);

    std::array<unsigned, TB_MAX_MOVES> results{};
    unsigned res = tb_probe_root(white, black, kings, queens, rooks,
                                 bishops, knights, pawns, rule50,
                                 0, ep, b.sideToMove == WHITE, results.data());

    if (res == TB_RESULT_FAILED) return false;
    wdlOut = TB_GET_WDL(res);

    int from = static_cast<int>(TB_GET_FROM(res));
    int to   = static_cast<int>(TB_GET_TO(res));
    int promo = tb_prom_to_internal(static_cast<int>(TB_GET_PROMOTES(res)));

    // Build UCI string then parse to our Move to ensure legality flags.
    std::string uci;
    uci.push_back(static_cast<char>('a' + file_of(from)));
    uci.push_back(static_cast<char>('1' + rank_of(from)));
    uci.push_back(static_cast<char>('a' + file_of(to)));
    uci.push_back(static_cast<char>('1' + rank_of(to)));
    if (promo) {
        char c = 'q';
        if (promo == 1) c = 'n';
        else if (promo == 2) c = 'b';
        else if (promo == 3) c = 'r';
        else if (promo == 4) c = 'q';
        uci.push_back(c);
    }

    best = parse_uci_move(b, uci);
    return best != 0;
}

bool syzygy_probe_wdl(const Board& b, int& wdlOut) {
    wdlOut = TB_RESULT_FAILED;
    if (!g_tbReady) return false;
    if (b.castlingRights != 0) return false;
    if (b.halfmoveClock >= 100) return false;

    std::uint64_t white, black, kings, queens, rooks, bishops, knights, pawns;
    int pieceCount = 0;
    board_to_tb_bitboards(b, white, black, kings, queens, rooks, bishops, knights, pawns, pieceCount);
    if (pieceCount == 0) return false;
    if (g_tbLargest == 0 || pieceCount > static_cast<int>(g_tbLargest)) return false;

    unsigned ep = (b.epSquare >= 0 ? static_cast<unsigned>(b.epSquare) : 0u);
    unsigned rule50 = static_cast<unsigned>(b.halfmoveClock);

    unsigned res = tb_probe_wdl(white, black, kings, queens, rooks,
                                bishops, knights, pawns, rule50,
                                0, ep, b.sideToMove == WHITE);
    if (res == TB_RESULT_FAILED) return false;
    wdlOut = static_cast<int>(res);
    return true;
}

} // namespace chess
