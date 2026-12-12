include(FetchContent)
find_package(Threads REQUIRED)

FetchContent_Declare(reactphysics3d
    URL https://codeload.github.com/DanielChappuis/reactphysics3d/tar.gz/refs/tags/v0.10.2
    URL_HASH SHA256=95b4f3ed87cbb6515d751b4df90b5860cf62b7e03306f05340639f81e60bfb32)
FetchContent_Declare(lua
    URL https://www.lua.org/ftp/lua-5.4.8.tar.gz
    URL_HASH SHA256=4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae)
FetchContent_Declare(miniaudio
    URL https://codeload.github.com/mackron/miniaudio/tar.gz/refs/tags/0.11.23
    URL_HASH SHA256=1062155cc5882b55c48cb37f57a4dc783669e83ae0838535c62b206eeb1587a6
    SOURCE_SUBDIR extras/unused)
FetchContent_MakeAvailable(reactphysics3d lua miniaudio)
if(MSVC)
    # ReactPhysics3D 0.10.2 uses system_clock in its public DefaultLogger.h
    # without including <chrono>. MSVC does not pull it in via <mutex>.
    target_compile_options(reactphysics3d PUBLIC /FIchrono)
endif()

# Build the embedded language without its command line tools, debug, I/O or OS libraries.
# Compiling Lua as C++ makes its error paths unwind C++ objects in native callbacks.
set(lua_sources
    lapi.c lauxlib.c lbaselib.c lcode.c lctype.c ldebug.c ldo.c ldump.c
    lfunc.c lgc.c llex.c lmathlib.c lmem.c lobject.c lopcodes.c lparser.c
    lstate.c lstring.c lstrlib.c ltable.c ltablib.c ltm.c lundump.c
    lutf8lib.c lvm.c lzio.c)
list(TRANSFORM lua_sources PREPEND "${lua_SOURCE_DIR}/src/")
set_source_files_properties(${lua_sources} PROPERTIES LANGUAGE CXX)
add_library(lua STATIC ${lua_sources})
target_include_directories(lua SYSTEM PUBLIC "${lua_SOURCE_DIR}/src")

add_library(miniaudio STATIC "${miniaudio_SOURCE_DIR}/miniaudio.c")
target_include_directories(miniaudio SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
target_link_libraries(miniaudio PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(APPLE)
    target_link_libraries(miniaudio PRIVATE "-framework CoreAudio" "-framework AudioToolbox" "-framework CoreFoundation")
endif()

target_sources(StrataCore PRIVATE
    Engine/Simulation/AudioSystem.cpp
    Engine/Simulation/PhysicsWorld.cpp
    Engine/Simulation/ScriptComponents.cpp
    Engine/Simulation/ScriptHud.cpp
    Engine/Simulation/ScriptInstance.cpp
    Engine/Simulation/Simulation.cpp
    Engine/Simulation/WaveRecorder.cpp)
target_link_libraries(StrataCore PRIVATE lua miniaudio ReactPhysics3D::reactphysics3d)

if(BUILD_TESTING)
    add_executable(SimulationTests Tests/SimulationTests.cpp)
    target_link_libraries(SimulationTests PRIVATE StrataCore)
    foreach(case Timesteps SingleStep Physics BodyControls Raycasts Triggers Contacts Input
        ScriptLifecycle ScriptPhysics ScriptProperties ScriptPropertyErrors ScriptErrors
        AudioErrors SpatialAudio WaveOutput WaveFailures Showcase)
        add_test(NAME Simulation.${case} COMMAND SimulationTests ${case} "${CMAKE_CURRENT_SOURCE_DIR}/Sandbox")
        set_tests_properties(Simulation.${case} PROPERTIES TIMEOUT 20)
    endforeach()
endif()
