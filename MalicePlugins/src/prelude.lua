-- The part of the SDK that is written in Lua itself.  Every plugin gets its own copy.
local host = ...
local clock, call, report = host.clock, host.call, host.report
local pack, unpack = table.pack, table.unpack
local create, resume, status, yield, running = coroutine.create, coroutine.resume, coroutine.status, coroutine.yield, coroutine.running

-- positions and directions
local V = {}
V.__index = V
local function vec(x, y, z)
	if type(x) == "table" then x, y, z = x.x or x[1], x.y or x[2], x.z or x[3] end
	return setmetatable({x = (x or 0) + 0.0, y = (y or 0) + 0.0, z = (z or 0) + 0.0}, V)
end
function V.__add(a, b) return vec(a.x + b.x, a.y + b.y, a.z + b.z) end
function V.__sub(a, b) return vec(a.x - b.x, a.y - b.y, a.z - b.z) end
function V.__unm(a) return vec(-a.x, -a.y, -a.z) end
function V.__eq(a, b) return a.x == b.x and a.y == b.y and a.z == b.z end
function V.__mul(a, b)
	if type(a) == "number" then a, b = b, a end
	return vec(a.x * b, a.y * b, a.z * b)
end
function V.__div(a, b) return vec(a.x / b, a.y / b, a.z / b) end
function V.__tostring(a) return ("(%.2f, %.2f, %.2f)"):format(a.x, a.y, a.z) end
function V:length() return math.sqrt(self.x * self.x + self.y * self.y + self.z * self.z) end
function V:distance(o) return (self - o):length() end
function V:flat(o) local x, y = self.x - o.x, self.y - o.y return math.sqrt(x * x + y * y) end
function V:unit() local n = self:length() return n > 0 and self / n or vec() end

local malice = {vec = vec, now = clock, hash = host.hash, model = host.model, log = print, out = host.out, version = "0.11"}

-- the plugin's file runs as a task too, because it may have to wait for its other files
local starting, start_at
local getting -- the task whose file is on its way: one at a time
local function in_task()
	local task, main = running()
	return not main and task ~= starting
end

-- events: malice.on("tick", function(dt) end); returns a function that ends it
-- A name with a colon, as "police:arrest", is an event of the plugins themselves: malice.send("police:arrest", ...)
local events = {tick = {}, button = {}, unload = {}}
local function own_name(name) return type(name) == "string" and name:find(":", 1, true) end
function malice.on(name, fn)
	local list = events[name]
	if not list then
		if not own_name(name) then error("there is no event called " .. tostring(name), 2) end
		list = {}
		events[name] = list
		host.listen()
	end
	if type(fn) ~= "function" then error("malice.on needs a function", 2) end
	local entry = {fn = fn}
	list[#list + 1] = entry
	return function() entry.fn = nil end
end
local function fire(name, ...)
	local list, dead = events[name], false
	if not list then return end
	for i = 1, #list do
		local fn = list[i].fn
		if fn then call(name, fn, ...) else dead = true end
	end
	if dead then
		local keep = {}
		for i = 1, #list do if list[i].fn then keep[#keep + 1] = list[i] end end
		events[name] = keep
	end
end

-- timers and tasks
local jobs = {}
local function add(job)
	jobs[#jobs + 1] = job
	return function()
		job.over = true
		if job.task and job.task == getting then getting = nil end
	end
end
function malice.after(seconds, fn) return add {at = clock() + seconds, fn = fn} end
function malice.every(seconds, fn) return add {at = clock() + seconds, fn = fn, again = seconds} end
-- malice.run(function() ... malice.wait(2) ... end): may wait without holding the game up
function malice.run(fn, ...)
	local args = pack(...)
	return add {at = 0, task = create(function() fn(unpack(args, 1, args.n)) end)}
end
function malice.wait(seconds)
	if not in_task() then error("malice.wait only works inside malice.run", 2) end
	yield(clock() + (seconds or 0))
end
function malice.wait_until(test, seconds)
	local last = seconds and clock() + seconds
	while not test() do
		if last and clock() >= last then return false end
		malice.wait(0)
	end
	return true
end
local function step(job)
	local ok, at = resume(job.task)
	if not ok then job.over = true report(job.task, at) return end
	if status(job.task) == "dead" then job.over = true else job.at = type(at) == "number" and at or 0 end
end
-- the rest of the plugin's other files: require and data
local function fetch(path, code, loud, from)
	local task, main = running()
	if main then error("a file can only be read while the plugin starts, or inside malice.run", 3) end
	if type(path) ~= "string" then error("a file needs a name", 3) end
	while getting and status(getting) ~= "dead" do yield(0) end
	getting = task
	host.fetch(path)
	local there, what, why
	repeat
		yield(0)
		there, what, why = host.fetched(code, "=" .. path, loud, from and from())
	until there
	getting = nil
	if what == false then error(why:find(path, 1, true) == 1 and why or path .. ": " .. why, 3) end
	return what
end
local modules = {} -- name -> {what it gave back} or the task that is reading it
-- again: its code runs every time and is not kept in memory afterwards
function require(name, again)
	local m = modules[name]
	while type(m) == "thread" do
		if m == running() then error("two files need each other: " .. name, 2) end
		if status(m) == "dead" then m = nil break end
		yield(0)
		m = modules[name]
	end
	if m then return m[1] end
	if type(name) ~= "string" then error("require needs the name of a file", 2) end
	local path = name:gsub("%.", "/") .. ".lua"
	modules[name] = running()
	collectgarbage() -- or what stays of this file lies scattered between the rubbish of the last one
	local file = fetch(path, true)
	collectgarbage()
	if not file then
		modules[name] = nil
		error("there is no file " .. path .. " in this plugin's folder", 2)
	end
	local what = file(name)
	if what == nil then what = true end
	modules[name] = not again and {what} or nil
	return what
end
-- a text file of the plugin's folder, nil when there is none
function malice.read(path) return (fetch(path, false)) end
-- a file with one table in it: { ... } or return { ... }; nothing in it can do anything
function malice.data(path)
	local text = fetch(path, false)
	if not text then return nil end
	local file, why = load(text, "=" .. path, "t", {})
	if not file then file = load("return " .. text, "=" .. path, "t", {}) end
	if not file then error(why, 2) end
	local data = file()
	if type(data) ~= "table" then error(path .. " has no table in it", 2) end
	return data
end
local function go_on()
	local ok, at = resume(starting)
	if ok and status(starting) ~= "dead" then start_at = at return end
	local task = starting
	starting = nil
	if not ok then host.broken(task, at) end
end

local function run_jobs(now)
	local list = jobs
	jobs = {}
	for i = 1, #list do
		local job = list[i]
		if not job.over and now >= job.at then
			if job.task then
				call("task", step, job)
			else
				if job.again then job.at = now + job.again else job.over = true end
				call("timer", job.fn)
			end
		end
	end
	for i = 1, #jobs do list[#list + 1] = jobs[i] end
	jobs = {}
	for i = 1, #list do if not list[i].over then jobs[#jobs + 1] = list[i] end end
end

-- the game around you
malice.notify = function(text, ...) host.notify(select("#", ...) > 0 and tostring(text):format(...) or tostring(text)) end
function malice.me() return game.PLAYER_PED_ID() end
function malice.people(range) return host.near(false, range or 50) end
function malice.cars(range) return host.near(true, range or 50) end

function malice.exists(thing) return thing ~= nil and game.DOES_ENTITY_EXIST(thing) end
function malice.where(thing) return game.GET_ENTITY_COORDS(thing or malice.me(), true) end
function malice.ahead(metres, thing)
	return game.GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(thing or malice.me(), vec(0, metres or 3, 0))
end
-- the way it faces in degrees, 0 is north; the game's own functions for this count in radians
function malice.heading(thing) return math.deg(game.GET_ENTITY_HEADING(thing or malice.me())) % 360 end
function malice.aimed_at() return (host.target()) end

-- the name of the street, nil while the game looks it up; also the crossing street, when there is one
local streets = {}
local function street_name(hash)
	if hash == 0 then return nil end
	if not streets[hash] then streets[hash] = host.label(hash) end
	return streets[hash]
end
function malice.street(at)
	local a, b = game.GET_STREET_NAME_AT_COORD(at and vec(at) or malice.where(), malice.out.hash, malice.out.hash)
	return street_name(a), street_name(b)
end
-- the nearest place on a road and the way it runs there, in degrees; nil when none is near
function malice.road(at)
	local found, where, way = game.GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(at and vec(at) or malice.where(), malice.out.vec, malice.out.float, 1, 3.0, false)
	if found and where:length() > 0 then return where, way end
end
-- a text of the game by its name, nil when there is none or while it is looked up
function malice.label(name) return host.label(type(name) == "string" and host.hash(name) or name) end
local sounds = {good = 0x45021b6f, bad = 0xc9206cac}
function malice.sound(name) host.sound(sounds[name] or type(name) == "number" and name or error("malice.sound knows good and bad", 2)) end
-- a wav file of the plugin, one channel, up to 4.8 seconds: 16000 Hz ADPCM, or 8000 Hz mu-law.  loud: 0 to 1.
-- from: the person or thing it comes from, or a place; without it you hear it everywhere, like a radio at your ear.
-- false while another one plays.
local speaker
function malice.play(path, loud, from)
	local x, y, z
	local thing = type(from) == "userdata"
	local function place()
		if not thing or game.DOES_ENTITY_EXIST(from) then
			local at = thing and malice.where(from) or vec(from)
			x, y, z = at.x, at.y, at.z
		end
		return x, y, z
	end
	local plays = fetch(path, "clip", loud, from and place) -- straight from the file: a copy would need as much memory again
	if not plays then error("there is no file " .. path, 2) end
	if plays == 1 then
		local this = {}
		speaker = this
		if from and x then malice.run(function()
			local wall, look = false, 0
			repeat
				if thing and clock() >= look and game.DOES_ENTITY_EXIST(from) then
					look = clock() + 0.25
					local me = malice.me()
					wall = from ~= me and not game.HAS_ENTITY_CLEAR_LOS_TO_ENTITY(me, from, false, false)
				end
				local x, y, z = place()
				local on = speaker == this and host.hear(x, y, z, wall)
				yield(0)
			until not on
		end) end
	end
	return plays == 1
end
-- Gives a weapon.  True: they have it and its ammunition is full.  False: it is on its way, call again in a second.
local guns = {pistol = 0x5875b5dc, shotgun = 0xf238661c}
function malice.arm(who, weapon)
	local gun = guns[weapon] or type(weapon) == "number" and weapon or error("malice.arm knows pistol, shotgun or the hash of a weapon", 2)
	return host.arm(who, gun) == 2
end
-- the number plate of a car, "IC0 86O"; nil when it has none or was only just made
function malice.plate(car)
	local text = host.plate(car)
	return text and (text:gsub("%s+", " "):gsub("^ ", ""):gsub(" $", "")) or nil
end
-- look like somebody else and stay who you are; malice.wear() gives your own look back
function malice.wear(model) return host.wear(model) end

-- One person takes hold of another, with a move of the game's own (a number); an unknown move does nothing.
-- how (all may be left out): at_once = true, and the game's own settings by their place: [0x20] to [0x22], [0x28] to [0x40]
function malice.grapple(who, whom, move, how)
	how = how or {}
	for i, p in ipairs {who or false, whom or false} do
		if type(p) ~= "userdata" or not game.DOES_ENTITY_EXIST(p) or not game.IS_ENTITY_A_PED(p) then error("malice.grapple: argument " .. i .. " must be a person", 2) end
		if game.IS_ENTITY_DEAD(p) or game.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then return false end
	end
	if who == whom or math.type(move) ~= "integer" or move == 0 and not how[0x3c] then error("malice.grapple needs two people and the number of a move", 2) end
	local set = {how[0x20] or 0, how[0x21] or 0, how[0x22] or 0}
	for at = 0x28, 0x40, 4 do set[#set + 1] = (how[at] or 0) & 0xffffffff end
	host.grapple(who, whom, move & 0xffffffff, how.at_once == true, unpack(set))
	return true
end

-- people and cars: made one after another, so this waits.  They go when the plugin is switched off.
local function spawn(kind, name, at, heading)
	if not in_task() then error("people and cars can only be made inside malice.run", 3) end
	at = vec(at)
	local z = at.z - (kind == 1 and 0.9 or 0)
	local ticket = host.spawn(kind, name, at.x, at.y, z, heading or 0)
	while not ticket do
		malice.wait(0)
		ticket = host.spawn(kind, name, at.x, at.y, z, heading or 0)
	end
	local thing
	repeat
		malice.wait(0)
		thing = host.spawned(ticket)
	until thing ~= nil
	if not thing then return nil end
	if kind == 0 and heading then game.SET_ENTITY_HEADING(thing, math.rad(heading)) end
	return thing
end
function malice.spawn_person(name, at, heading) return spawn(0, name, at or malice.ahead(3), heading) end
function malice.spawn_car(name, at, heading) return spawn(1, name, at or malice.ahead(6), heading) end
function malice.spawn_object(name, at, heading) return spawn(2, name, at or malice.ahead(3), heading) end
function malice.delete(thing) return thing ~= nil and host.let_go(thing, true) end
function malice.keep(thing) host.let_go(thing, false) return thing end -- stays when the plugin goes

-- marks on the map
local Mark = {}
Mark.__index = Mark
function Mark:move(at) at = vec(at) game.SET_BLIP_COORDS(self.id, at) return self end
function Mark:icon(name) game.SET_BLIP_SPRITE(self.id, "blip_" .. name, false) return self end
function Mark:size(n) game.SET_BLIP_SCALE(self.id, n) return self end
function Mark:remove() if self.at then host.mark_drop(self.at) self.at, self.id = nil, 0 end end
function malice.mark(where, how)
	how = how or {}
	local thing = type(where) == "userdata" and where
	local p = thing and malice.where(thing) or vec(where)
	local at, id = host.mark("blip_style_" .. (how.style or "friendly"), p.x, p.y, p.z)
	if not at then return nil end
	local m = setmetatable({at = at, id = id}, Mark)
	if how.icon then m:icon(how.icon) end
	if how.size then m:size(how.size) end
	if thing then m.id = host.mark_on(at, thing) end
	return m
end

-- texts on the screen: x and y from 0 (left, top) to 1 (right, bottom)
local sides = {left = 0, center = 1, right = 2}
local Text = {}
Text.__index = Text
local function put(t) host.text_put(t.at, t.text, t.x, t.y, t.high, t.side, t.paint, t.outline, t.font) return t end
function Text:set(text, ...) self.text = select("#", ...) > 0 and tostring(text):format(...) or tostring(text) return put(self) end
function Text:move(x, y) self.x, self.y = x, y return put(self) end
function Text:color(c) self.paint = c return put(self) end
function Text:size(n) self.high = math.floor(n) return put(self) end
function Text:remove() if self.at then host.text_drop(self.at) self.at = nil end end
local fonts = {normal = 30, heavy = 16, bold = 13, regular = 12}
function malice.text(text, x, y, how) -- outline: true, or how thick it is (the game's own prompts: 6)
	how = how or {}
	local side = sides[how.align or "left"] or error("align is left, center or right", 2)
	return put(setmetatable({at = host.text(), text = tostring(text), x = x or 0.5, y = y or 0.5,
		high = math.floor(how.size or 40), side = side, paint = how.color or 0xffffff, outline = how.outline, font = how.font and (fonts[how.font] or error("there is no font called " .. tostring(how.font), 2))}, Text))
end

-- boxes behind the texts: x, y (left, top), width and height from 0 to 1
local Panel = {}
Panel.__index = Panel
local function lay(p)
	host.panel_put(p.at, p.x, p.y, p.wide, p.high, p.paint, p.hidden and 0 or math.floor(p.thick * 100 + 0.5), p.round, p.shape or 0)
	return p
end
function Panel:move(x, y) self.x, self.y = x, y return lay(self) end
function Panel:size(wide, high) self.wide, self.high = wide, high return lay(self) end
function Panel:color(c, alpha) self.paint, self.thick = c, alpha or self.thick return lay(self) end
function Panel:show(on) self.hidden = not on return lay(self) end
function Panel:remove() if self.at then host.panel_drop(self.at) self.at = nil end end
function malice.panel(x, y, wide, high, how)
	how = how or {}
	return lay(setmetatable({at = host.panel(), x = x, y = y, wide = wide, high = high, paint = how.color or 0x0a0a0a,
		thick = how.alpha or 0.8, round = math.floor(how.round or 24), hidden = how.hidden}, Panel))
end

-- signs like the ones on the buttons; x, y is their middle, size their height
local shapes = {up = 1, down = 2, left = 3, right = 4, cross = 5, circle = 6, updown = 7,
	key_cross = 8, key_circle = 9, key_square = 10, key_triangle = 11, held = 12, fade = 13, key_l2 = 14}
local Icon = setmetatable({}, Panel)
Icon.__index = Icon
function Icon:move(x, y) return Panel.move(self, x - self.wide / 2, y - self.high / 2) end
function malice.icon(name, x, y, size, how)
	how = how or {}
	size = size or 0.03
	local wide = size * 9 / 16
	return lay(setmetatable({at = host.panel(), x = x - wide / 2, y = y - size / 2, wide = wide, high = size, paint = how.color or 0xffffff,
		thick = how.alpha or 1, round = name == "held" and 100 or math.floor(size * 2160 + 0.5), hidden = how.hidden,
		shape = name == "disc" and 0 or shapes[name] or error("there is no icon called " .. tostring(name), 2)}, Icon))
end
function Icon:fill(part) self.round = math.floor(math.max(0, math.min(1, part)) * 100 + 0.5) return lay(self) end -- of "held"
function Icon:sign(name) self.shape = shapes[name] or 0 return lay(self) end
-- where a place in the world is on the screen, nil when you do not see it
function malice.screen(at)
	local seen, x, y = game.GET_SCREEN_COORD_FROM_WORLD_COORD(vec(at), malice.out.float, malice.out.float)
	if seen and x >= 0 and x <= 1 and y >= 0 and y <= 1 then return x, y end
end

-- the controller; nothing is pressed while the menu is open
local bits = {cross = 0x4000, circle = 0x2000, square = 0x8000, triangle = 0x1000, up = 0x10, right = 0x20, down = 0x40, left = 0x80,
	l1 = 0x400, r1 = 0x800, l2 = 0x100, r2 = 0x200, l3 = 2, r3 = 4, options = 8, touchpad = 0x100000}
local held, kept, late = 0, 0, 0
local ours, stolen -- L3 belongs to the menu until it is let go of, and since when
local function bit(name) return bits[name] or error("there is no button called " .. tostring(name), 3) end
malice.pad = {
	down = function(name) return held & bit(name) ~= 0 end,
	all = function(...)
		for _, name in ipairs {...} do if held & bit(name) == 0 then return false end end
		return true
	end,
	-- these buttons are for the plugin only, until it calls this again: take() gives all of them back
	take = function(...)
		local all = 0
		for _, name in ipairs {...} do all = all | bit(name) end
		kept = all
		host.hide(kept | late)
	end,
	-- when the menu last used L3 for itself (L3 + Square and the like), nil when never.  The plugin sees L3 go up then, and not
	-- down again before it was really let go of: compare this with the time it was pressed.
	stolen = function() return stolen end,
	-- the game gets L3 a moment later, and not at all when it turns out to be L3 + another button
	late = function(on)
		late = on and 0x80000000 or 0
		host.hide(kept | late)
	end,
}

-- rows on the plugin's page in the menu
local on_row = {}
local Row = {}
Row.__index = Row
local function value(r)
	local v = host.row_get(r.id)
	if r.kind == 2 then return v ~= 0 elseif r.kind == 4 then return v + 1 end
	return v
end
function Row:get() return value(self) end
function Row:set(v) host.row_set(self.id, self.kind == 4 and v - 1 or v) end
function Row:label(text) host.row_label(self.id, text) end
function Row:remove() host.row_drop(self.id) on_row[self.id] = nil end
local function row(kind, fn, ...)
	if fn ~= nil and type(fn) ~= "function" then error("the last value of a menu row must be a function", 3) end
	local r = setmetatable({kind = kind, id = host.row(kind, ...)}, Row)
	on_row[r.id] = {row = r, fn = fn}
	return r
end
malice.menu = {
	button = function(label, fn) return row(0, fn, label) end,
	toggle = function(label, on, fn) return row(2, fn, label, on and true or false) end,
	number = function(label, v, min, max, step, fn) return row(3, fn, label, v, min, max, step or 1) end,
	choice = function(label, names, v, fn) return row(4, fn, label, (v or 1) - 1, 0, 0, 0, "", names) end,
	info = function(label, text) return row(5, nil, label, 0, 0, 0, 0, text) end,
	heading = function(label) return row(6, nil, label) end,
}

-- a table that is still there after the game was closed: numbers, texts, true/false and tables of those
local function write(v, out, deep, live)
	local t = type(v)
	if live then -- for another plugin: also positions, people and cars
		if v == nil then out[#out + 1] = "nil" return end
		if t == "userdata" then out[#out + 1] = ("E%q"):format(host.id(v)) return end
		if getmetatable(v) == V then out[#out + 1] = ("V(%q,%q,%q)"):format(v.x, v.y, v.z) return end
	end
	if t == "table" then
		if deep > 20 then error("this table goes too deep (is it inside itself?)", 0) end
		out[#out + 1] = "{"
		for k, x in pairs(v) do
			out[#out + 1] = "["
			write(k, out, deep + 1, live)
			out[#out + 1] = "]="
			write(x, out, deep + 1, live)
			out[#out + 1] = ","
		end
		out[#out + 1] = "}"
	elseif t == "string" or t == "number" then out[#out + 1] = ("%q"):format(v)
	elseif t == "boolean" then out[#out + 1] = tostring(v)
	else error((live and "cannot send a " or "cannot save a ") .. t, 0) end
end
-- to every other plugin that listens, with malice.on(name, function(...) end)
function malice.send(name, ...)
	if not own_name(name) then error('the name of an event between plugins needs a colon, as "police:arrest"', 2) end
	local out, values = {name, "\0return "}, pack(...)
	for i = 1, values.n do
		if i > 1 then out[#out + 1] = "," end
		local ok, why = pcall(write, values[i], out, 0, true)
		if not ok then error(why, 2) end
	end
	host.send(table.concat(out))
end
local letter_words = {E = host.thing, V = vec}
local function open_letter(place)
	local text = host.letter(place)
	local cut = text:find("\0", 1, true)
	local name = text:sub(1, cut - 1)
	if events[name] then fire(name, load(text:sub(cut + 1), "=event", "t", letter_words)()) end
end
function malice.save(data)
	if type(data) ~= "table" then error("malice.save needs a table", 2) end
	local out = {"return "}
	local ok, why = pcall(write, data, out, 0)
	if not ok then error(why, 2) end
	host.keep(table.concat(out))
end
function malice.load()
	local f = host.saved and load(host.saved, "=saved", "t", {})
	local ok, data = pcall(f or error)
	return ok and type(data) == "table" and data or {}
end

_G.malice, _G.vec = malice, vec
_G.dofile, _G.loadfile = nil, nil
local last
return function(name, id)
	if name == "tick" then
		local now, pad = clock(), host.buttons()
		if pad & 0x40000000 ~= 0 then ours, stolen = true, now elseif pad & 2 == 0 then ours = false end
		pad = pad & (ours and ~0x40000002 or ~0x40000000)
		local new = pad & ~held
		held = pad
		if starting then
			if now >= start_at then
				host.long()
				go_on()
			end
			return
		end
		if new ~= 0 then for button, b in pairs(bits) do if new & b ~= 0 then fire("button", button) end end end
		run_jobs(now)
		fire("tick", last and now - last or 0.0)
		last = now
	elseif name == "letter" then
		if not starting then open_letter(id) end
	elseif name == "row" then
		if starting then return end
		local r = on_row[id]
		if r and r.fn then if r.row.kind == 0 then call("row", r.fn) else call("row", r.fn, value(r.row)) end end
	else
		fire(name)
	end
end, vec, function(file)
	starting = create(file)
	go_on()
end
