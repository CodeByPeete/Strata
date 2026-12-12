-- Coast sections and hoops recycle ahead of a fixed flight plane (Z = 0).
-- Every sector changes the pace and the amount of time available to steer.
local sectors = {
    {name = "Solstice Bay", speed = 16, gates = {
        {0, 4.4}, {3.8, 4.4}, {4.9, 6.7}, {-1.5, 6.4},
        {-4.6, 4.1}, {-2.6, 7.3}, {2.8, 6.4}, {0, 4.7}
    }},
    {name = "Copper Reach", speed = 22, gates = {
        {-5.6, 4.5}, {-1, 7.3}, {4.6, 6.4}, {0, 4.2},
        {2.8, 7.8}, {5.4, 3.9}, {-1.5, 5.2}, {-4.8, 7.4}
    }},
    {name = "Nightfall", speed = 28, gates = {
        {2.1, 5.5}, {5.7, 7.4}, {2.4, 4.1}, {-5.2, 4.4},
        {1.8, 7.8}, {5.3, 5.1}, {-1.8, 7.7}, {0, 4.4}
    }}
}
local route, hoops, reaches, jets = {}, {}, {}, {}
local kite, camera, launch, pass, miss, arrival
local sun, sky, stars, glow, cruise
local distance, completed, score, combo, best, lives, clock
local x, y, vx, vy, mode, burst, feedback, result
local lastMode, lastCompleted, lastCruise
local stride = 32
local warm, ice = {1, 0.76, 0.31}, {0.25, 0.96, 0.94}
local ink, white = {0.052, 0.067, 0.15, 0.91}, {1, 0.98, 0.93}

local function clamp(v, low, high)
    return math.max(low, math.min(high, v))
end

local function nextGate()
    return route[math.min(completed + 1, #route)]
end

local function placeHoop(hoop, index)
    local gate = route[index]
    hoop.index = index
    if not gate then
        scene.set(hoop.id, "mesh", {visible = false})
        return
    end
    scene.set(hoop.id, "mesh", {visible = true})
    scene.set(hoop.id, "transform", {position = {gate.x, gate.y, distance - gate.distance}})
end

local function speed(gate)
    return gate.sector.speed * (cruise and 0.65 or 1)
end

local function exhaust(side, length, roll)
    -- Apply the same ZYX rotation as GLM to the nozzle attachment point.
    local pitch, yaw = math.rad(vy * 1.65), math.rad(-vx * 1.35)
    local offset = 0.936 + length * 0.41
    local h = 0.094 * math.cos(pitch) - offset * math.sin(pitch)
    local d = 0.094 * math.sin(pitch) + offset * math.cos(pitch)
    local w = side * 0.593 * math.cos(yaw) + d * math.sin(yaw)
    return {
        x + w * math.cos(roll) - h * math.sin(roll),
        y + w * math.sin(roll) + h * math.cos(roll),
        d * math.cos(yaw) - side * 0.593 * math.sin(yaw)
    }
end

local function pose()
    -- Link the sunset to distance so both flight modes share the same landmarks.
    local dusk = clamp((distance - 220) / 540, 0, 1)
    scene.set(sun, "transform", {position = {28, 32 - 41 * dusk, -180}})
    scene.set(sky, "light", {
        color = {1 - 0.48 * dusk, 0.57 - 0.31 * dusk, 0.34 + 0.45 * dusk}
    })
    scene.set(stars, "mesh", {
        visible = dusk > 0.25, emission = {4.1 * dusk, 3.7 * dusk, 5 * dusk}
    })
    scene.set(glow, "transform", {position = {x, y + 0.67, 1.8}})
    scene.set(glow, "light", {intensity = 1.56 + burst * 0.117})

    local bank = -vx * 3.9
    local angle = math.rad(bank)
    scene.set(kite, "transform", {
        position = {x, y, 0}, rotation = {vy * 1.65, -vx * 1.35, bank}
    })
    local eye = {x * 0.87, y + 1.95, 7.2}
    local aim = {x * 0.83, y - 0.6, -16}
    scene.set(camera, "transform", {position = eye})
    scene.set(camera, "camera", {target = aim, fov = 57 + 0.29 * (nextGate().sector.speed - 16)})
    for i, side in ipairs({-1, 1}) do
        local length = 0.81 + math.sin(clock * 2.3) * 0.073
        if mode == "ready" then length = 0.38 end
        if burst > 0 then length = length + burst / 36 end
        scene.set(jets[i], "transform", {
            position = exhaust(side, length, angle),
            scale = {0.144, 0.124, length}, rotation = {vy * 1.65, -vx * 1.35, bank}
        })
    end
end

local function reset(nextMode)
    clock, distance, completed = 0, 0, 0
    score, combo, best, lives, burst = 0, 0, 0, 3, 0
    feedback, result, mode = 0, nil, nextMode
    x, y, vx, vy = 0, 4.4, 0, 0
    for i, hoop in ipairs(hoops) do placeHoop(hoop, i) end
    for i, id in ipairs(reaches) do
        scene.set(id, "transform", {position = {0, 0, -72 * (i - 1)}})
    end
    if nextMode == "flying" then scene.play(launch) end
    pose()
end

local function cross(gate)
    local offset = math.sqrt((x - gate.x)^2 + (y - gate.y)^2)
    completed = completed + 1
    feedback = 46
    if offset <= 2.65 then
        combo = combo + 1
        best = math.max(best, combo)
        local bonus = 100 + 10 * math.min(combo - 1, 10)
        if offset < 0.84 then bonus = bonus + 75 end
        score, burst = score + bonus, 26
        result = (offset < 0.84 and "BULLSEYE   +" or "CLEAR   +") .. bonus
        scene.play(pass)
    else
        combo = 0
        lives = lives - 1
        result = "MISSED   -1"
        scene.play(miss)
    end
    if lives == 0 then
        mode = "lost"
    elseif completed == #route then
        mode = "won"
        scene.play(arrival)
    end
end

local function axis(positive, alternate, negative, other)
    return ((input.down(positive) or input.down(alternate)) and 1 or 0)
         - ((input.down(negative) or input.down(other)) and 1 or 0)
end

local function advance(dt)
    local gate = nextGate()
    local steer = axis("D", "Right", "A", "Left")
    local climb = axis("W", "Up", "S", "Down")
    vx = vx + (steer * 8.55 - vx) * 0.178
    vy = vy + (climb * 6.6 - vy) * 0.178
    x = clamp(x + dt * vx, -6.4, 6.4)
    y = clamp(y + dt * vy, 2.15, 9.0)
    distance = distance + speed(gate) * dt
    if distance >= gate.distance then cross(gate) end

    for i, id in ipairs(reaches) do
        local z = distance - 72 * (i - 1)
        if z > 58 then z = z - math.ceil((z - 58) / 288) * 288 end
        scene.set(id, "transform", {position = {0, 0, z}})
    end
    for _, hoop in ipairs(hoops) do
        local placed = route[hoop.index]
        if placed then
            local z = distance - placed.distance
            if z > 10 then
                placeHoop(hoop, hoop.index + #hoops)
            else
                scene.set(hoop.id, "transform", {position = {placed.x, placed.y, z}})
            end
        end
    end
    pose()
end

local function insignia(x0, y0)
    for i = 0, 2 do
        local offset = 12 - i * 4
        hud.line(x0 - offset, y0 - 12 + i * 9, x0, y0 - 5 + i * 7, 3, warm)
        hud.line(x0 + offset, y0 - 12 + i * 9, x0, y0 - 5 + i * 7, 3, warm)
    end
end

local function gauges(gate)
    hud.rect(26, 22, 303, 81, ink, 12)
    insignia(60, 62)
    hud.text(90, 31, 32, gate.sector.name, white)
    hud.text(92, 68, 20, string.format("SECTOR  %02d   /   03", gate.chapter), warm)
    hud.rect(965, 22, 289, 81, ink, 12)
    hud.text(987, 29, 34, string.format("%06d", score), white)
    hud.text(987, 69, 19, "SCORE", warm)
    hud.text(1230, 69, 19, "CHANCES", warm, "right")
    for i = 1, 3 do
        hud.rect(1134 + (i - 1) * 33, 41, 28, 12, i <= lives and ice or {0.32, 0.26, 0.34}, 3)
    end

    hud.rect(31, 637, 1218, 57, ink, 12)
    hud.text(54, 652, 22, string.format("GATE   %02d / %02d", completed, #route), white)
    for i = 1, #route do
        local color = i <= completed and ice or (i == completed + 1 and warm or {0.32, 0.26, 0.36})
        hud.rect(242 + (i - 1) * 33 + math.floor((i - 1) / 8) * 13, 660, 27, 11, color, 3)
    end
    hud.text(1224, 650, 25, math.floor(speed(gate) * 3.6 + 0.5) .. " km/h", white, "right")
end

local function compass(gate)
    -- Face-on instrument. A stationary cross marks the ship's centreline.
    local u, v = 1162, 516
    hud.rect(u - 86, v - 80, 172, 172, ink, 15)
    hud.line(u - 65, v, u + 65, v, 1, {1, 1, 1, 0.36})
    hud.line(u, v - 57, u, v + 57, 1, {1, 1, 1, 0.36})
    local dx = (gate.x - x) * 6
    local dy = (y - gate.y) * 6
    local color = dx^2 + dy^2 < 15.9^2 and ice or warm
    hud.circle(u + dx, v + dy, 16, color)
    hud.circle(u + dx, v + dy, 12, ink)
    hud.circle(u, v, 4, white)
    hud.text(u, v + 55, 22, math.ceil(gate.distance - distance) .. " m", white, "center")
    if feedback > 0 then
        hud.rect(503, 34, 274, 42, ink, 8)
        hud.text(640, 41, 24, result, combo > 0 and ice or warm, "center")
    end
end

local function drawHud()
    local gate = nextGate()
    if mode ~= lastMode or completed ~= lastCompleted or cruise ~= lastCruise then
        scene.set(kite, "script", {properties = {
            Mode = mode, Score = score, Streak = combo, Gates = completed, Chances = lives, Cruise = cruise
        }})
        lastMode, lastCompleted, lastCruise = mode, completed, cruise
    end
    gauges(gate)
    if mode == "flying" then
        compass(gate)
        return
    end
    if mode == "ready" then
        hud.rect(41, 204, 386, 295, ink, 18)
        hud.text(73, 228, 21, cruise and "CANYON CIRCUIT    /    CRUISE" or "CANYON CIRCUIT    /    RACE", ice)
        hud.text(70, 258, 62, "DUSKWING", white)
        hud.text(74, 343, 24, "Fly through 24 gold gates.", white)
        hud.text(74, 375, 24, "Three misses end the run.", white)
        hud.rect(73, 426, 225, 47, warm, 8)
        hud.text(316, 439, 20, "C   Mode", white)
        hud.text(185, 436, 23, "SPACE   /   Launch", ink, "center")
    else
        local title = mode == "won" and "Circuit complete" or (mode == "lost" and "Signal lost" or "Flight paused")
        hud.rect(418, 208, 444, 214, ink, 16)
        hud.text(640, 237, 43, title, white, "center")
        hud.text(640, 304, 25, "Best streak   " .. best .. "     /     Score   " .. score, ice, "center")
        hud.text(640, 359, 26, mode == "paused" and "P    Resume" or "SPACE    Fly again      C    Mode", warm, "center")
    end
    hud.rect(278, 567, 724, 49, ink, 10)
    hud.text(640, 578, 23, "A / D    Bank        W / S    Climb & dive        P    Pause        R    Retry", white, "center")
end

function on_create(self)
    kite, camera = self, scene.find("Chase")
    sun, sky, stars, glow = scene.find("Sunset"), scene.find("Sunlight"), scene.find("Stars"), scene.find("Glow")
    cruise = scene.get(self, "script").properties.Cruise == true
    launch, pass, miss, arrival = scene.find("Launch"), scene.find("Pass"), scene.find("Miss"), scene.find("Arrival")
    for chapter, sector in ipairs(sectors) do
        for _, p in ipairs(sector.gates) do
            route[#route + 1] = {
                x = p[1], y = p[2], distance = 24 + #route * stride,
                sector = sector, chapter = chapter
            }
        end
    end
    for i = 1, 4 do reaches[i] = scene.find("Reach " .. i) end
    for i = 1, 5 do hoops[i] = {id = scene.find("Hoop " .. i)} end
    jets = {scene.find("Jet -1"), scene.find("Jet 1")}
    reset("ready")
    drawHud()
end

function on_update(self, dt)
    if input.pressed("R") then
        reset("flying")
    elseif mode == "ready" or mode == "lost" or mode == "won" then
        if input.pressed("C") then
            cruise = not cruise
            reset("ready")
        end
        if input.pressed("Space") or input.pressed("Enter") then
            reset("flying")
        elseif mode == "ready" then
            clock = clock + 1
            y = 4.4 + 0.103 * math.sin(clock * 0.041)
            pose()
        end
    elseif input.pressed("P") then
        mode = mode == "paused" and "flying" or "paused"
    elseif mode == "flying" then
        clock = clock + 1
        burst, feedback = math.max(0, burst - 1), math.max(0, feedback - 1)
        advance(dt)
    end
    drawHud()
end
