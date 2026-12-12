-- Roll with WASD, jump with Space and return to the starting point with R.
local home

function on_create(self)
    scene.pause_physics(false)
    assert(type(input.connected()) == "boolean")
    home = scene.get(self, "transform")
    assert(scene.get(self, "body").dynamic and scene.get(self, "mesh"))
    assert(scene.get(self, "script").source and scene.get(self, "audio").source)

    -- Verify the API against transient objects, keeping the authored layout.
    local count = #scene.entities()
    local tower = scene.find("Lighthouse")
    if tower then
        local beacon = scene.find("Beacon")
        if beacon and scene.parent(beacon) == tower then
            assert(#scene.children(tower) >= 1 and scene.world_position(beacon)[2])
        end
    end
    local probe = scene.create("Showcase probe")
    assert(scene.find("Showcase probe") == probe and scene.exists(probe))
    scene.set(probe, "transform", {position = {0, 1, 0}})
    scene.set(probe, "camera", {primary = false, fov = 50, min_aspect = 1.25})
    scene.set(probe, "light", {type = "Spot", intensity = 0.1, range = 3, inner_angle = 15, outer_angle = 24})
    scene.set(probe, "mesh", {source = "Models/Lighthouse.glb", animation = "Gale",
        animation_time = 0.25, animation_speed = -1, animation_loop = false})
    local pennant = scene.get(probe, "mesh")
    assert(pennant.animation == "Gale" and pennant.animation_time == 0.25)
    assert(pennant.animation_speed == -1 and not pennant.animation_loop)
    scene.set(probe, "body", {mass = 2, trigger = true, gravity = false, lock_rotation = true})
    assert(scene.get(probe, "body").trigger and #scene.contacts(probe) == 0)
    assert(not scene.entered(self, probe) and not scene.exited(self, probe))
    assert(not scene.raycast({0, 1, 0}, {0, 0, 0}, self))
    assert(scene.get(probe, "camera").fov == 50 and scene.get(probe, "camera").min_aspect == 1.25)
    local lamp = scene.get(probe, "light")
    assert(lamp.intensity > 0 and lamp.type == "Spot" and lamp.range == 3)
    assert(lamp.inner_angle == 15 and lamp.outer_angle == 24)
    assert(not scene.overlaps(self, probe))
    scene.impulse(probe, 2, 0, 0)
    assert(scene.get(probe, "body").velocity[1] == 1)
    scene.set(probe, "body", nil)
    assert(not scene.get(probe, "body"))
    local clone = scene.spawn("Prefabs/Orb.prefab.json")
    assert(scene.get(clone, "mesh") and scene.destroy(clone))
    local child = scene.duplicate(probe)
    scene.reparent(child, probe)
    assert(scene.children(probe)[1] == child and scene.world_position(child)[2] == 2)
    scene.reparent(child, nil)
    assert(not scene.parent(child))
    scene.reparent(child, probe)
    assert(scene.destroy(probe) and not scene.exists(child) and #scene.entities() == count)
    scene.stop(self)
    scene.play(self)
end

local function axis(positive, negative)
    return (input.down(positive) and 1 or 0) - (input.down(negative) and 1 or 0)
end

function on_update(self, dt)
    if input.pressed("R") or scene.get(self, "transform").position[2] < -12 then
        scene.set(self, "transform", home)
        scene.set(self, "body", {velocity = {0, 0, 0}, angular_velocity = {0, 0, 0}})
    end
    local body = scene.get(self, "body")
    local settings = scene.get(self, "script").properties
    local jump = input.pressed("Space") and (settings.jumpSpeed or 4) or 0
    local force = (settings.acceleration or 6) * dt * body.mass
    scene.impulse(self, axis("D", "A") * force, jump * body.mass, axis("S", "W") * force)
    if jump > 0 then scene.play(self) end
    hud.rect(26, 642, 510, 52, {0.03,0.07,0.12,0.90}, 12)
    hud.circle(54, 668, 8, {1,0.68,0.18})
    hud.line(77, 658, 77, 678, 1, {0.47,0.7,0.8})
    hud.text(94, 654, 23, "WASD   Roll      SPACE   Jump      R   Reset", {0.91,0.99,1})
end
