cmake_minimum_required(VERSION 3.16)
project(BeltProto LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SFML 2.6 COMPONENTS audio graphics window system REQUIRED)

add_executable(BeltProto
    src/main.cpp
    src/Systems.cpp
)

target_include_directories(BeltProto PRIVATE include)
target_link_libraries(BeltProto PRIVATE sfml-audio sfml-graphics sfml-window sfml-system)
