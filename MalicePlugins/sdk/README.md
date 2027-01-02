# Writing plugins for Malice Menu

A plugin is a text file in Lua 5.4. Copy it to the PS5 with FTP and switch it on in the menu. You don't need a compiler, a payload or a restart.

> The plugin system is new. The examples Hello and Partner have been tried on the PS5, and a large police plugin uses most of the rest there every day. Only tested on a PC so far: the example Police in its present form, and plugins that talk to each other. `malice.version` is the version of the plugin system your plugin runs in, as text.

## What is in the SDK

Download `MaliceSDK.zip` from the [releases](https://github.com/Bryce4643/Malice-Menu-and-QoL-Enhancements/releases/latest), or use this folder. It is for plugin system 0.11, which is in Malice Menu v0.9.

| | |
|---|---|
| `README.md` | this guide |
| `templates/Simple.lua` | a plugin in one file, to start from |
| `templates/MyMod/` | a plugin made of several files, to start from |
| `examples/` | longer plugins to learn from |
| `library/` | help for your editor: everything in `malice`, and all 6686 functions of the game with their arguments |
| `tools/send.py` | copies your plugin to the PS5 and shows its log |

You may copy the templates and examples into your own plugins, change them and share them.

**Set up your editor**

1. Install [VS Code](https://code.visualstudio.com) and its extension **Lua** (by sumneko).
2. Open the SDK folder itself with **File > Open Folder**, and make your plugin inside it.
3. Type `malice.` or `game.`: you get a list with help. Typing mistakes, wrong names and missing arguments are underlined before anything goes to the PS5.

**Send it** (needs [Python 3](https://www.python.org) and an FTP server on the PS5; any FTP program works too)

```
python tools/send.py 192.168.1.50 MyPlugin.lua
python tools/send.py 192.168.1.50 log
```

Use the address of your own PS5. The second line shows what the plugins wrote, and their errors.

## Your first plugin

1. Save this as `Hello.lua`:

   ```lua
   malice.notify("Hello from my plugin!")
   ```

2. Copy it to `/data/malice/plugins/` on the PS5.
3. In the menu open **Plugins**, switch **Plugins** on, then switch **Hello** on. If the file isn't listed yet, press **Look for new plugins**.

After you change the file, switch the plugin off and on again.

There are longer examples in [examples/Hello.lua](examples/Hello.lua), [examples/Partner.lua](examples/Partner.lua) and [examples/Police.lua](examples/Police.lua).

## A plugin made of several files (0.4)

A bigger plugin is a folder with a `main.lua` in it: `/data/malice/plugins/MyMod/main.lua`. It can use the other files in its folder:

| | |
|---|---|
| `require("lib.cars")` | runs `lib/cars.lua` once and gives back what that file returns. `require("lib.cars", true)` runs it every time and does not keep it in memory (0.10) |
| `malice.data("data/cars.lua")` | a file with one table in it, `{ ... }`; `nil` when there is no such file |
| `malice.read("names.txt")` | the text of a file; `nil` when there is no such file |

They wait for the file, so use them while the plugin starts or inside `malice.run`. A folder or file name can have 31 letters, the whole path 63.

## When something goes wrong

An error never stops the game. The menu shows a message, and the reason, with the line number, is in `/data/malice/plugins/log.txt`. For a plugin of several files that uses more than 200 KB it names the file and the function instead of the line (0.11). `print(...)` writes to the same file. After five errors the plugin is stopped.

## Things that happen

| | |
|---|---|
| `malice.on("tick", function(dt) end)` | every frame; `dt` is the seconds since the last one |
| `malice.on("button", function(name) end)` | a button was pressed (not while the menu is open) |
| `malice.on("unload", function() end)` | the plugin is being switched off: tidy up here |
| `malice.after(seconds, fn)` | once, later |
| `malice.every(seconds, fn)` | again and again |
| `malice.run(function() ... end)` | a task that may wait: `malice.wait(seconds)`, `malice.wait_until(test, seconds)` |

`on`, `after`, `every` and `run` return a function that ends it.

```lua
malice.run(function()
    malice.notify("Three...")
    malice.wait(1)
    malice.notify("Go!")
end)
```

## The game

**Changed in 0.4:** `malice.ahead` now really is in front of you. Before, it was always more or less north of you. The game's own functions count directions in radians; `malice.heading` and the two `spawn` functions use degrees.

Every function of the game that has a known name can be called as `game.NAME(...)`:

```lua
local me = malice.me()
local where = game.GET_ENTITY_COORDS(me, true)
malice.notify("Health %d at %s", game.GET_ENTITY_HEALTH(me), where)
```

The names and their arguments are in `library/game/`, and listed at [ScriptHook VI](https://github.com/modpapi/scripthook-vi). The number and kind of the arguments are checked before the game is called. The game itself doesn't check much: a wrong value can still crash it.

| | |
|---|---|
| `malice.me()` | the person you play |
| `malice.people(range)`, `malice.cars(range)` | lists of who and what is near, in metres |
| `malice.heading(thing)` | which way something faces, in degrees; without a thing: you (0.4) |
| `malice.street(position)` | the name of the street, and of the crossing one; `nil` while the game looks it up (0.4) |
| `malice.road(position)` | the nearest place on a road and the way it runs there; `nil` when there is none within 25 m, so try several places around you (0.4) |
| `malice.sound("good")` | a short sound of the game's menus, `good` or `bad` (0.5) |
| `malice.play("sounds/hello.wav")` | a sound of your own: a wav file in your plugin's folder, one channel, up to 4.7 seconds. Only inside `malice.run`. `false` while another one plays. `ffmpeg -i in.wav -ar 16000 -ac 1 -c:a adpcm_ima_wav hello.wav` makes one (0.10); 8000 Hz mu-law works too (0.6). A second value from 0 to 1 is how loud it is (0.10). A third one is who or what it comes from, a person, a car or a place: `malice.play("sounds/hello.wav", 1, who)` is heard from there, with its direction, quieter far away and dull behind a wall (0.10) |
| `malice.label(name)` | a text of the game by its name; `nil` when there is none, or while the game looks it up (0.5) |
| `malice.grapple(who, whom, move)` | one person takes hold of another with one of the game's own moves, a number. `false` when one of them is dead or in a car. An unknown move does nothing (0.7) |
| `malice.wear(model)` | look like this person and stay who you are; `malice.wear()` gives your own look back (0.4) |
| `malice.notify(text, ...)` | a message in the game's own box, with `%d` and `%s` as in `string.format`; `~n~` is a new line, `~INPUT_SCRIPT_LS~` a button of the controller (`LS RS LT RT RUP RDOWN RLEFT RRIGHT PAD_UP PAD_DOWN PAD_LEFT PAD_RIGHT`) |
| `malice.plate(car)` | the text on its number plate, like `"IC0 86O"`; `nil` when it has none, or was only just made (0.9) |
| `malice.arm(person, weapon)` | gives a weapon with full ammunition: `"pistol"`, `"shotgun"` or the hash of one (0.9). `false`: it is on its way, call again in a second |
| `malice.hash(name)` | the game's number for a name |
| `malice.now()` | seconds, for measuring time |

Some functions of the game give back more than one value through their arguments. Put `malice.out.int`, `hash`, `float`, `bool`, `vec` or `thing` there and the values come after the normal answer (0.4):

```lua
local found, place = game.GET_POSITION_BY_SIDE_OF_ROAD(malice.where(), 0, malice.out.vec)
```

Positions are made with `vec(x, y, z)`. They can be added, subtracted and multiplied by a number, and have `:length()`, `:distance(other)`, `:flat(other)` (without height) and `:unit()`.

## People and cars

| | |
|---|---|
| `malice.spawn_person(model, position, heading)` | brings someone into the game |
| `malice.spawn_car(model, position, heading)` | the same for a car, boat or aircraft |
| `malice.delete(thing)` | takes it away; never you or the car you are in |
| `malice.keep(thing)` | it stays when the plugin is switched off |
| `malice.exists(thing)` | true while it is still there |
| `malice.where(thing)`, `malice.ahead(metres)` | where something is, a place in front of you; `malice.ahead(metres, thing)` in front of something else |
| `malice.aimed_at()` | what you aim at, or `nil` |

The two `spawn` functions wait until it is there, so they only work inside `malice.run`. They give back `nil` when it did not work.

```lua
malice.run(function()
    local car = malice.spawn_car("banshee", malice.ahead(8))
    if car then malice.notify("Your car is here") end
end)
```

Everything a plugin made disappears when the plugin is switched off. All plugins together can have 64 people and cars.

Police officers may attack you as soon as they are there.

`malice.model(name)` gives the game's number for a model. `malice.hash(name)` is for all other names.

## Good to know about people and cars

Found out while making a police plugin:

- Somebody without a task goes back to their own life, a driver to their car. After `CLEAR_PED_TASKS` give them the next task at once, for example `TASK_STAND_STILL`.
- `SET_BLOCKING_OF_NON_TEMPORARY_EVENTS` and `SET_PED_KEEP_TASK` keep them at it when something happens around them.
- People in your group get out of a car you are not in.
- The doors of a car are counted 0 and 5 in front, 1 and 6 behind them, 4 and 9 at the back. Which ones a car has differs.
- The speed of a car that stands is not always 0. Compare its place instead.
- A model that is needed for the first time can take too long to load: when `spawn` gives back `nil`, try again.
- `TASK_ARREST_PED` did nothing in our tests, for the player and for officers.

## Marks on the map

```lua
local mark = malice.mark(car, {style = "personal_vehicle", icon = "car", size = 1})
mark:remove()
```

The first value is a position or a person or car, which the mark then follows. Marks have `:move(position)`, `:icon(name)`, `:size(number)` and `:remove()`.

- Styles: `friendly companion cop_persistent heat_vehicle objective mission activity safehouse store personal_vehicle waypoint dead`.
- Icons: `npc car van boat plane taxi cash lock wanted_star objective npc_target`.

## Text on the screen

```lua
local text = malice.text("On duty", 0.5, 0.1, {size = 40, align = "center", color = 0xffffff})
text:set("Speed: %d", 50)
```

Places go from `0, 0` (top left) to `1, 1` (bottom right). Texts have `:set(text, ...)`, `:move(x, y)`, `:color(number)`, `:size(number)` and `:remove()`. There can be 40 of them, one line each. With `outline = true` they get a black edge and can be read on anything (0.8). They are hidden while the game is paused. `<` and `>` can't be shown.

A box behind them (0.4): place of its top left corner, width, height.

```lua
local box = malice.panel(0.7, 0.3, 0.25, 0.2, {color = 0x102040, alpha = 0.8, round = 24})
```

Boxes have `:move(x, y)`, `:size(width, height)`, `:color(number, alpha)`, `:show(true or false)` and `:remove()`. All plugins together can have 24.

The signs on the buttons are boxes too (0.8): the middle, and the height.

```lua
local sign = malice.icon("cross", 0.97, 0.9, 0.03, {color = 0xffffff})
```

There are `up down left right updown cross circle disc`; the first five are the D-pad with that key lit. `:sign(name)` changes one into another.

`malice.screen(place)` gives the x and y where a place in the world is on the screen, or `nil` when you do not see it (0.8). A text that follows a car:

```lua
malice.every(0, function()
	local x, y = malice.screen(malice.where(car) + vec(0, 0, 1.5))
	if x then text:move(x, y) end
end)
```

## The controller

`malice.pad.down("l1")` is true while a button is held, `malice.pad.all("l1", "r1")` while all of them are.

`malice.pad.take("left", "right")` keeps those buttons for your plugin: you still get them, the game doesn't. Every call replaces the one before, and `malice.pad.take()` gives all of them back. During a pause the game has them anyway.

`malice.pad.late(true)` gives L3 to the game a moment later, and not at all when it was L3 + another button (0.5).

`malice.pad.stolen()` is the time (as `malice.now()`) when the menu last used L3 for itself, like L3 + Square, or nil. Your plugin sees L3 go up at that moment: compare it with the time L3 was pressed before you take that for a tap (0.11).

Names: `cross circle square triangle up down left right l1 r1 l2 r2 l3 r3 options touchpad`.

## Rows in the menu

A plugin that adds rows gets a page of its own under **Plugins**.

```lua
local menu = malice.menu
menu.heading("Speed")
local on    = menu.toggle("Run faster", false, function(now_on) end)
local speed = menu.number("How fast", 5, 1, 10, 1, function(value) end)
local color = menu.choice("Color", {"Red", "Blue"}, 1, function(index) end)
local info  = menu.info("Status", "Ready")
menu.button("Do it", function() info:set("Done") end)
```

The function at the end is optional. Rows have `:get()`, `:set(value)`, `:label(text)` and `:remove()`.

## Plugins that talk to each other (0.4)

```lua
malice.send("mymod:arrest", person, "car theft")                 -- in one plugin
malice.on("mymod:arrest", function(person, why) end)             -- in another
```

The name needs a colon. Numbers, texts, true/false, tables, positions, people and cars can be sent.

## Keeping things

`malice.save(table)` keeps a table of numbers, texts, true/false and other tables. `malice.load()` gives it back the next time, or an empty table.

## When Lua is not enough

If your plugin needs something the plugin system can't do, ask on the [Discord](https://discord.gg/GEMCGYfYpS). If the auto loader has to be changed for it, please don't share a modified one: open a pull request, so it can be in the next release for everybody. How is in [CONTRIBUTING.md](https://github.com/Bryce4643/Malice-Menu-and-QoL-Enhancements/blob/main/CONTRIBUTING.md).

## Sharing your plugin

- Zip the `.lua` file, or the whole folder.
- Say which version of Malice Menu it needs, which buttons it uses, and whether you tried it on a store copy.
- Write down where code, sounds and lists come from that are not yours. No music or files of the game.

## Limits

- 16 plugins, 256 KB for each file, 16 KB of saved data for each plugin.
- A plugin may use 704 KB of memory, and all of them together about 790 KB. A small one uses about 80 KB, a large police plugin about 460 KB.
- A callback that runs for too long is stopped, so an endless loop does not freeze the game. Use `malice.run` for long jobs.
- Files, the network and other programs can't be reached from a plugin.

## Police

`examples/Police.lua` is a plugin to play with. It needs a menu with plugin system 0.4. Save your game first and don't use it during missions.

1. Switch **Police** on under **Plugins**, open its page and switch **On duty** on. Your wanted level stays at zero while you are on duty.
2. Aim at someone, stand in front of them, or drive behind a car, and press **D-pad right** to stop them.
3. Choose with **D-pad up/down**, do it with **right**, close the list with **left**. You can ask for ID, search, write a ticket, arrest, or let them go.
4. Arrested people follow you and get into your car. **Send to the station** finishes the arrest.
5. Dispatch offers you a call every few minutes: **right** accepts it, **left** refuses. Aim at people who run or fight to make them give up.
6. On the plugin's page you can call for backup, up to two officers.
