-- Each route lays down a terrace of stepping stones. Trace a simple path
-- with WASD to add a garden. The last stone is always the golden sun.
local gardens = {
    {"First petals", "DWAWDD"},
    {"Water lily", "WDSDDWAWD"},
    {"Bent reed", "SDDWAWDDWAAA"},
    {"Sun shower", "WASAWWDWDSDWDSS"},
    {"Wild honey", "WDWWDSDWDSSSASAAWDW"},
    {"The long way", "DDDDWAAAAWDWDDDDWAAAAA"},
    {"Cherry grove", "AWWDSDSDWDWWDWAAASAWWDDD"},
    {"Moon bridge", "WASAAWWWDWAWDDSDWDDSASDSASD"},
    {"Full bloom", "WDSDWDDSDWWAWDWWAAASAASDSDWDW"}
}
local dirs = {
    W = {0, -1, 180, "Up"}, A = {-1, 0, -90, "Left"},
    S = {0, 1, 0, "Down"}, D = {1, 0, 90, "Right"}
}
local tiles, grid, trail = {}, {}, {}
local orchard, pip, guide, petals, koi, hop, chime, back
local stage, clock, hints = 1, 0, 0
local title, solved, stuck, showing = true, false, false, false
local animation, pending, message, untilTick
local hopTicks = 10

local function position(tile)
    return {tile.x, 0, tile.z}
end

local function placeStone(tile, source)
    scene.set(tile.id, "mesh", {source = "Models/" .. source .. ".glb", visible = true})
end

local function buildGarden(index)
    stage, grid, trail = index, {}, {}
    animation, pending, message = nil, nil, nil
    solved, stuck, showing = false, false, false
    scene.set(guide, "mesh", {visible = false})
    for _, tile in ipairs(tiles) do
        scene.destroy(tile.id)
    end
    tiles = {}

    local minX, maxX, minZ, maxZ = 0, 0, 0, 0
    local x, z = 0, 0
    local recipe = gardens[index][2]
    for i = 1, #recipe + 1 do
        local key = x + 32 * z
        assert(not grid[key], "Garden route intersects itself")
        local tile = {
            id = scene.create("Stone " .. i), order = i, key = key, x = x, z = z,
            sun = i == #recipe + 1
        }
        grid[key], tiles[i] = tile, tile
        minX, maxX = math.min(minX, x), math.max(maxX, x)
        minZ, maxZ = math.min(minZ, z), math.max(maxZ, z)
        if not tile.sun then
            local dir = dirs[recipe:sub(i, i)]
            x, z = x + dir[1], z + dir[2]
        end
    end

    local scale = math.min(1.48, 5.85 / (maxX - minX + 1), 5.85 / (maxZ - minZ + 1))
    for _, tile in ipairs(tiles) do
        tile.x = scale * (tile.x - (minX + maxX) * 0.5)
        tile.z = scale * (tile.z - (minZ + maxZ) * 0.5)
        scene.set(tile.id, "transform", {position = position(tile), scale = {scale, 1, scale}})
        placeStone(tile, tile.sun and "Sun" or "Step")
    end
    scene.set(guide, "transform", {scale = {scale, 1, scale}})
    scene.set(pip, "transform", {position = position(tiles[1]), rotation = {0, 16, 0}})
    trail[1] = tiles[1]
    tiles[1].used = true
end

local function notice(text)
    message, untilTick = text, clock + 92
end

local function hint()
    hints = hints + 1
    -- All nine gardens have a unique solution, checked by enumerating their paths.
    for i, tile in ipairs(trail) do
        if tile.order ~= i then
            notice("Undo to step " .. (i - 1) .. " with Z")
            return
        end
    end
    local nextTile = tiles[#trail + 1]
    scene.set(guide, "transform", {position = position(nextTile)})
    scene.set(guide, "mesh", {visible = true})
    showing = true
    notice("Hop to the four lights")
end

local function neighbor(tile, dir)
    return grid[tile.key + dir[1] + dir[2] * 32]
end

local function canLeave(tile)
    for _, dir in pairs(dirs) do
        local adj = neighbor(tile, dir)
        if adj and not adj.used and (not adj.sun or #trail == #tiles - 1) then
            return true
        end
    end
    return false
end

local function jump(key)
    local current = trail[#trail]
    local undo = key == "Z"
    local target
    if undo then
        if #trail == 1 then return end
        current.used = false
        table.remove(trail)
        target = trail[#trail]
        placeStone(target, "Step")
    else
        target = neighbor(current, dirs[key])
        if not target then
            notice("Stay on the stones")
            return
        end
        if target.used then
            notice("One visit per stone")
            return
        end
        if target.sun and #trail < #tiles - 1 then
            notice("Save the sun for last")
            return
        end
        placeStone(current, "Blossom")
        target.used = true
        trail[#trail + 1] = target
    end

    local facing = math.deg(math.atan(target.x - current.x, target.z - current.z))
    animation = {from = current, to = target, yaw = facing, tick = 0}
    scene.set(guide, "mesh", {visible = false})
    scene.set(hop, "transform", {position = position(target)})
    scene.play(undo and back or hop)
    showing, message, stuck = false, nil, false
end

local function hopFrame()
    local a = animation
    a.tick = a.tick + 1
    local t = a.tick / hopTicks
    local x, z = a.from.x + (a.to.x - a.from.x) * t, a.from.z + (a.to.z - a.from.z) * t
    scene.set(pip, "transform", {
        position = {x, 1.91 * t * (1 - t), z}, rotation = {0, a.yaw, 0}
    })
    if a.tick < hopTicks then return end
    animation = nil
    if a.to.sun then
        solved = true
        pending = nil
        scene.play(chime)
        scene.set(pip, "transform", {rotation = {0, 16, 0}})
    else
        stuck = not canLeave(a.to)
    end
end

local function drift()
    for i, fish in ipairs(koi) do
        local phase = clock * 0.012 + i * 3.5
        local x = 2.23 * math.sin(phase)
        local z = fish.side * 3.88 + 0.397 * math.cos(phase)
        local yaw = math.deg(math.atan(2.23 * math.cos(phase), -0.397 * math.sin(phase)))
        scene.set(fish.id, "transform", {
            position = {x, -0.395, z}, rotation = {0, yaw + 7 * math.sin(clock * 0.192), 0}
        })
    end
    for i, id in ipairs(petals) do
        local t = (clock * (solved and 0.008 or 0.002) + i * 0.618) % 1
        local x = 5.45 * math.sin(i * 3.78) + 1.24 * t
        local z = 3.52 * math.cos(i * 2.746) + 0.29 * math.sin(7 * t)
        scene.set(id, "transform", {
            position = {x, 3.65 - t * 4.2, z}, rotation = {540 * t, i * 11, 360 * t}
        })
    end
end

local pine, paper, pink = {0.05, 0.2, 0.21, 0.96}, {1, 0.975, 0.88}, {1, 0.59, 0.61}
local jade, honey = {0.62, 0.91, 0.78}, {1, 0.83, 0.33}
local function blossom(x, y, radius)
    for i = 1, 5 do
        local a = i * math.pi * 0.4 - math.pi / 2
        hud.circle(x + math.cos(a) * radius, y + math.sin(a) * radius, radius * 0.77, pink)
    end
    hud.circle(x, y, radius * 0.6, honey)
end

local function drawHud()
    scene.set(orchard, "script", {properties = {
        Garden = stage, StepsLeft = #tiles - #trail, Solved = solved, Stuck = stuck, Hints = hints
    }})
    hud.rect(26, 24, 266, 76, pine, 38)
    blossom(67, 62, 13)
    hud.text(102, 41, 38, "Bloomfold", paper)
    hud.rect(964, 24, 290, 76, pine, 38)
    hud.text(995, 35, 18, string.format("GARDEN   %02d   /   %02d", stage, #gardens), jade)
    hud.text(995, 53, 30, gardens[stage][1], paper)
    hud.circle(1211, 62, 23, paper)
    hud.text(1211, 47, 28, tostring(#tiles - #trail), pine, "center")

    if title then
        hud.rect(29, 270, 308, 193, paper, 25)
        hud.text(55, 291, 30, "Wake the garden", pine)
        hud.text(55, 332, 23, "Land on every stone once.", pine)
        hud.text(55, 362, 23, "Save the golden sun for last.", pine)
        hud.rect(54, 405, 241, 38, pine, 19)
        hud.text(174, 412, 22, "SPACE   ·   Start hopping", paper, "center")
    elseif solved then
        local final = stage == #gardens
        hud.rect(421, 596, 438, 110, pine, 22)
        hud.text(640, 611, 34, final and "All nine gardens in bloom!" or "Garden in bloom!", paper, "center")
        local action = final and "Play again" or "Next garden"
        hud.text(640, 661, 24, "SPACE   ·   " .. action .. "    /    Hints " .. hints, jade, "center")
        return
    elseif (message and clock < untilTick) or stuck then
        hud.rect(458, 35, 364, 49, pine, 24)
        local text = message and clock < untilTick and message or "No path left. Undo with Z"
        hud.text(640, 46, 24, text, honey, "center")
    end
    hud.rect(303, 647, 674, 49, pine, 24)
    hud.text(640, 658, 23, "WASD / Arrows    Hop       Z    Undo       H    Hint       R    Restart", paper, "center")
end

function on_create(self)
    pip, guide = scene.find("Pip"), scene.find("Guide")
    hop, chime, back = scene.find("Hop"), scene.find("Chime"), scene.find("Undo")
    -- The garden shown in edit mode previews the opening layout.
    for i = 1, 7 do
        scene.destroy(scene.find("Preview " .. i))
    end
    koi = {}
    for i = 1, 4 do
        local id = scene.create("Koi " .. i)
        scene.set(id, "mesh", {source = "Models/Koi.glb"})
        koi[i] = {id = id, side = i <= 2 and 1 or -1}
    end
    petals = {}
    for i = 1, 26 do
        local id = scene.create("Petal " .. i)
        scene.set(id, "mesh", {source = "Sphere", color = {1, 0.36, 0.53}})
        scene.set(id, "transform", {scale = {0.118, 0.025, 0.068}})
        petals[i] = id
    end
    orchard = self
    local start = scene.get(self, "script").properties.StartGarden or 1
    assert(type(start) == "number" and start == math.floor(start), "StartGarden must be an integer")
    assert(start >= 1 and start <= #gardens, "StartGarden is out of range")
    buildGarden(start)
    drift()
    drawHud()
end

function on_update(self, dt)
    clock = clock + 1
    local arrow
    for _, key in ipairs({"W", "A", "S", "D"}) do
        if input.pressed(key) or input.pressed(dirs[key][4]) then
            arrow = key
            break
        end
    end
    if input.pressed("R") then
        title = false
        buildGarden(stage)
    elseif solved then
        if input.pressed("Space") or input.pressed("Enter") then
            if stage == #gardens then hints = 0 end
            buildGarden(stage % #gardens + 1)
        end
    else
        if arrow or input.pressed("Space") or input.pressed("Enter") then title = false end
        if input.pressed("Z") then arrow = "Z" end
        pending = arrow or pending
        if not animation then
            if pending then
                jump(pending)
                pending = nil
            elseif input.pressed("H") and not showing then
                title = false
                hint()
            end
        end
        if animation then hopFrame() end
    end
    if not animation then
        local pulse = math.sin(clock * (solved and 0.17 or 0.063))
        local t = solved and 0.14 * math.abs(pulse) or 0
        local pos = position(trail[#trail])
        pos[2] = t
        scene.set(pip, "transform", {position = pos, scale = {1.17, 1.17 + 0.035 * pulse, 1.17}})
    end
    drift()
    drawHud()
end
