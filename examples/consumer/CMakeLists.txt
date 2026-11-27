# A stand-alone project that uses an installed metashift:
#   cmake -S examples/consumer -B build/consumer -DCMAKE_PREFIX_PATH=<install prefix>
cmake_minimum_required(VERSION 3.30)
project(metashift_consumer LANGUAGES CXX)

find_package(metashift 0.1 CONFIG REQUIRED)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE metashift::metashift)
