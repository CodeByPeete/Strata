# Exercise the editor and its exported player from an unrelated working directory.
string(RANDOM LENGTH 12 suffix)
set(scratch "${CMAKE_CURRENT_BINARY_DIR}/authoring-${suffix}")
set(project "${scratch}/New Project")
set(export "${scratch}/Published")
file(MAKE_DIRECTORY "${scratch}")

function(run expect_success)
    execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${scratch}" TIMEOUT 20
        RESULT_VARIABLE code OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    if((expect_success AND NOT code EQUAL 0) OR (NOT expect_success AND NOT code EQUAL 1))
        message(FATAL_ERROR "${ARGN} exited with ${code}\n${stdout}\n${stderr}")
    endif()
    set(output "${stdout}" PARENT_SCOPE)
endfunction()

set(editor "${EDITOR}" --project "${project}")
run(TRUE ${editor} --new --inspect)
string(JSON count LENGTH "${output}" Entities)
if(NOT count EQUAL 3)
    message(FATAL_ERROR "Unexpected starter scene")
endif()
run(FALSE ${editor} --new)
run(FALSE ${editor} --render "${project}/Game.json")
run(FALSE ${editor} --scene ../Outside.json --inspect)
file(WRITE "${project}/Scripts/Move.lua" [=[
function on_create(self)
    print("diagnostic", self)
end

function on_update(self, dt)
    if input.down("A") then
        local p = scene.get(self, "transform").position
        p[1] = p[1] + 1
        scene.set(self, "transform", {position = p})
    end
end
]=])
file(WRITE "${scratch}/patch.json" [=[
[
  {"op":"test","path":"/Entities/2/ID","value":3},
  {"op":"replace","path":"/Entities/2/Name","value":"Player"},
  {"op":"add","path":"/Entities/2/Script","value":{"Source":"Scripts/Move.lua"}}
]
]=])
run(TRUE ${editor} --patch patch.json --check --inspect)
string(JSON name GET "${output}" Entities 2 Name)
if(NOT name STREQUAL "Player")
    message(FATAL_ERROR "Patch was not applied")
endif()
file(SHA256 "${project}/Scenes/Main.scene.json" original)
file(WRITE "${scratch}/bad.json" [=[[{"op":"replace","path":"/Entities/2/Mesh/Source","value":"gone.glb"}]]=])
run(FALSE ${editor} --patch bad.json)
file(SHA256 "${project}/Scenes/Main.scene.json" current)
if(NOT original STREQUAL current)
    message(FATAL_ERROR "Failed patch overwrote scene")
endif()

file(WRITE "${scratch}/events.json" [=[[{"Tick":0,"Key":65,"Down":true},{"Tick":3,"Key":65,"Down":false}]]=])
run(TRUE ${editor} --simulate 7 --input events.json)
string(JSON x GET "${output}" Entities 2 Transform Position 0)
if(NOT x EQUAL 3)
    message(FATAL_ERROR "Wrong replay result")
endif()
set(expected "${output}")
run(FALSE ${editor} --simulate 2 --input events.json)
run(FALSE ${editor} --export "${project}/Recursive")
file(WRITE "${project}/notes.txt" "do not ship")
run(TRUE ${editor} --export "${export}/")
if(EXISTS "${export}/EditorAssets" OR EXISTS "${export}/Project/notes.txt" OR NOT EXISTS "${export}/Shaders/Mesh.vert.spv")
    message(FATAL_ERROR "Incorrect export contents")
endif()
run(FALSE ${editor} --export "${export}")
file(RENAME "${project}" "${scratch}/Moved")
set(player "${export}/Game${SUFFIX}")
run(TRUE "${player}" --simulate 7 --input events.json)
if(NOT output STREQUAL expected)
    message(FATAL_ERROR "Exported player diverged from editor")
endif()
run(FALSE "${player}" --patch patch.json)
run(TRUE "${EDITOR}" --project "${SAMPLE}" --export "${scratch}/Skywatch")
run(TRUE "${scratch}/Skywatch/Game${SUFFIX}" --simulate 20)
string(JSON count LENGTH "${output}" Entities)
if(NOT count EQUAL 11)
    message(FATAL_ERROR "Showcase scripts leaked entities")
endif()
file(REMOVE_RECURSE "${scratch}")
