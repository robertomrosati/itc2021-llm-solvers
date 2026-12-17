cmake_minimum_required(VERSION 3.16)
project(itc2021_llm_solver CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O2")

add_executable(itc_solver
  src/main.cpp
  src/xml.cpp
  src/instance.cpp
  src/model.cpp
  src/solution.cpp
  src/moves.cpp
  src/search.cpp
  src/optimize.cpp)
target_compile_options(itc_solver PRIVATE -Wall -Wextra)
