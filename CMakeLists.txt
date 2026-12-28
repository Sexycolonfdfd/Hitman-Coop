cmake_minimum_required(VERSION 3.15)

add_library(CoopFreelancer SHARED
        src/CoopFreelancer.cpp
        src/CoopFreelancer.h
        src/CoopCore.h
        src/UdpSocket.cpp
        src/UdpSocket.h
)

target_link_libraries(CoopFreelancer PRIVATE ZHMModSDK ws2_32)
