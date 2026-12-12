strata_dependency(enet lsalzman/enet refs/tags/v1.3.18
    28603c895f9ed24a846478180ee72c7376b39b4bb1287b73877e5eae7d96b0dd
    SOURCE_SUBDIR sources-only)
FetchContent_MakeAvailable(enet)
# Keep the library's developer install rules out of the game distribution.
add_subdirectory("${enet_SOURCE_DIR}" "${enet_BINARY_DIR}" EXCLUDE_FROM_ALL)
if(MSVC)
    target_link_libraries(enet PRIVATE winmm ws2_32)
endif()

target_sources(StrataCore PRIVATE Engine/Network/Session.cpp Engine/Network/Snapshot.cpp)
target_include_directories(StrataCore SYSTEM PRIVATE "${enet_SOURCE_DIR}/include")
target_link_libraries(StrataCore PRIVATE enet)

if(BUILD_TESTING)
    add_executable(NetworkTests Tests/NetworkTests.cpp)
    target_link_libraries(NetworkTests PRIVATE StrataCore)
    foreach(case Endpoints Snapshots Loopback Mismatch)
        add_test(NAME Network.${case} COMMAND NetworkTests ${case} "${CMAKE_CURRENT_SOURCE_DIR}/Tests")
        set_tests_properties(Network.${case} PROPERTIES TIMEOUT 20)
    endforeach()
    foreach(case AnimationPackets Skywatch)
        add_test(NAME Network.${case} COMMAND NetworkTests ${case} "${CMAKE_CURRENT_SOURCE_DIR}/Sandbox")
        set_tests_properties(Network.${case} PROPERTIES TIMEOUT 20)
    endforeach()
    add_test(NAME Network.Driftglass COMMAND NetworkTests Driftglass "${CMAKE_CURRENT_SOURCE_DIR}/Games/Driftglass")
    set_tests_properties(Network.Driftglass PROPERTIES TIMEOUT 20)
endif()
