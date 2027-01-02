# Mods

## Your first mod

A mod is a folder with two text files. The game runs it, and starts it again by itself each time you save.

1. Open MODS > CREATE, give it a name, choose what to begin from and press CREATE MOD.
2. Press EDIT CODE: `main.lua` opens in the Notepad. Any editor works, such as VS Code.
3. Change something, save, and go back to the game. The chat says that the mod started again.
4. If something is wrong, the chat and the page of the mod say the file and the line.

```
function on_kill(kill)
    if kill.headshot then
        game.say("Headshot with the " .. kill.weapon)
    end
end
```

Want the game to be different for you, or for your friends? That is a mod: nothing has to be downloaded, compiled or sent to the project. What is in RECIPES is a good place to begin.

The language is Lua 5.4. It is small: `local` makes a variable, `function` ... `end` a function, `if` ... `then` ... `end` a choice, and `--` a note.

## The folder

Every mod follows the same pattern, so that anyone can read the one of anybody else:

| File | What it is |
| --- | --- |
| `mods/my-mod/mod.txt` | the name, the author and the options. It has to be there |
| `mods/my-mod/main.lua` | the code. It has to be there |
| `mods/my-mod/...` | pictures, sounds and other `.lua` files, as you like |

To give a mod to someone, send its folder. To install one, drop the folder on the MODS page, or put it in `mods`. It comes turned off: you turn it on.

What each player chose is in `mods/mods.txt`, and not in the folder of the mod.

Do not send anything that was made from files of the game.

## mod.txt

```
name = Moon Gravity
author = Your name
version = 1.0
about = High and slow jumps, and a key to dash.
api = 1

# a line like this is a note
number gravity = Gravity | 0.35 | 0.1 | 1
key dash = Dash | H
switch sounds = Sounds | on
choice side = Side of the screen | Right | Left, Right
```

`api` is the version of these rules, and is 1. The options show up in the MODS page by themselves, and there are four kinds:

| Option | How it is written |
| --- | --- |
| `key` | key name = Text, and the key it begins with (or nothing) |
| `switch` | switch name = Text, and on or off |
| `number` | number name = Text, the value, the least and the most |
| `choice` | choice name = Text, the value, and the list with commas |

In the code, each one is read as `option.gravity`. A key is not read: it calls `on_key`.

## Events

Write a function with one of these names, and the game calls it:

| Event | When |
| --- | --- |
| `on_start()` | the mod begins: a place opened, or its files changed |
| `on_update(dt)` | in every frame. `dt` is the real seconds since the one before |
| `on_draw()` | in every frame, to draw over the game |
| `on_step(dt)` | 128 times per second, always with the same `dt`: for what moves by itself |
| `on_camera(dt)` | in every frame, after everything moved: the place for `camera.set` when it follows something |
| `on_key(name, down)` | one of its keys was pressed (`true`) or let go (`false`) |
| `on_option(name)` | the player changed an option |
| `on_shot(shot)` | a bullet of the player landed: `.x .y .z`, where; `.dx .dy .dz`, the way it went; `.weapon`; `.landed`, `false` when it was the sky; `.nx .ny .nz`, where the wall faces, when it was one; `.bot`, when it was one; `.extra`, `true` when a mod shot it |
| `on_hit(hit)` | a bullet hit a bot: `.damage`, `.headshot`, `.distance`, `.killed`, `.bot` |
| `on_kill(kill)` | `.weapon`, `.headshot`, `.wall`, `.distance` in metres, `.streak`, `.bot` |
| `on_hurt(damage)` | a bot hit the player |
| `on_death()` | the player died |
| `on_spawn()` | the player is back. The bots of before are gone, also the ones of `bots.spawn` |
| `on_jump()` | the player left the ground in a jump |
| `on_land(speed)` | the player touched the ground. `speed` is how fast it was falling |
| `on_weapon(name)` | another weapon is in the hand |
| `on_reload(name)` | a reload began |
| `on_bot_spawn(id)` | a bot appeared |
| `on_restart()` | the match began again |
| `on_message(name, value, from)` | a mod called `game.send`. `from` is its folder |
| `on_pause()` | the menu opened. The keys are let go without `on_key` |

## Before it happens

Three functions are called in the middle of what is about to happen. Change what is in the table, and it happens your way. `return false`, and it does not happen.

| Function | What is about to happen |
| --- | --- |
| `on_fire(shot)` | the weapon shoots. `.bullets` is a list, one for each bullet: `.x .y .z`, where it leaves from; `.dx .dy .dz`, the way it goes; `.damage`, 1 is the normal one; `.through`, it crosses every wall. Change them, take them out or add others, up to 64. Also `.weapon`, `.spread` and `.first`, `false` in the other bullets of a burst |
| `on_damage(hit)` | a bullet, the knife or an ability of the player hurts a bot: `.damage`, `.bot`, `.health` before it, `.weapon`, `.part` (`"head"`, `"body"` or `"leg"`), `.headshot`, `.distance`, `.backstab`. What `bots.hurt` and `world.explode` do does not pass here |
| `on_shot_at(shot)` | a bot shoots at the player: `.damage`, `.landed` (`false` when it was going to miss), `.headshot`, `.wall`, `.bot`, `.weapon`, from `.x .y .z`, to `.dx .dy .dz` |

Only the head counts, and no bullet ever hits you:

```
function on_damage(hit)
    if not hit.headshot then return false end
end

function on_shot_at()
    return false
end
```

## Rules

A rule changes how the game works while the mod is on. `rules.set("damage", 2)` doubles the damage, and `rules.set("damage", nil)` gives it back. With several mods, the ones that multiply go one over the other.

| Function | What it does |
| --- | --- |
| `rules.set(name, value)` | changes one |
| `rules.get(name)` | how it is now in this mod |
| `rules.reset()` | all of them as they were |

These multiply, and 1 is the normal one:

| Rule | What it changes |
| --- | --- |
| `speed` | how fast the player moves, 0.1 to 5 |
| `gravity` | 0.05 to 5 |
| `jump` | how high, 0.1 to 10 |
| `damage` | of the player, 0 to 100 |
| `headshot` | more on the head, over `damage` |
| `fire_rate` | 0.1 to 10 |
| `recoil` | 0 is none, to 5 |
| `spread` | 0 is every bullet in the same place, to 10 |
| `reload` | how fast, 0.1 to 10 |
| `hurt` | the damage the player takes, 0 to 100 |
| `time` | of the whole game, 0.05 to 3. The mouse and the mods keep their pace |
| `fov` | field of view, 0.3 to 1.5 |
| `bot_speed` | 0 to 5 |
| `bot_reaction` | how long they take to shoot, 0.05 to 10 |
| `bot_spread` | how badly they aim, 0 to 10 |
| `bot_respawn` | how long until they come back, 0 to 20 |
| `crouch_height` | the height of who is crouched, 0.3 to 1.25 |
| `crouch_speed` | how fast it moves then, 0.1 to 5 |
| `acceleration` | how fast the player reaches its speed, 0.05 to 10 |
| `friction` | how fast it stops, 0 to 10. 0 is ice |
| `air_control` | how much it turns in the air, 0 to 20 |
| `bot_health` | what each bot begins with, 0.01 to 100 |

These are `true` or `false`:

| Rule | What it changes |
| --- | --- |
| `infinite_ammo` | the magazine never ends |
| `infinite_reserve` | there is always ammo to reload |
| `invincible` | the player takes no damage |
| `bots_peaceful` | the bots do not shoot |
| `no_hud` | hides the HUD, and not what the mods draw |
| `no_crosshair` | hides the crosshair |
| `no_body` | the body of the player is not drawn when it is seen from outside |
| `no_banner` | hides the banner of the kills, and its sound |
| `mute_weapon` | the shots of the player make no sound: play your own in `on_fire` |
| `no_weapon` | hides the weapon and the hands |
| `no_fire` | the weapon does not shoot, aim, reload nor change, and there are no abilities |
| `own_movement` | the game stops moving the player: it goes where `player.drive` says |
| `overlooked` | the bots do not notice the player. Who saw it a moment ago, or passes right beside it, may shoot a little to make sure |

And these are a number:

| Rule | What it changes |
| --- | --- |
| `bots` | how many at the same time, 0 to 12. Not in drills nor in the deathmatch |
| `third_person` | the camera behind the player, in centimetres, to 800. 0 is off |

## Player

Positions are in centimetres: `x` and `y` on the ground, and `z` up. Angles are in degrees.

| Function | What it does |
| --- | --- |
| `player.get()` | a table with everything below |
| `player.set_health(n)` | from 1 to 150: health and armor are one number |
| `player.hurt(n)` | takes health, and may kill |
| `player.push(x, y, z)` | adds to the speed, in centimetres per second |
| `player.teleport(x, y, z)` | takes the player there |
| `player.look(yaw, pitch)` | turns the view |
| `player.aims_at()` | the `id` of the bot under the crosshair and its distance, or `nil` |
| `player.drive(x, y, z, vx, vy, vz, on_ground)` | with the rule `own_movement`, where the player is after this step and how fast. Inside `on_step` |
| `player.pose(place, how)` | seen from outside, the body sits on something or holds on to it. Inside `on_draw` |
| `player.set_speed(n)` | the same as `rules.set("speed", n)` |
| `player.set_gravity(n)` | the same as `rules.set("gravity", n)` |

What is in `player.get()`:

| Name | What it is |
| --- | --- |
| `.x .y .z` | the feet |
| `.drawn.x .drawn.y .drawn.z` | the feet as they are drawn in this image, without the small jumps between two steps. For cameras and models |
| `.eye` | the height of the eyes, as a `z` |
| `.vx .vy .vz` | the speed in each direction |
| `.speed` | on the ground, in all |
| `.yaw .pitch` | where it looks: to the side, and up |
| `.recoil_yaw .recoil_pitch` | how far the next bullet goes from there |
| `.spread` | and how far from there it may fall, in degrees |
| `.health .alive` | health, and if it is alive |
| `.on_ground .crouched` | `true` or `false` |
| `.weapon` | the name of what is in the hand |
| `.ammo .magazine .reserve` | bullets now, in a full magazine, and to reload |
| `.aiming .reloading` | from 0 to 1, and `true` or `false` |

## Weapons and camera

| Function | What it does |
| --- | --- |
| `weapon.list()` | the names of all the weapons |
| `weapon.give(name)` | puts one in the hand. `false` when it was never read from your VALORANT: choose it once in the shop |
| `weapon.set_ammo(magazine, reserve)` | how many bullets. Leave one out to keep it |
| `weapon.stats(name)` | a table with the numbers of a weapon, below. Without a name, of the one in the hand |
| `weapon.set(name, numbers)` | changes them while the mod is on. Each call begins from the normal ones, and `weapon.set(name)` gives them back |
| `weapon.shoot(x, y, z, dx, dy, dz, how)` | a bullet that leaves from there, that way. `how` can have `damage` (1 is the normal one), `weapon`, whose bullet it is, and `through`. It does not pass in `on_fire` |
| `camera.get()` | `.x .y .z`, `.yaw`, `.pitch` of the eyes that see the game |
| `camera.set(x, y, z, yaw, pitch, fov)` | puts the camera anywhere. It stays there until the reset. The `fov`, in degrees, can be left out |
| `camera.reset()` | back to the player |
| `camera.shake(n)` | shakes it: 1 is a little, 10 is a lot |

The numbers of a weapon. The first ones can be changed, and the last ones are only to read:

| Name | What it is |
| --- | --- |
| `.head .body .leg` | the damage from near |
| `.fire_rate` | bullets per second |
| `.range` | how far a bullet goes, in centimetres |
| `.magazine .reserve` | bullets in it, and to reload |
| `.automatic` | `true` when it goes on shooting while the button is held |
| `.speed` | how fast who holds it moves: 1 is the normal one |
| `.pellets .equip .reload .zoom` | bullets in each shot, seconds to draw it, seconds to reload, and how much it brings closer |

A Sheriff that is a machine gun:

```
function on_start()
    weapon.set("Sheriff", {fire_rate = 12, magazine = 100, automatic = true})
end
```

A camera that goes around you:

```
function on_update()
    local me = player.get()
    local turn = game.time() * 40
    local x, y = util.ahead(turn)
    camera.set(me.x + x * 400, me.y + y * 400, me.z + 250, turn + 180, -25)
end
```

## Bots

Each one is known by its `id`, the same one that the events say.

| Function | What it does |
| --- | --- |
| `bots.list()` | the living ones, each with everything below |
| `bots.hurt(id, damage)` | takes health from one |
| `bots.set_health(id, n)` | gives it that health, to 10000: a boss |
| `bots.push(id, x, y, z)` | adds to its speed |
| `bots.teleport(id, x, y, z)` | takes it there |
| `bots.stun(id, seconds)` | it does not aim nor shoot |
| `bots.spawn(x, y, z, how)` | one more, now, and it gives its `id`. It does not come back when it dies. `how` can have `weapon`, `health` and `yaw`. `nil` in drills, in the deathmatch, and when there are already 32 |
| `bots.remove(id)` | it vanishes |
| `bots.give(id, weapon)` | puts a weapon in its hands. `false` when the bots do not know how to use that one |
| `bots.order(id, what)` | what it does from now on, below. `bots.order(id)` leaves it alone again |
| `bots.bone(id, name)` | the place of a bone, as in `place`, or `nil`. With `"player"` as the `id`, of your body seen from outside |
| `bots.bones()` | the names of all of them, such as `Head`, `Spine4`, `R_Hand` and `L_Foot` |
| `bots.doubting()` | how many wonder about a player that the rule `overlooked` hides |

What is in each one:

| Name | What it is |
| --- | --- |
| `.id .name .weapon` | its number, the agent, and what it holds |
| `.x .y .z .vx .vy .vz` | the feet, and the speed |
| `.head.x .head.y .head.z` | the head |
| `.health .yaw` | health, and where it looks |
| `.sees_player` | `true` when it sees you |
| `.arrived` | `true` when it is where `go` sent it |

In an order, put only what you want. The rest goes on as the bot likes:

| Name | What it does |
| --- | --- |
| `go` | walks to a point, such as `{x = 0, y = 0, z = 0}`, around the walls. `bots.order` gives `false` when there is no way |
| `at` | is exactly in that point, without walking: for a movement that you recorded or calculate. Call it in `on_step` |
| `forward` `side` | walks from where it looks: -1 to 1 |
| `still` | stays where it is |
| `look` | looks at that point, and not at you |
| `crouch` `walk` `jump` | `true` while it does it |
| `speed` | times the normal one, 0 to 5 |
| `fire` | `false` never shoots, and `true` shoots all the time, to where it looks. Without it, at you, when it sees you |

Press a key, and a bot comes to you with a Vandal:

```
function on_key(name, down)
    if not down then return end
    local me = player.get()
    local x, y = util.ahead(me.yaw)
    local id = bots.spawn(me.x + x * 600, me.y + y * 600, me.z, {weapon = "Vandal", yaw = me.yaw + 180})
    if id then bots.order(id, {go = me, speed = 1.5}) end
end
```

A training room has only your bots: `rules.set("bots", 0)`, and then `bots.spawn`.

## World in 3D

The drawings of the map only work inside `on_draw`. What is behind a wall is hidden, unless `through = true`.

| Function | What it does |
| --- | --- |
| `world.ray(x, y, z, x2, y2, z2, solid)` | the first wall on the way: `.x .y .z`, `.distance`, and `.nx .ny .nz`, where it faces. `nil` when there is none. With `solid` as `true`, also the invisible ones that stop a person |
| `world.touch(x, y, z, radius, height)` | the deepest wall inside a body standing there: `depth, nx, ny, nz`. Moving that much that way takes it out. `nil` when it fits |
| `world.object(x, y, z, x2, y2, z2)` | the loose object of the map that a line meets first, such as a box: `.id`, `.x .y .z` of its base, `.width .depth .height`. Or `nil` |
| `world.block(how)` | a solid box, drawn in the map. It gives its number, and stays until the mod goes |
| `world.block(number, how)` | changes what is in `how`, such as its place: an elevator. Inside `on_step` |
| `world.remove_block(number)` | takes it out |
| `world.explode(x, y, z, radius, damage)` | hurts the bots around, less the farther they are. It gives how many |
| `world.effect(kind, x, y, z)` | `"blood"` or `"sparks"` |
| `world.sound("a.wav", x, y, z, volume)` | a sound that comes from there |
| `world.line(x, y, z, x2, y2, z2, how)` | a line |
| `world.ring(x, y, z, radius, how)` | a ring on the ground |
| `world.box(x, y, z, x2, y2, z2, how)` | the edges of a box, between two corners |
| `world.text(text, x, y, z, how)` | a text in that place |
| `game.on_screen(x, y, z)` | where a point of the map is on the screen: `x, y`, or `nil` behind you |
| `game.sees(x, y, z, x2, y2, z2)` | `true` when there is no wall between the two |

What `how` of a block can have:

| Name | What it is |
| --- | --- |
| `x` `y` `z` | the middle of its base |
| `width` `depth` `height` | its size, which begins at 100 |
| `yaw` `pitch` `roll` | turned. Or `place`, from `place.new` |
| `color` `glow` | such as `"#FF4655"`, and how much it shines, 0 to 50 |
| `stops` | `"everything"`, `"people"`, `"bullets"` (and the eyes of the bots) or `"nothing"` |
| `hidden` | `true`: it is there, and is not drawn |

Each mod can read and change only its own, and there are up to 512. One that is moving does not carry who is on it: use `player.push`. The bots go around the walls of the map, and not around a block.

A wall in front of you, for ten seconds:

```
function on_key(name, down)
    if not down then return end
    local me = player.get()
    local x, y = util.ahead(me.yaw)
    local wall = world.block({x = me.x + x * 300, y = me.y + y * 300, z = me.z, yaw = me.yaw, width = 20, depth = 400, height = 250, color = "#2FD6C8", glow = 0.5})
    timer.after(10, function() world.remove_block(wall) end)
end
```

## Models, places and vehicles

A model is an `.obj` with its `.mtl`, as Blender exports them: in centimetres, with the front to +X and up to +Z. It takes the light of the map. Of each material, `Kd` is the color, `Pr` how rough, `Pm` how metallic, and `Ke` makes it shine.

A place says where something is and how it is turned. `place.join(a, b)` puts `a` inside `b`: a wheel in its car, and the car in the map.

| Function | What it does |
| --- | --- |
| `place.at(x, y, z, yaw, pitch, roll, size)` | a place. Only the point is needed; `roll` leans to the right |
| `place.around(x, y, z, ax, ay, az, angle)` | turned around a line that goes through a point: a wheel, a door |
| `place.join(a, b, ...)` | one inside the next |
| `place.inverse(a)` | the way back |
| `place.point(a, x, y, z)` | a point of it, in the map: `x, y, z` |
| `world.mesh("car.obj", place, how)` | draws a model. Inside `on_draw` |
| `world.shadow(place, dark)` | a round shadow on the ground, 2 cm wide before the `size` of the place. `dark` goes from 0 to 1 |
| `game.between()` | from 0 to 1, how much of the next step has passed: what moves in `on_step` is drawn between its last two places |

What goes in the `how` of a model:

| Name | Value |
| --- | --- |
| `part` | only this object of the file, by its name. Without it, all of them |
| `color` | a tint over its colors |
| `glow` | how much the materials with light shine, such as `{ lamp = 2 }` |
| `on` | `"eyes"`: the place begins between the eyes of the body of the player, for glasses and masks. `"weapon"`: it goes with what is in the hands, for charms and models of your own. +X goes to the muzzle, and the middle is near the trigger |

What goes in the `how` of `player.pose`, with each point as `{x, y, z}` inside the place:

| Name | Value |
| --- | --- |
| `seat` | the waist |
| `left_hand`, `right_hand` | what each hand holds |
| `left_grip`, `right_grip` | the direction of what it closes around, away from the middle |
| `left_foot`, `right_foot` | where each foot rests |
| `bend`, `side`, `look`, `nod` | degrees: the back to the front, the body to the right, the head to the right, and up |

A board that flies where you look, with the key `k`:

```
local on, now, was = false, nil, nil

function on_key(name, down)
    if name == "k" and down then
        on = not on
        local me = player.get()
        now = { x = me.x, y = me.y, z = me.z + 20 }
        was = now
        rules.set("own_movement", on)
        rules.set("third_person", on and 350 or 0)
    end
end

function on_step(dt)
    if not on then return end
    local me = player.get()
    local x, y, z = util.ahead(me.yaw, me.pitch)
    local speed = input.down("forward") and 900 or 0
    was = now
    now = { x = now.x + x * speed * dt, y = now.y + y * speed * dt, z = now.z + z * speed * dt }
    local depth, nx, ny, nz = world.touch(now.x, now.y, now.z, 42, 190)
    if depth then
        now = { x = now.x + nx * depth, y = now.y + ny * depth, z = now.z + nz * depth }
    end
    player.drive(now.x, now.y, now.z, x * speed, y * speed, z * speed, false)
end

function on_draw()
    if not on then return end
    local part = game.between()
    local x, y, z = util.lerp(was.x, now.x, part), util.lerp(was.y, now.y, part), util.lerp(was.z, now.z, part)
    world.mesh("board.obj", place.at(x, y, z, player.get().yaw))
end
```

## Many pieces

Anything can come apart into little blocks: the player, a bot, an object of the map or a weapon. The game gives the points and draws the blocks; where each one goes is up to the mod.

There are thousands of them, and a `for` over all of them in every frame is too slow. A `list` is a long row of numbers, and one operation goes over the whole row at once: `x + 1`, `x * y`, `-x`, `/`, `%` and `^` work between two lists of the same length, or a list and a number. They always give a new list.

| Function | What it does |
| --- | --- |
| `list.new(n, value)` | a list of `n` numbers, all the same. `list.new({1, 2, 3})` makes one out of a table. Up to 65536 |
| `list.count(n)` | 1, 2, 3 ... `n` |
| `list.random(n, seed)` | from 0 to 1, always the same ones for the same seed |
| `l[3]`, `l[3] = 5`, `#l` | one of its numbers, and how many there are |
| `l:sin()`, `l:cos()`, `l:exp()`, `l:sqrt()`, `l:abs()`, `l:floor()` | of each number, with the angles in radians. `y:atan(x)` is the angle of each pair |
| `l:min(a)`, `l:max(a)`, `l:clamp(a, b)` | the smallest of the two, the largest, and between two numbers |
| `l:above(a)`, `l:below(a)` | 1 where it is, and 0 where it is not |
| `l:pick(a, b)` | `a` where the list is not 0, and `b` where it is: the `if` of the lists |
| `l:sum()`, `l:lowest()`, `l:highest()` | one number out of all of them |
| `l:order()` | the places of its numbers, from the lowest to the highest |
| `l:from(places)` | the numbers that are in those places. `l:into(places)` is the way back |

| Function | What it does |
| --- | --- |
| `world.points(what, which)` | points all over the surface of `"player"`, `"bot"` and its id, `"object"` and its id, or `"weapon"` and its name. `nil`: it is still being read, so ask again in the next frame. `false`: it cannot be done |
| `world.posed(model, air)` | the points of a player or bot on the moving body of the player, from its feet: the lists `x, y, z, qx, qy, qz, qw`. `air`, from 0 to 1, opens the arms. Inside `on_draw` |
| `world.pieces(how)` | draws the blocks. Inside `on_draw` |
| `world.whole(model, x, y, z)` | the object or the weapon itself, standing there. One object in each image, and the last weapon that was read. Inside `on_draw` |
| `world.rays(x1, y1, z1, x2, y2, z2, which)` | many lines at once, each one as in `world.ray`. It gives four lists: how far it went, from 0 to 1, and the direction of what it met, `nx, ny, nz`. `which` is optional: where it is 0, nothing is looked for |

What `world.points` gives: `.count`, `.width`, `.depth`, `.height`, the lists `.x .y .z .size`, and `.model`, which says whose colors they are. Read it once and keep it: a mod holds up to 16.

What goes in the `how` of `world.pieces`. Each one is a list, or one number for all of them:

| Name | Value |
| --- | --- |
| `x`, `y`, `z`, `size` | where each one is, and its side |
| `qx`, `qy`, `qz`, `qw` | how it is turned |
| `model` | takes the colors of these points, one piece for each, in the same order |
| `r`, `g`, `b` | the color of each one, from 0 to 1, over the one of the model |
| `shade` | darker below 1, and lighter above it |
| `glow` | from 0 to 1, how much it shines |
| `color`, `glow_color` | `"#RRGGBB"`, for all of them |
| `glass` | `true` is see-through, and `strong`, from 0 to 1, how much it shows |
| `clear` | what is closer to the camera than this is not drawn |

The player coming apart upwards, with the key `k`:

```
local points, rise, since = nil, nil, 0

function on_key(name, down)
    if name ~= "k" or not down then return end
    points = not points and world.points("player") or nil
    rise, since = points and list.random(points.count) * 150, 0
    rules.set("no_body", points and true or nil)
    rules.set("third_person", points and 300 or nil)
end

function on_update(dt)
    since = since + dt
end

function on_draw()
    if not points then return end
    local me = player.get().drawn
    local x, y, z = world.posed(points.model)
    local away = (rise * since):min(400)
    world.pieces({ model = points.model, size = points.size, x = x + me.x, y = y + me.y, z = z + me.z + away, glow = away / 400 })
end
```

## Drawing

The screen has 1080 units from top to bottom on any monitor, and `draw.width()` from left to right. It only works inside `on_draw`, except what measures.

| Function | What it does |
| --- | --- |
| `draw.text(text, x, y, how)` | `y` is the middle of the letters |
| `draw.rect(x, y, w, h, how)` | a rectangle |
| `draw.circle(x, y, radius, how)` | a circle |
| `draw.arc(x, y, radius, from, to, how)` | a piece of a ring, in degrees, from the top and to the right |
| `draw.line(x, y, x2, y2, how)` | a line |
| `draw.triangle(x, y, x2, y2, x3, y3, how)` | a triangle |
| `draw.polygon({x, y, x, y, ...}, how)` | any shape, of 3 to 200 points |
| `draw.image("icon.png", x, y, w, h, how)` | a PNG or JPG of the folder |
| `draw.width()` | the width of the screen |
| `draw.text_width(text, how)` | how wide a text is |

`how` may be left out. It is a table with what you want to change, as in `{color = "#FF4655", alpha = 0.5}`:

| Name | Value |
| --- | --- |
| `color` | `"#RRGGBB"`, or `"#RRGGBBAA"` |
| `color2` | of the bottom of a rectangle: one color fades into the other |
| `alpha` | from 0, which is not seen, to 1 |
| `thick` | the width of the line. Without it, the shape is filled |
| `round` | the corners of a rectangle |
| `angle` | how much an image is turned, in degrees |
| `through` | in the map: it is also seen behind walls |
| `size` | of the letters. It begins at 14 |
| `font` | `"regular"`, `"medium"`, `"bold"` or `"title"` |
| `align` | `"left"`, `"center"` or `"right"` |

## Windows and buttons

`input.cursor(true)` shows a pointer that only your mod moves. Call the pieces inside `on_draw`: each one draws itself and says what was done to it.

| Function | What it does |
| --- | --- |
| `input.cursor(true)` | shows the pointer, and `false` hides it. With nothing, it gives its `x, y` |
| `ui.panel(title, x, y, w, h)` | the background of a window |
| `ui.button(text, x, y, w, h)` | `true` in the frame it is clicked |
| `ui.toggle(text, x, y, w, on)` | gives `true` or `false`, already changed by the click |
| `ui.slider(text, x, y, w, value, least, most)` | gives the value, already changed |

A whole window:

```
local open, power = false, 1

function on_key(key, down)
    if down then
        open = not open
        input.cursor(open)
    end
end

function on_draw()
    if not open then return end
    ui.panel("MY WINDOW", 700, 350, 520, 240)
    power = ui.slider("Power", 720, 430, 480, power, 0, 10)
    if ui.button("USE IT", 720, 500, 160) then
        rules.set("damage", power)
    end
end
```

## Keys and sounds

| Function | What it does |
| --- | --- |
| `input.down(name)` | is it held? One of your keys, or `forward back left right jump crouch walk fire aim reload use inspect primary secondary melee last_weapon ability1 ability2 signature ultimate` |
| `input.press(name)` | as if the player did it in this frame. Call it in every frame to hold |
| `input.stop(name)` | the game does not see that key in this frame, and `input.down` still does |
| `input.key("F5")` | is this key of the keyboard held? |
| `input.name(name)` | what is written on that key, such as `V`: one of your keys, or one of the game |
| `input.grab(true)` | the mouse and the weapon are yours until `input.grab(false)` |
| `input.mouse()` | how much the mouse moved in this frame: `x, y`, and the wheel: 1, 0 or -1 |
| `sound.play("hit.wav", volume)` | a WAV of 16 bits of the folder. The volume goes from 0 to 2 |
| `sound.menu(name)` | `hover`, `click`, `open`, `close` or `equip` |
| `sound.loop("engine.wav", volume, pitch)` | a sound that repeats until it is stopped. It gives its number. The pitch goes from 0.5 to 2 |
| `sound.set(number, volume, pitch)` | changes it while it plays. It goes quiet with the menu, and comes back with this |
| `sound.stop(number)` | ends it |
| `music.play("song.mp3")` | an MP3, M4A, FLAC or WAV of the folder. One at a time |
| `music.set(volume, paused)` | from 0 to 1, and if it waits |
| `music.get()` | `.playing`, `.ended`, `.time`, `.duration`, `.error`, and `.beat`: how strong the low notes are now, from 0 to 1 |
| `music.stop()` | ends it |

## Game, time and memory

| Function | What it does |
| --- | --- |
| `game.say(text)` | writes in the chat |
| `game.score()` | `.kills`, `.deaths`, `.shots`, `.hits`, `.headshots`, `.accuracy` (0 to 100), `.seconds` |
| `game.map()` | the name of the map |
| `game.time()` | real seconds since the place opened |
| `game.date()` | `.year .month .day .weekday .hour .minute .second` |
| `game.fps()` | images per second |
| `game.restart()` | begins the match again |
| `game.send(name, value)` | calls `on_message` in every mod that is on |
| `timer.after(seconds, f)` | calls `f` once |
| `timer.every(seconds, f)` | calls `f` again and again |
| `timer.cancel(id)` | `after` and `every` give the `id` |
| `save.set(name, value)` | keeps a number, a text, a table or `true`/`false`, even with the game closed |
| `save.get(name, missing)` | reads it. `missing` is what comes when there is nothing |
| `include("other.lua")` | runs another file of the folder, and gives what it returns |
| `print(...)` | writes in the console of the page of the mod |

## Tools

Small functions for what every mod ends up needing. The `math`, `string` and `table` of Lua are there too.

| Function | What it does |
| --- | --- |
| `util.clamp(v, least, most)` | keeps a number between two |
| `util.lerp(a, b, part)` | from `a` to `b`: 0 is `a`, 1 is `b` |
| `util.approach(now, target, rate, dt)` | goes softly to the target, the same at any FPS |
| `util.round(v, places)` | `util.round(2.345, 2)` is 2.35 |
| `util.distance(a, b)` | between two things with `.x .y .z` |
| `util.ahead(yaw, pitch)` | `x, y, z` of one step to where it looks: multiply by the distance |
| `util.angles(from, to)` | `yaw, pitch` to look from one point at another |
| `util.turn(from, to)` | the short way from one angle to another |
| `util.pick(list)` | one of them, by chance |
| `util.mix(color, color2, part)` | a color between two |
| `util.rainbow(part)` | a color of the rainbow: 0 to 1 is a whole turn |
| `util.time(seconds)` | 75 is `1:15` |
| `util.encode(table)` | a table as a text (JSON) |
| `util.decode(text)` | and back |
| `util.read("data.txt")` | what is in a file of the folder, or `nil` |
| `util.files("songs")` | a list with the files of a folder of the mod |

## Recipes

Small pieces to copy, join and change. CREATE has whole mods to begin from.

| I want to | Look at |
| --- | --- |
| change the speed, the jump, the gravity, the recoil or how many bots there are | `rules.set` |
| change the damage, the magazine or the pace of one weapon | `weapon.set` |
| choose where my bullets go, or shoot others | `on_fire` and `weapon.shoot` |
| decide what hurts a bot | `on_damage` |
| dodge, block or send back the shots of the bots | `on_shot_at` |
| gain something with each kill | `on_kill` |
| make a training or a mode of my own | `bots.spawn`, `bots.order` and `world.block` |
| teleport, dash or fly | `player.teleport`, `player.push` and `player.drive` |
| put something on the screen | `on_draw` and `draw.text` |
| hang a charm on the weapon, or change its model | `world.mesh` with `on = "weapon"` |
| put my own sounds and music | `sound.play` and `music.play` |
| make a key do several things | `on_key` and `input.press` |

Every shot goes to the foot of whoever is under the crosshair:

```
function on_fire(shot)
    local id = player.aims_at()
    local foot = id and bots.bone(id, "R_Foot")
    if not foot then return end
    local x, y, z = place.point(foot, 0, 0, 0)
    for _, b in ipairs(shot.bullets) do
        b.dx, b.dy, b.dz = x - b.x, y - b.y, z - b.z
    end
end
```

Bullets that bounce on the walls, once:

```
function on_shot(shot)
    if shot.extra or not shot.nx then return end
    local k = 2 * (shot.dx * shot.nx + shot.dy * shot.ny + shot.dz * shot.nz)
    local x, y, z = shot.dx - k * shot.nx, shot.dy - k * shot.ny, shot.dz - k * shot.nz
    weapon.shoot(shot.x + shot.nx, shot.y + shot.ny, shot.z + shot.nz, x, y, z)
end
```

A charm that hangs from the weapon, with a `charm.obj` in the folder:

```
function on_draw()
    local swing = math.sin(game.time() * 4) * 8
    world.mesh("charm.obj", place.at(10, 4, 2, 0, swing, 0), {on = "weapon"})
end
```

Each shot of a bot goes back to it:

```
function on_shot_at(shot)
    if shot.landed then
        bots.hurt(shot.bot, shot.damage)
        return false
    end
end
```

Health with each kill, and the next weapon of a list:

```
local all, now = {"Classic", "Sheriff", "Spectre", "Vandal", "Operator"}, 1

function on_kill()
    player.set_health(150)
    now = now % #all + 1
    weapon.give(all[now])
end
```

A boss: one bot with a lot of health, and a bar over it:

```
local boss, most = nil, 2000

function on_start() rules.set("bots", 1) end

function on_bot_spawn(id)
    boss = id
    bots.set_health(id, most)
end

function on_draw()
    for _, bot in ipairs(bots.list()) do
        if bot.id == boss then
            draw.rect(draw.width() / 2 - 300, 130, 600, 14, {color = "#161C23", alpha = 0.8, round = 6})
            draw.rect(draw.width() / 2 - 300, 130, 600 * bot.health / most, 14, {color = "#FF4655", round = 6})
        end
    end
end
```

A random weapon after each kill:

```
function on_kill()
    weapon.give(util.pick(weapon.list()))
end
```

Shots that push and pop the bots up:

```
function on_hit(hit)
    local me = player.get()
    local x, y = util.ahead(me.yaw)
    bots.push(hit.bot, x * 900, y * 900, 350)
end
```

Waves that get harder:

```
local wave, kills = 1, 0

local function begin()
    rules.set("bots", math.min(12, 2 + wave))
    rules.set("bot_reaction", math.max(0.2, 1.3 - wave * 0.1))
    game.say("Wave " .. wave)
end

on_start = begin

function on_kill()
    kills = kills + 1
    if kills >= wave * 5 then
        wave, kills = wave + 1, 0
        begin()
    end
end
```

Speed that grows with each kill and fades:

```
local rush = 0

function on_kill() rush = math.min(1, rush + 0.35) end

function on_update(dt)
    rush = math.max(0, rush - dt * 0.15)
    rules.set("speed", 1 + rush)
    rules.set("fov", 1 + rush * 0.12)
end
```

Two mods that talk:

```
-- in one:
function on_kill() game.send("points", 100) end

-- in the other:
local all = 0
function on_message(name, value)
    if name == "points" then all = all + value end
end
```

## What a mod cannot do

A mod is code from someone else, so each one runs closed in its own space:

- It only reads the files of its own folder. It does not write files, run programs or use the internet.
- Each call has 0.25 seconds and each mod 64 MB. One that goes over them, or has an error, stops alone, and the game goes on.
- When it stops, the speed, the gravity and the mouse go back to normal.
- It only changes ValEngine. It has nothing to do with VALORANT and does not touch it.

A badly made one can still be a nuisance: if the game gets stuck, close it and take the folder out of `mods`.
