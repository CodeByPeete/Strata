-- Moonshift at the foundry. Three relay stations divide the run.
-- The first three platforms are editable in the scene. The rest are
-- specified here as {centre x, top y, width, optional feature}.
local course = {
    {16.2, 0.62, 4.1, "relay"}, {21.7, 0.27, 3.7, "spring"},
    {28.9, 3.11, 3.8}, {34.2, 3.64, 3.4}, {39.8, 3.27, 4.2, "relay"},
    {45.8, 2.45, 3.2}, {51, 3.08, 2.8}, {56, 3.99, 2.55},
    {61.7, 3.49, 3.8}, {67.6, 2.78, 4.9, "relay"}
}
local motor, courier, camera, light, boots, speed, right
local jumpSound, pickup, power, drop, spring
local gears, stations, rotors = {}, {}, {}
local current, lives, score, turns, tick, animation
local viewX, viewY, coyote, buffer, launched, rebounding
local state, message, fading
local brass, black = {1, 0.72, 0.24}, {0.037, 0.08, 0.121, 0.94}
local aqua, white = {0.2, 0.99, 0.88}, {1, 0.974, 0.887}
local sectorNames = {"Assembly", "The lift", "Skyline"}

local function part(name, mesh, point, size, angle)
    local id = scene.create(name)
    scene.set(id, "transform", {position = point, scale = size, rotation = angle})
    scene.set(id, "mesh", {source = mesh})
    return id
end

local function sensor(id, sphere)
    scene.set(id, "body", {dynamic = false, trigger = true, sphere = sphere})
end

local function addRelay(x, y)
    part("Relay", "Models/Relay.glb", {x, y + 0.253, -0.75}, {1, 1, 1})
    local hit = scene.create("Relay switch")
    scene.set(hit, "transform", {position = {x, y + 0.75, 0}, scale = {1.28, 1.5, 1}})
    sensor(hit, false)
    local lamp = part("Relay lamp", "Sphere", {x, y + 1.804, -0.75}, {0.358, 0.358, 0.358})
    scene.set(lamp, "light", {type = "Point", range = 3.45})
    stations[#stations + 1] = {sensor = hit, lamp = lamp, x = x, y = y}
end

local function addSpring(x, y)
    spring = part("Launch pad", "Cube", {x, y + 0.088, 0}, {1.18, 0.176, 2.2})
    scene.set(spring, "mesh", {color = {0, 0.94, 0.75}, emission = {0.06, 1.93, 1.35}})
    sensor(spring, false)
    for i = 0, 2 do
        for sign = -1, 1, 2 do
            local line = part("Lift arrow", "Cube", {x + sign * 0.176, y + 0.54 + 0.44 * i, -0.74},
                {0.47, 0.087, 0.093}, {0, 0, -sign * 36})
            scene.set(line, "mesh", {emission = {0.01, 1.89, 1.21}})
        end
    end
end

local function token(id)
    scene.set(id, "mesh", {emission = {0.56, 0.19, 0.006}})
    gears[id] = true
end

local function buildCourse()
    for i = 2, 3 do
        token(scene.find("Token " .. i))
    end
    for i, segment in ipairs(course) do
        local x, y, width, kind = table.unpack(segment)
        local id = part("Platform " .. (i + 3), "Models/Platform.glb",
            {x, y - 0.5, 0}, {width, 1, 2.38})
        scene.set(id, "body", {dynamic = false, friction = 0, restitution = 0})
        if kind == "relay" then
            addRelay(x, y)
        else
            local height = kind == "spring" and 1.62 or 1.16
            local gear = part("Token " .. (i + 3), "Models/Gear.glb",
                {x, y + height, 0}, {1, 1, 1}, {90, 0, 0})
            sensor(gear, true)
            token(gear)
            if kind == "spring" then addSpring(x, y) end
        end
    end

    for i = 1, #course + 3 do
        local base = scene.get(scene.find("Platform " .. i), "transform").position
        local beam = part("Pillar", "Cube", {base[1], base[2] - 4.21, 0}, {1.31, 7.7, 1.41})
        scene.set(beam, "mesh", {color = {0.021, 0.047, 0.105}})
        local rotor = part("Drive gear", "Models/Gear.glb", {base[1], base[2] - 1.64, 0.83},
            {1.91, 1.91, 1.91}, {90, 0, 0})
        scene.set(rotor, "mesh", {color = {0.45, 0.31, 0.39}})
        rotors[i] = {id = rotor, x = base[1]}
    end
end

local function setRelay(station, lit)
    local color = lit and {0.027, 1, 0.84} or {1, 0.19, 0.015}
    scene.set(station.lamp, "mesh", {color = color, emission = color})
    scene.set(station.lamp, "light", {color = color, intensity = lit and 6.5 or 2.9})
end

local function checkpoint()
    local relay = stations[current]
    local x, y = relay and relay.x or 0, relay and relay.y or 0
    scene.set(motor, "transform", {position = {x, y + 0.567, 0}})
    scene.set(motor, "body", {velocity = {0, 0, 0}})
    viewX, viewY = x + 2.2, y + 1.36
    buffer, coyote, right = 0, 6, 1
    launched, rebounding = false, false
end

local function reset(nextMode)
    current, score, tick, turns, animation, lives = 0, 0, 0, 0, 0, 3
    state, message, fading = nextMode, nil, 0
    for _, relay in ipairs(stations) do setRelay(relay, false) end
    for id in pairs(gears) do
        gears[id] = true
        scene.set(id, "mesh", {visible = true})
    end
    checkpoint()
end

local function announce(label)
    message, fading = label, 75
end

local function collectAndActivate(p)
    for _, hit in ipairs(scene.contacts(motor)) do
        if gears[hit] then
            gears[hit] = false
            score = score + 1
            scene.set(hit, "mesh", {visible = false})
            scene.set(pickup, "transform", {position = p})
            scene.play(pickup)
        end
    end
    local nextRelay = stations[current + 1]
    if nextRelay and p[1] > nextRelay.x + 0.97 then
        announce("Backtrack to the orange relay")
    elseif nextRelay and scene.entered(motor, nextRelay.sensor) then
        setRelay(nextRelay, true)
        current = current + 1
        scene.play(power)
        announce("Relay online   /   Checkpoint saved")
        if current == #stations then
            state = "won"
            checkpoint()
        end
    end
end

local function grounded(p)
    -- Three rays keep footing valid when only the toe overlaps a platform.
    for i = -1, 1 do
        local x = p[1] + i * 0.295
        local hit = scene.raycast({x, p[2], 0}, {x, p[2] - 0.622, 0}, motor)
        if hit and hit.normal[2] > 0.8 then return true end
    end
    return false
end

local function move(p)
    local velocity = scene.get(motor, "body").velocity
    local axis = ((input.down("D") or input.down("Right")) and 1 or 0)
               - ((input.down("A") or input.down("Left")) and 1 or 0)
    if axis ~= 0 then right = axis end
    if input.pressed("Space") or input.pressed("W") or input.pressed("Up") then
        buffer = 8
    else
        buffer = math.max(0, buffer - 1)
    end
    if velocity[2] <= 0.1 and grounded(p) then
        coyote, launched, rebounding = 6, false, false
    else
        coyote = math.max(0, coyote - 1)
    end

    velocity[1] = velocity[1] + (axis * speed - velocity[1]) * 0.44
    velocity[3] = 0
    if scene.entered(motor, spring) and velocity[2] <= 0 then
        velocity[2], buffer, coyote = 9.18, 0, 0
        launched, rebounding = true, true
        scene.play(jumpSound)
        announce("Lift!   Hold right")
    elseif buffer > 0 and coyote > 0 then
        velocity[2], buffer, coyote = 6.04, 0, 0
        launched = true
        turns = turns + 1
        scene.play(jumpSound)
    elseif launched and not rebounding and velocity[2] > 2.73 and
        not (input.down("Space") or input.down("W") or input.down("Up")) then
        velocity[2] = 2.73
    end
    if p[1] < -1.84 then velocity[1] = math.max(velocity[1], 0) end
    scene.set(motor, "body", {velocity = velocity})
    animation = animation + math.abs(velocity[1]) * 0.079
end

local function play()
    local p = scene.get(motor, "transform").position
    if p[2] < -3.2 then
        lives = lives - 1
        scene.play(drop)
        if lives == 0 then state = "lost" end
        checkpoint()
        announce("Back at the last relay")
        return
    end
    collectAndActivate(p)
    if state == "running" then move(p) end
end

local function steam()
    -- Rising sparks are pooled, deterministic and independent of simulation RNG.
    local sparks = {}
    for i = 1, 21 do
        local id = part("Cinder", "Cube", {0, 0, 0}, {0.034, 0.061, 0.027})
        scene.set(id, "mesh", {emission = {3.9, 1.44, 0.09}})
        sparks[i] = id
    end
    return sparks
end

local cinders

local function animate()
    local p = scene.get(motor, "transform").position
    local walk = scene.get(motor, "body").velocity[1]
    local stride = launched and 1 or math.sin(animation) * math.abs(walk) / speed
    local bob = math.abs(stride) * 0.051 + math.sin(tick * 0.092) * 0.019
    scene.set(courier, "transform", {
        position = {p[1], p[2] + bob, 0}, rotation = {0, right * 29, -walk * 1.72}
    })
    for i, id in ipairs(boots) do
        local side = i == 1 and -1 or 1
        scene.set(id, "transform", {
            position = {p[1] + side * (0.117 + stride * 0.104), p[2] - 0.41 + 0.127 * math.max(0, stride * side), -0.063 * side},
            rotation = {0, right * 27, -stride * 21 * side}
        })
    end
    scene.set(light, "transform", {position = {p[1], p[2] + 0.75, 1.51}})
    for i, rotor in ipairs(rotors) do
        if math.abs(p[1] - rotor.x) < 14 then
            scene.set(rotor.id, "transform", {rotation = {90, 0, tick * (i % 2 == 0 and 1 or -1) % 360}})
        end
    end
    for id, visible in pairs(gears) do
        if visible then
            scene.set(id, "transform", {rotation = {90, math.sin(tick * 0.052) * 35, tick * 2 % 360}})
        end
    end
    viewX = viewX + (p[1] + 2.23 - viewX) * 0.102
    viewY = viewY + (math.max(1.19, p[2] + 0.83) - viewY) * 0.054
    for i, id in ipairs(cinders) do
        local age = (tick * 0.0048 + i * 0.381) % 1
        local x = viewX + 8.67 * math.sin(i * 5.09) + math.sin(age * 8 + i)
        local y = viewY - 5 + age * 10
        local size = 0.011 + math.sin(age * math.pi) * 0.034
        scene.set(id, "transform", {
            position = {x, y, -2 - (i % 9) * 0.33}, rotation = {0, 0, 270 * age}, scale = {size, size * 1.65, size}
        })
    end
    scene.set(camera, "transform", {position = {viewX, viewY + 2.44, 9.7}})
    scene.set(camera, "camera", {target = {viewX, viewY, 0}})
end

local function cog(x, y)
    hud.circle(x, y, 13, brass)
    for i = 1, 4 do
        local a = i * math.pi / 4
        local dx, dy = math.cos(a) * 16, math.sin(a) * 16
        hud.line(x - dx, y - dy, x + dx, y + dy, 6, brass)
    end
    hud.circle(x, y, 7, black)
end

local function drawHud()
    scene.set(motor, "script", {properties = {
        Mode = state, Relays = current, Gears = score, Lives = lives, Jumps = turns
    }})
    hud.rect(26, 21, 290, 78, black, 10)
    hud.text(48, 32, 22, "MOONSHIFT    /    0" .. math.min(3, current + 1), brass)
    hud.text(47, 54, 31, sectorNames[math.min(3, current + 1)], white)
    hud.rect(976, 21, 278, 78, black, 10)
    cog(1013, 60)
    hud.text(1043, 43, 30, score .. " / 9", white)
    for i = 1, 3 do
        hud.rect(1146 + (i - 1) * 25, 45, 18, 29, i <= lives and aqua or {0.28, 0.34, 0.39}, 3)
    end
    if state == "ready" then
        hud.rect(417, 34, 446, 217, black, 13)
        hud.text(444, 49, 50, "SWITCHBACK", white)
        hud.text(447, 112, 24, "Land by all three orange relays.", white)
        hud.text(447, 145, 24, "Pick up all nine gears for a perfect run.", aqua)
        hud.text(447, 196, 25, "ENTER    Start your shift", brass)
    elseif state == "won" or state == "lost" then
        local title = state == "lost" and "Out of charge" or (score == 9 and "Perfect shift!" or "Power restored")
        hud.rect(405, 139, 470, 185, black, 15)
        hud.text(640, 161, 40, title, white, "center")
        hud.text(640, 219, 25, "Gears   " .. score .. " / 9     ·     Jumps   " .. turns, aqua, "center")
        hud.text(640, 269, 24, "ENTER    Play again", brass, "center")
    elseif fading > 0 then
        hud.rect(423, 35, 434, 50, black, 9)
        hud.text(640, 45, 26, message, aqua, "center")
    end
    hud.rect(213, 648, 854, 50, black, 9)
    hud.text(640, 660, 23, "A / D    Move      SPACE    Jump      Hold for height      Mint pads    Boost      R    Restart", white, "center")
end

function on_create(self)
    motor, courier, camera, light = self, scene.find("Courier"), scene.find("Chase"), scene.find("Headlamp")
    speed = scene.get(self, "script").properties.Speed or 4.8
    assert(type(speed) == "number" and speed >= 4.68 and speed <= 6, "Speed must be between 4.68 and 6")
    boots = {scene.find("Boot -1"), scene.find("Boot 1")}
    jumpSound, pickup, power, drop = scene.find("Spring"), scene.find("Collect"), scene.find("Power"), scene.find("Drop")
    buildCourse()
    cinders = steam()
    reset("ready")
    animate()
    drawHud()
end

function on_update(self, dt)
    tick = tick + 1
    fading = math.max(0, fading - 1)
    if input.pressed("R") then
        reset("running")
    elseif state == "ready" or state == "lost" or state == "won" then
        if input.pressed("Enter") or (state == "ready" and
            (input.down("D") or input.down("Right") or input.pressed("Space"))) then
            reset("running")
            move(scene.get(self, "transform").position)
        end
    elseif state == "running" then
        play()
    end
    animate()
    drawHud()
end
