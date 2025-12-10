#include "board.h"

#include <iostream>
#include <string>

namespace chess {
    // Implemented in uci.cpp
    void uci_loop();
}

int main(int argc, char** argv) {
    using namespace chess;

    // -------------------------------------------------------------
    // CLI mode (for you in console): chess_engine.exe --cli
    // -------------------------------------------------------------
    if (argc > 1 && std::string(argv[1]) == "--cli") {
        Board b;
        set_startpos(b);

        std::cout << "ChessAI CLI mode (debug)\n";
        std::cout << "Start position:\n";
        std::cout << board_to_string(b) << "\n";

        // Small perft sanity
        {
            Board c = b;
            std::cout << "perft(1) = " << perft(c, 1) << "\n";
            c = b;
            std::cout << "perft(2) = " << perft(c, 2) << "\n";
            c = b;
            std::cout << "perft(3) = " << perft(c, 3) << "\n";
            c = b;
            std::cout << "perft(4) = " << perft(c, 4) << "\n";
        }

        std::cout << "\nEnter UCI moves (e.g. e2e4),\n";
        std::cout << "or type 'uci' to switch to full UCI loop,\n";
        std::cout << "or 'quit' to exit.\n";

        std::string line;
        while (true) {
            std::cout << "CLI> ";
            if (!std::getline(std::cin, line))
                break;

            if (line == "quit")
                break;

            if (line == "uci") {
                // hand over to UCI protocol loop
                uci_loop();
                break;
            }

            // Try to interpret as a UCI move (e.g. e2e4, g1f3, etc.)
            if (line.size() == 4 || line.size() == 5) {
                Move m = parse_uci_move(b, line);
                if (m) {
                    UndoInfo ui;
                    make_move(b, m, ui);
                    std::cout << board_to_string(b) << "\n";
                } else {
                    std::cout << "Illegal or unknown move.\n";
                }
            } else {
                std::cout << "Unknown command. Use 'uci', 'quit' or a move like e2e4.\n";
            }
        }

        return 0;
    }

    // -------------------------------------------------------------
    // Default: pure UCI mode for GUIs (CuteChess, etc.)
    // -------------------------------------------------------------
    uci_loop();
    return 0;
}
