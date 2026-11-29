cmake_minimum_required(VERSION 3.16)
project(os_challenge LANGUAGES C)

find_package(Threads REQUIRED)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(server
    src/main.c
    src/server.c
    src/Hash.c
    src/Cache.c
    src/solver.c
)

target_include_directories(server PRIVATE src)
target_compile_options(server PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(server PRIVATE Threads::Threads)
