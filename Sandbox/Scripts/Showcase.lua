-- Roll with WASD, jump with Space and return to the starting point with R.
local home

function on_create(self)
    home = scene.get(self, "transform")
    assert(scene.get(self, "body").dynamic and scene.get(self, "mesh"))
    assert(scene.get(self, "script").source and scene.get(self, "audio").source)

    -- Verify the API against transient objects, keeping the authored layout.
    local count = #scene.entities()
    local probe = scene.create("Showcase probe")
    assert(scene.find("Showcase probe") == probe and scene.exists(probe))
    scene.set(probe, "transform", {position = {0, 1, 0}})
    scene.set(probe, "camera", {primary = false, fov = 50})
    scene.set(probe, "light", {intensity = 0.1})
    scene.set(probe, "body", {mass = 2})
    assert(scene.get(probe, "camera").fov == 50)
    assert(scene.get(probe, "light").intensity > 0)
    assert(not scene.overlaps(self, probe))
    scene.impulse(probe, 2, 0, 0)
    assert(scene.get(probe, "body").velocity[1] == 1)
    scene.set(probe, "body", nil)
    assert(not scene.get(probe, "body"))
    local clone = scene.spawn("Prefabs/Orb.prefab.json")
    assert(scene.get(clone, "mesh") and scene.destroy(clone))
    assert(scene.destroy(probe) and #scene.entities() == count)
    scene.stop(self)
    scene.play(self)
end

local function axis(positive, negative)
    return (input.down(positive) and 1 or 0) - (input.down(negative) and 1 or 0)
end

function on_update(self, dt)
    if input.pressed("R") or scene.get(self, "transform").position[2] < -12 then
        scene.set(self, "transform", home)
        scene.set(self, "body", {velocity = {0, 0, 0}})
    end
    local body = scene.get(self, "body")
    local jump = input.pressed("Space") and 4 or 0
    local force = 6 * dt * body.mass
    scene.impulse(self, axis("D", "A") * force, jump * body.mass, axis("S", "W") * force)
    if jump > 0 then scene.play(self) end
end
