cmake_minimum_required(VERSION 3.16)
project(autonomous_pi LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fpermissive")

find_package(Threads REQUIRED)
find_package(OpenCV REQUIRED)
find_package(sdbus-c++ REQUIRED)
find_package(ncnn REQUIRED)

add_executable(perception_daemon src/perception/perception_main.cpp)
target_include_directories(perception_daemon PRIVATE
    src/generated
    src/hal
    src/perception
    ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(perception_daemon PRIVATE
    ${OpenCV_LIBS}
    SDBusCpp::sdbus-c++
    ncnn
    Threads::Threads
)

add_executable(control_daemon src/control/control_main.cpp)
target_include_directories(control_daemon PRIVATE src/generated)
target_link_libraries(control_daemon PRIVATE
    SDBusCpp::sdbus-c++
    Threads::Threads
)