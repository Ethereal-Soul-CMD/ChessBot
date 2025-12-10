add_library(chess_core
    board.cpp
    polybook.cpp
    syzygy.cpp
    syzygy/tbprobe.c
    nnue/nnue_accumulator.cpp
    nnue/nnue_misc.cpp
    nnue/network.cpp
    nnue/nnue.cpp
)

target_include_directories(chess_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(chess_engine
    main.cpp
    uci.cpp
)

target_link_libraries(chess_engine PRIVATE chess_core)
