#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <cctype>
#include <fstream>
#include <random>
#include <chrono>
#include <algorithm>
#include <cmath>

#include "board.h"
#include "polybook.h"
#include "syzygy.h"
#include "nnue/nnue.h"

namespace chess {

static Board g_board;
static bool g_useBook = true;
static std::string g_bookFile = "book/Perfect2021.bin";
static std::string g_syzygyPath = "syzygy";
static std::string g_nnuePath   = "nnue/nn-1c0000000000.nnue";
static int g_moveOverheadMs = 30;
static bool g_ponder = false;
static int g_defaultMovesToGo = 40;
static bool g_useNnue = true;

static std::mt19937_64 g_rng(
    static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count()
    )
);

// --- Helpers ----------------------------------------------------------

static std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream iss(s);
    std::string tok;
    while (iss >> tok) out.push_back(tok);
    return out;
}

// Ensure NNUE state matches current options; returns status string for logging.
static std::string ensure_nnue_ready() {
    if (!g_useNnue) {
        nnue_set_enabled(false);
        return "disabled";
    }

    nnue_set_enabled(true);
    nnue_set_path(g_nnuePath);
    if (!nnue_ready()) {
        nnue_load(g_nnuePath);
    }
    return nnue_ready() ? "ready" : "not ready";
}

static void set_position_from_fen(Board& b, const std::string& fen) {
    std::string error;
    if (!load_fen(b, fen, error)) {
        std::cerr << "info string FEN load error: " << error << "\n";
        set_startpos(b);
    }
}

static void set_position_from_uci(Board& b, const std::string& cmd) {
    std::vector<std::string> tokens = split(cmd);
    if (tokens.size() < 2) {
        return;
    }

    size_t idx = 1; // token "position" already consumed in caller
    if (tokens[idx] == "startpos") {
        set_startpos(b);
        ++idx;
    } else if (tokens[idx] == "fen") {
        ++idx;
        std::string fen;
        int fenFields = 0;
        for (; idx < tokens.size(); ++idx) {
            if (tokens[idx] == "moves") break;
            if (!fen.empty()) fen += " ";
            fen += tokens[idx];
            ++fenFields;
            if (fenFields == 6) {
                ++idx;
                break;
            }
        }
        set_position_from_fen(b, fen);
    } else {
        set_startpos(b);
    }

    if (idx < tokens.size() && tokens[idx] == "moves") {
        ++idx;
        for (; idx < tokens.size(); ++idx) {
            const std::string& ms = tokens[idx];
            if (ms.empty()) continue;
            Move m = parse_uci_move(b, ms);
            if (!m) {
                std::cerr << "info string Illegal move in 'position moves': " << ms << "\n";
                break;
            }
            UndoInfo ui;
            make_move(b, m, ui);
        }
    }
}

// --- UCI main loop ----------------------------------------------------

void uci_loop() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    set_startpos(g_board);
    engine_set_hash_mb(256);
    engine_set_tb_path(g_syzygyPath);

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line == "uci") {
            std::cout << "id name ChessAI\n";
            std::cout << "id author You+ChatGPT\n";

            std::cout << "option name Hash type spin default 256 min 1 max 2048\n";
            std::cout << "option name OwnBook type check default true\n";
            std::cout << "option name BookFile type string default " << g_bookFile << "\n";
            std::cout << "option name SyzygyPath type string default " << g_syzygyPath << "\n";
            std::cout << "option name UseNNUE type check default true\n";
            std::cout << "option name NNUENetFile type string default " << g_nnuePath << "\n";
            std::cout << "option name Contempt type spin default 20 min -200 max 200\n";
            std::cout << "option name MoveOverhead type spin default 30 min 0 max 1000\n";
            std::cout << "option name Ponder type check default false\n";

            std::cout << "uciok\n";
            std::cout.flush();
        }
        else if (line == "isready") {
            std::string nnueStatus = ensure_nnue_ready();
            // Report NNUE status so users can confirm it is active without long matches.
            if (g_useNnue) {
                std::cout << "info string NNUE enabled path=" << g_nnuePath
                          << " status=" << nnueStatus << "\n";
            } else {
                std::cout << "info string NNUE disabled\n";
            }
            std::cout << "readyok\n";
            std::cout.flush();
        }
        else if (line.rfind("setoption", 0) == 0) {
            // Parse "setoption name <name> value <value>" robustly.
            std::vector<std::string> tokens = split(line);
            std::string name, value;

            auto itName = std::find(tokens.begin(), tokens.end(), "name");
            if (itName != tokens.end()) {
                for (auto it = std::next(itName); it != tokens.end() && *it != "value"; ++it) {
                    if (!name.empty()) name.push_back(' ');
                    name += *it;
                }
            }
            auto itValue = std::find(tokens.begin(), tokens.end(), "value");
            if (itValue != tokens.end()) {
                for (auto it = std::next(itValue); it != tokens.end(); ++it) {
                    if (!value.empty()) value.push_back(' ');
                    value += *it;
                }
            }

            // Compare names case-insensitively to avoid GUI quirks
            auto lower = [](std::string s) {
                for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return s;
            };
            std::string nameLower = lower(name);
            std::string valueLower = lower(value);

            if (nameLower == "hash") {
                try {
                    int mb = std::stoi(value);
                    engine_set_hash_mb(mb);
                } catch (...) {
                }
            } else if (nameLower == "ownbook") {
                g_useBook = (valueLower == "true" || valueLower == "1" || valueLower == "on");
            } else if (nameLower == "bookfile") {
                if (!value.empty()) g_bookFile = value;
            } else if (nameLower == "syzygypath") {
                g_syzygyPath = value;
                engine_set_tb_path(g_syzygyPath);
            } else if (nameLower == "usennue") {
                g_useNnue = (valueLower == "true" || valueLower == "1" || valueLower == "on");
                std::string status = ensure_nnue_ready();
                if (g_useNnue) {
                    std::cout << "info string NNUE enabled path=" << g_nnuePath
                              << " status=" << status << "\n";
                } else {
                    std::cout << "info string NNUE disabled\n";
                }
            } else if (nameLower == "nnuenetfile") {
                if (!value.empty()) {
                    g_nnuePath = value;
                    std::string status = ensure_nnue_ready();
                    if (g_useNnue) {
                        std::cout << "info string NNUE enabled path=" << g_nnuePath
                                  << " status=" << status << "\n";
                    }
                }
            } else if (nameLower == "contempt") {
                try {
                    int cp = std::stoi(value);
                    engine_set_contempt(cp);
                } catch (...) {
                }
            } else if (nameLower == "moveoverhead") {
                try {
                    g_moveOverheadMs = std::stoi(value);
                    if (g_moveOverheadMs < 0) g_moveOverheadMs = 0;
                    if (g_moveOverheadMs > 1000) g_moveOverheadMs = 1000;
                } catch (...) {}
            } else if (nameLower == "ponder") {
                g_ponder = (valueLower == "true" || valueLower == "1" || valueLower == "on");
            } else if (nameLower == "movestogo") {
                try {
                    g_defaultMovesToGo = std::stoi(value);
                    if (g_defaultMovesToGo <= 0) g_defaultMovesToGo = 40;
                } catch (...) {}
            }
        }
        else if (line == "ucinewgame") {
            set_startpos(g_board);
            engine_new_game();
        }
        else if (line.rfind("position", 0) == 0) {
            set_position_from_uci(g_board, line);
        }
        else if (line.rfind("go", 0) == 0) {
            // Default to a high depth and let the time manager stop search.
            int depth = 64;
            int timeMs = -1;
            int wtime = -1, btime = -1, winc = 0, binc = 0;
            int movestogo = g_defaultMovesToGo;
            int movetime = -1;

            std::vector<std::string> tokens = split(line);
            for (size_t i = 1; i < tokens.size(); ++i) {
                if (tokens[i] == "depth" && i + 1 < tokens.size()) {
                    depth = std::stoi(tokens[i + 1]);
                    ++i;
                } else if (tokens[i] == "wtime" && i + 1 < tokens.size()) {
                    wtime = std::stoi(tokens[i + 1]);
                    ++i;
                } else if (tokens[i] == "btime" && i + 1 < tokens.size()) {
                    btime = std::stoi(tokens[i + 1]);
                    ++i;
                } else if (tokens[i] == "winc" && i + 1 < tokens.size()) {
                    winc = std::stoi(tokens[i + 1]);
                    ++i;
                } else if (tokens[i] == "binc" && i + 1 < tokens.size()) {
                    binc = std::stoi(tokens[i + 1]);
                    ++i;
                } else if (tokens[i] == "movestogo" && i + 1 < tokens.size()) {
                    movestogo = std::stoi(tokens[i + 1]);
                    ++i;
                } else if (tokens[i] == "movetime" && i + 1 < tokens.size()) {
                    movetime = std::stoi(tokens[i + 1]);
                    ++i;
                }
            }

            if (movetime > 0) {
                timeMs = movetime - g_moveOverheadMs;
                if (timeMs < 5) timeMs = 5;
            } else if (wtime >= 0 && btime >= 0) {
                int remain = (g_board.sideToMove == WHITE ? wtime : btime);
                int inc    = (g_board.sideToMove == WHITE ? winc : binc);
                if (movestogo <= 0) movestogo = g_defaultMovesToGo;
                int safeRemain = std::max(0, remain - g_moveOverheadMs);
                static int rollingSamples = 0;
                static double rollingAvg = 0.0;

                // Aim for ~5s average: smaller slice + modest use of increment
                // Target ~3s early in 5+3: bigger divisor, use less increment
                int sliceDiv = std::max(18, movestogo + 14);
                int baseSlice = safeRemain / sliceDiv + static_cast<int>(inc * 0.4);
                if (baseSlice < 12) baseSlice = 12;

                int evalSide = evaluate(g_board);
                int evalAbs = std::abs(evalSide);
                double factor = 1.0;
                if (evalAbs < 120) factor = 1.15;
                else if (evalAbs > 500) factor = 0.80;
                timeMs = static_cast<int>(baseSlice * factor);

                // rolling average (decay)
                rollingAvg = (rollingAvg * rollingSamples + timeMs) / (rollingSamples + 1);
                if (rollingSamples < 8) rollingSamples++;

                // Cap to fraction of remaining
                int softCap = std::max(60, safeRemain / 18);
                int hardCap = std::max(120, safeRemain / 9);
                int avgClamp = static_cast<int>(rollingAvg * 1.2);
                timeMs = std::min(timeMs, std::max(30, softCap));
                timeMs = std::min(timeMs, std::max(30, hardCap));
                timeMs = std::min(timeMs, std::max(30, avgClamp));
                // Never spend more than ~1/4 the bank in one move
                int bankClamp = std::max(40, safeRemain / 4);
                if (timeMs > bankClamp) timeMs = bankClamp;
            }

            // Soft/hard caps to avoid runaway thinks (when no clock info, leave at default)
            int softCap = 1300;
            int hardCap = 2000;
            if (wtime >= 0 && btime >= 0) {
                int remain = (g_board.sideToMove == WHITE ? wtime : btime);
                int safeRemain = std::max(0, remain - g_moveOverheadMs);
                softCap = std::max(250, safeRemain / 14);
                hardCap = std::max(500, safeRemain / 6);
            }
            if (timeMs > hardCap) timeMs = hardCap;
            if (timeMs > softCap) timeMs = softCap;

            // Ensure NNUE is loaded if requested
            if (g_useNnue && !nnue_ready()) {
                if (!nnue_load(g_nnuePath)) {
                    std::cerr << "info string NNUE load failed for " << g_nnuePath << ", using classical\n";
                }
            }

            if (depth <= 0) depth = 3;

            // Try book first
            if (g_useBook) {
                Move bookMove = probe_polybook(g_board, g_bookFile, g_rng);
                if (bookMove) {
                    std::cout << "info string book move\n";
                    std::cout << "bestmove " << move_to_uci(bookMove) << "\n";
                    std::cout.flush();
                    continue;
                }
            }

            // Search
            auto goStart = std::chrono::steady_clock::now();
            Move best = find_best_move(g_board, depth, timeMs);
            auto goEnd = std::chrono::steady_clock::now();
            auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(goEnd - goStart).count();

            if (best) {
                int evalCp = evaluate(g_board);
                int sfScore = evalCp;

                // UCI info with a simple PV for GUI display
                std::string uciMove = move_to_uci(best);
                std::cout << "info depth " << depth
                          << " seldepth " << depth
                          << " score cp " << sfScore
                          << " time " << elapsedMs
                          << " nodes 1 nps 0 hashfull 0 multipv 1 pv " << uciMove
                          << "\n";

                std::cout << "bestmove " << uciMove << "\n";
            } else {
                std::cout << "bestmove 0000\n"; // no legal move
            }

            std::cout.flush();
        }
        else if (line == "stop") {
            continue;
        }
        else if (line == "quit") {
            break;
        }
        else if (line == "selftest") {
            run_selftest();
            std::cout.flush();
        }
        // ignore unknown commands
    }
}

} // namespace chess
