cmake_minimum_required(VERSION 3.15)

add_library(CoopFreelancer SHARED
        src/CoopFreelancer.cpp
        src/CoopFreelancer.h
        src/CoopCore.h
        src/PartnerBody.cpp
        src/PartnerBody.h
        src/UdpSocket.cpp
        src/UdpSocket.h
        # From HITMAN Co-op by Jordan Rodrigues, unchanged (see vendor/hitman-coop/README.md)
        vendor/hitman-coop/CrashGuards.cpp
        vendor/hitman-coop/PartnerPuppet.cpp
        vendor/hitman-coop/PoseHook.cpp
        vendor/hitman-coop/RigScan.cpp
)

target_include_directories(CoopFreelancer PRIVATE src vendor/hitman-coop)

target_link_libraries(CoopFreelancer PRIVATE ZHMModSDK ws2_32)
