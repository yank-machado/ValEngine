-- Open this file with EDIT CODE, in MODS. Each time you save it, the mod starts again by itself.
-- MODS > DOCUMENTATION has everything a mod can do.

local shown = true
local streak = 0
local best = save.get("best", 0)   -- what was saved another day, or 0

-- The game calls these functions when something happens.
function on_kill(kill)
    streak = streak + 1
    if streak > best then
        best = streak
        save.set("best", best)
    end
    if kill.headshot then print("Headshot with the " .. kill.weapon) end   -- shows up in the CONSOLE of MODS
end

function on_death()
    streak = 0
end

-- "show" is the key of mod.txt. The player chooses which one it is.
function on_key(key, down)
    if key == "show" and down then shown = not shown end
end

local function row(x, y, name, value)
    draw.text(name, x + 14, y, {size = 10, alpha = 0.6})
    draw.text(value, x + 206, y, {size = 10, font = "bold", align = "right"})
end

-- Once per image. The screen is always 1080 high, and draw.width() wide.
function on_draw()
    if not shown then return end
    local score = game.score()
    local rows = option.best and 4 or 3
    local x = option.side == "Left" and 30 or draw.width() - 250
    local y = 420
    draw.rect(x, y, 220, 16 + rows * 26, {color = "#12171C", alpha = 0.6})
    draw.rect(x, y, 3, 16 + rows * 26, {color = "#5FEEB7"})
    row(x, y + 21, "Kills", tostring(score.kills))
    row(x, y + 47, "Accuracy", string.format("%.0f%%", score.accuracy))
    row(x, y + 73, "Streak", tostring(streak))
    if option.best then row(x, y + 99, "Best streak", tostring(best)) end
end
