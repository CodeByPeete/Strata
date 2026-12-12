-- Driftglass. Two strikers share a zero-gravity rink above the old port.
local tide, flare, puck, leftGate, rightGate, goal, serve
local blue, pink = {0.19, 0.96, 0.96}, {1, 0.32, 0.48}
local white, dim = {0.96, 0.98, 1}, {0.65, 0.75, 0.88}
local gold, ink = {1, 0.78, 0.33}, {0.028, 0.056, 0.123, 0.96}
local target, computerSpeed, localDuel, connected
local left, right, mode, rally, lastPoint, timer, cooldown
local trail, sparks = {}, {}
local function clamp(n, low, high) return math.max(low, math.min(high, n)) end
local function position(id) return scene.get(id, "transform").position end
local function move(id, x, z) scene.set(id, "transform", {position={x, 0.37, z}}) end
local function velocity(x, z) scene.set(puck, "body", {velocity={x, 0, z}}) end
local function axis(a, b) return (input.down(a) and 1 or 0) - (input.down(b) and 1 or 0) end
local function opponent() return connected and "GUEST" or localDuel and "PLAYER 2" or "CPU" end

local function score(x, tint, name, n, width)
    hud.rect(x, 23, width, 62, ink, 15)
    hud.circle(x + 24, 48, 6, tint)
    hud.text(x + 42, 33, 22, name, white)
    hud.text(x + width - 28, 28, 41, tostring(n), tint, "right")
    for i = 1, target do
        hud.rect(x + 20 + (width-103)*(i-1)/target, 64, (width-112)/target, 4, i <= n and tint or {0.15,0.22,0.32}, 2)
    end
end

local function display()
    local width = (connected or localDuel) and 302 or 236
    score(38, blue, "TIDE", left, width)
    score(1242-width, pink, "FLARE  /  "..opponent(), right, width)
    hud.rect(498, 23, 284, 62, ink, 15)
    hud.text(640, 32, 25, "D R I F T G L A S S", white, "center")
    hud.text(640, 59, 15, "OLD PORT     /     FIRST TO "..target, dim, "center")
    hud.rect(38, 651, 1204, 45, ink, 12)
    hud.text(62, 662, 21, "WASD    Tide", blue)
    local hint = connected and "Remote arrows    Flare" or localDuel and "Arrow keys    Flare" or "TAB    Two players"
    hud.text(1217, 662, 21, hint, pink, "right")
    hud.text(640, 662, 20, "P   Pause       /       R   Restart       /       SPACE   Serve", dim, "center")
    if mode == "live" then
        if rally > 1 then
            hud.rect(555, 95, 170, 35, ink, 10)
            hud.text(640, 101, 19, "RALLY   "..rally, gold, "center")
        end
        return
    end
    local primary, secondary, tint
    if mode == "won" then
        primary = (left == target and "TIDE" or "FLARE").." WINS"
        tint = left == target and blue or pink
        secondary = "R   /   NEW MATCH"
    elseif mode == "paused" then
        primary, secondary, tint = "TIME OUT", "P   /   RESUME MATCH", gold
    elseif mode == "goal" then
        primary = lastPoint == 1 and "TIDE SCORES" or "FLARE SCORES"
        tint = lastPoint == 1 and blue or pink
        secondary = "NEXT SERVE IN  "..math.ceil(timer / 60)
    else
        primary, secondary, tint = "SPACE   /   SERVE", "Slide through their gate   /   W or S for a low serve", gold
    end
    hud.rect(412, 450, 456, 98, ink, 18)
    hud.rect(554, 450, 172, 3, tint, 2)
    hud.text(640, 464, 34, primary, tint, "center")
    hud.text(640, 509, 21, secondary, white, "center")
end

local function resetPoint()
    rally, cooldown = 0, 0
    move(tide, -5.85, 0)
    move(flare, 5.85, 0)
    move(puck, 0, 0)
    velocity(0, 0)
    for _, mark in ipairs(trail) do
        mark.x, mark.z = 0, 0
        scene.set(mark.id, "mesh", {visible=false})
    end
end

local function restart()
    mode, left, right, lastPoint, timer = "ready", 0, 0, 0, 0
    resetPoint()
    for _, star in ipairs(sparks) do
        star.life = 0
        scene.set(star.id, "mesh", {visible=false})
    end
end

local function launch()
    mode = "live"
    local direction = lastPoint == 0 and 1 or -lastPoint
    local spin = axis("S","W")
    if lastPoint ~= 0 and not localDuel and not connected then spin = 0 end
    velocity(direction * 7.2, spin ~= 0 and spin*.75 or ((left+right)%2 == 0 and 1 or -1) * 3.8)
    scene.play(serve)
end

local function burst(x, z)
    for i, star in ipairs(sparks) do
        local theta = i * 2.4
        star.x, star.z, star.life = x, z, 22 + i%5
        star.dx, star.dz = math.cos(theta)*0.12, math.sin(theta)*0.12
        scene.set(star.id, "mesh", {visible=true})
    end
end

local function effects()
    local p = position(puck)
    local x,z = p[1],p[3]
    for i, mark in ipairs(trail) do
        scene.set(mark.id, "mesh", {visible=mode == "live"})
        scene.set(mark.id, "transform", {position={mark.x,.14,mark.z}})
        mark.x, mark.z, x, z = x, z, mark.x, mark.z
    end
    for _, star in ipairs(sparks) do
        if star.life > 0 then
            star.life = star.life - 1
            star.x, star.z = star.x + star.dx, star.z + star.dz
            local y = .4 + 1.4*math.sin(math.pi*star.life/26)
            scene.set(star.id, "transform", {position={star.x,y,star.z}, rotation={0,star.life*11,45}})
            if star.life == 0 then scene.set(star.id, "mesh", {visible=false}) end
        end
    end
end

local function point(side, x, z)
    lastPoint = side
    if side == 1 then left = left + 1 else right = right + 1 end
    mode = math.max(left,right) >= target and "won" or "goal"
    timer = 90
    scene.play(goal)
    burst(x,z)
    resetPoint()
end

local function steer(id, side, dx, dz, speed)
    local p = position(id)
    local step = speed / (60 * math.max(1, math.sqrt(dx*dx + dz*dz)))
    local x = side*clamp((p[1] + dx*step)*side, .92, 6.72)
    local z = clamp(p[3] + dz*step, -3.64, 3.64)
    move(id, x, z)
end

local function opponentStep(p)
    if localDuel or connected then
        steer(flare, 1, axis("Right","Left"), axis("Down","Up"), 9)
        return
    end
    local cpu = position(flare)
    local v = scene.get(puck, "body").velocity
    local x = p[1] > 4 and clamp(p[1]+.75, 2, 6.3) or 5.6
    local z = p[3] + v[3]*.077 + .25*math.sin(timer*.05)
    if v[1] < 0 and p[1] < 2 then z = p[3]*.3 end
    steer(flare, 1, (x-cpu[1])*4, (z-cpu[3])*3, computerSpeed)
end

local function play()
    local p = position(puck)
    local x, z = p[1],p[3]
    if scene.entered(puck, rightGate) or x > 8 then
        point(1,x,z)
        return
    elseif scene.entered(puck, leftGate) or x < -8 then
        point(-1,x,z)
        return
    end
    steer(tide, -1, axis("D","A"), axis("S","W"), 9)
    opponentStep(p)
    timer = timer + 1
    cooldown = math.max(0,cooldown-1)
    -- Restitution supplies the normal bounce. Paddle contact adds controlled
    -- speed and angle so a player can aim by using the edge of a striker.
    local v = scene.get(puck, "body").velocity
    -- Keep the simulation on the table plane after grazing post collisions.
    if math.abs(p[2]-.37) > .0001 or math.abs(v[2]) > .0001 then
        move(puck,x,z)
        velocity(v[1],v[3])
    end
    local striker = scene.entered(puck,tide) and tide or scene.entered(puck,flare) and flare
    if striker and cooldown == 0 then
        cooldown = 7
        rally = rally + 1
        local other = position(striker)
        local speed = math.min(15,9+rally*.6)
        local angle = clamp((z-other[3])*.9+v[3]*.025,-1.05,1.05)
        velocity((striker == tide and 1 or -1)*speed*math.cos(angle),speed*math.sin(angle))
        scene.play(puck)
        burst(x,z)
    elseif math.abs(v[1]) < 1.65 then
        velocity(v[1] < 0 and -2.6 or 2.6, v[3])
    end
end

function on_create(self)
    local options = scene.get(self,"script").properties
    target = clamp(math.floor(options.FirstTo), 1, 9)
    computerSpeed = clamp(options.ComputerSpeed, 1, 10)
    localDuel, connected = options.LocalDuel, false
    tide, flare, puck = scene.find("Tide"), scene.find("Flare"), scene.find("Puck")
    leftGate, rightGate = scene.find("Tide gate"), scene.find("Flare gate")
    serve, goal = scene.find("Serve"), scene.find("Goal")
    for i = 1, 9 do
        local id = scene.create("Wake "..i)
        local radius = .43-i*.043
        scene.set(id, "mesh", {source="Cylinder", color={1,.45,.03},emission={.8,.26,.01}})
        scene.set(id, "transform", {scale={radius,.02,radius}})
        trail[i] = {id=id}
    end
    for i = 1, 18 do
        local id = scene.create("Spark "..i)
        scene.set(id,"mesh",{source="Cube",color={1,.61,.09},emission={3,1,.1}})
        scene.set(id,"transform",{scale={.055,.16,.055}})
        sparks[i] = {id=id}
    end
    restart()
    display()
end

function on_update(self, dt)
    connected = input.connected()
    if input.pressed("R") then
        restart()
    elseif input.pressed("Tab") and not connected then
        localDuel = not localDuel
        restart()
    elseif input.pressed("P") and mode == "live" then
        mode = "paused"
    elseif input.pressed("P") and mode == "paused" then
        mode = "live"
        play()
    elseif mode == "ready" and input.pressed("Space") then
        launch()
    elseif mode == "goal" then
        timer = timer - 1
        if timer <= 0 then launch() end
    elseif mode == "live" then
        play()
    end
    scene.pause_physics(mode == "paused")
    if mode ~= "paused" then effects() end
    display()
end
