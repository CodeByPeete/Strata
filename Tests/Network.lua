-- Arrow keys belong to the guest. Host controls use separate axes.
function on_update(self)
    local p = scene.get(self, "transform").position
    if input.down("Up") then p[1] = p[1] + 1 end
    if input.pressed("Left") then p[2] = p[2] + 1 end
    if input.pressed("Space") then p[3] = p[3] + 1 end
    scene.set(self, "transform", {position = p})
    scene.set(self, "mesh", {visible = input.connected()})
    hud.text(40, 20, 32, input.connected() and "guest" or "local", {1, 0.6, 0.1})
end
