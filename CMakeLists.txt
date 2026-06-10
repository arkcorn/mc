cmake_minimum_required(VERSION 3.10)
project(mc CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

file(GLOB SOURCES src/*.cpp)
add_executable(mc ${SOURCES})

find_package(glfw3 REQUIRED)
find_package(Threads REQUIRED)
target_link_libraries(mc glfw Threads::Threads)
if(UNIX AND NOT APPLE)
  target_link_libraries(mc m)
endif()
