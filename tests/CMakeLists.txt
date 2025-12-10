add_executable(smoke_test
    smoke_test.cpp
)

add_test(NAME smoke COMMAND smoke_test)
