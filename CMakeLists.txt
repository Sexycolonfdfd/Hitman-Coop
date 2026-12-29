cmake_minimum_required(VERSION 3.15)

set(ENGINE vendor/hitman-coop) # HITMAN Co-op by Jordan Rodrigues, unchanged (see its README.md)

add_library(CoopFreelancer SHARED
        src/CoopFreelancer.cpp
        src/CoopFreelancer.h
        src/CoopCore.h
        src/CodeSocket.cpp
        src/CodeSocket.h
        src/Trainer.cpp
        src/Campaign.cpp
        src/Campaign.h
        src/Money.cpp
        src/Money.h
        src/Trainer.h
        ${ENGINE}/SdkWorld.cpp
        ${ENGINE}/CrashGuards.cpp
        ${ENGINE}/PartnerPuppet.cpp
        ${ENGINE}/PoseHook.cpp
        ${ENGINE}/RigScan.cpp
        ${ENGINE}/WorldScript.cpp
        ${ENGINE}/BlackBox.cpp
        ${ENGINE}/Log.cpp
        ${ENGINE}/GamePause.cpp
        ${ENGINE}/BoneProbe.cpp
        ${ENGINE}/core/Connection.cpp
        ${ENGINE}/core/GameEvents.cpp
        ${ENGINE}/core/Interpolation.cpp
        ${ENGINE}/core/Protocol.cpp
        ${ENGINE}/core/Session.cpp
        ${ENGINE}/core/Socket.cpp
)

target_include_directories(CoopFreelancer PRIVATE src ${ENGINE})
target_link_libraries(CoopFreelancer PRIVATE ZHMModSDK ws2_32 iphlpapi)
