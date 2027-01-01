-- Malice Medical - Emergency Medical Services
-- Plugin system: Malice Lua 5.4 (SDK 0.11)
-- This first implementation establishes the EMS job, dispatch, patient examination,
-- radio controls and persistent duty records. Game-native treatment animations/effects
-- are kept behind explicit validation gates until their exact native behavior is tested.

local menu, pad = malice.menu, malice.pad
local saved = malice.load()

local roles = {"EMT", "Paramedic", "Medical Supervisor"}
local channels = {
	"EMS Dispatch", "Ambulance 1", "Ambulance 2",
	"Hospital", "Supervisor", "Police / Fire"
}
local statuses = {
	"Available", "En route", "On scene", "Transporting",
	"At hospital", "Out of service"
}

local career = {
	shifts = math.max(0, math.tointeger(saved.shifts) or 0),
	calls = math.max(0, math.tointeger(saved.calls) or 0),
	examinations = math.max(0, math.tointeger(saved.examinations) or 0),
	patients = math.max(0, math.tointeger(saved.patients) or 0),
}
local role_index = math.max(1, math.min(#roles, math.tointeger(saved.role) or 1))
local channel_index = math.max(1, math.min(#channels, math.tointeger(saved.channel) or 1))
local status_index = 1
local unit_number = math.max(1, math.tointeger(saved.unit) or 1)
local on_duty = false
local radio_enabled = true
local transmitting = false
local incident, offer
local patient_records = {}
local last_exam = "No patient examined"
local last_tx_beep = 0

-- Forward-declare rows and HUD objects used by callbacks defined below.
local duty_row, role_row, status_row, channel_row, radio_row
local patient_row, exam_row, stats_row
local radio_hud, radio_hint

local function persist()
	malice.save({
		shifts = career.shifts, calls = career.calls,
		examinations = career.examinations, patients = career.patients,
		role = role_index, channel = channel_index, unit = unit_number,
	})
end

local function valid_person(p)
	return p and malice.exists(p) and game.IS_ENTITY_A_PED(p)
		and game.IS_PED_HUMAN(p) and not game.IS_PED_A_PLAYER(p)
end

local function alive(p)
	return valid_person(p) and not game.IS_ENTITY_DEAD(p)
end

local function distance(p)
	return malice.where(p):distance(malice.where())
end

local function health_of(p)
	local hp = game.GET_ENTITY_HEALTH(p)
	local max_hp = game.GET_ENTITY_MAX_HEALTH(p, false)
	if not hp or not max_hp or max_hp <= 0 then return nil end
	return hp, max_hp
end

local function injured_people(range)
	local found = {}
	for _, p in ipairs(malice.people(range or 180)) do
		if alive(p) then
			local hp, max_hp = health_of(p)
			if hp and max_hp and hp < max_hp then
				found[#found + 1] = {ped = p, hp = hp, max = max_hp, distance = distance(p)}
			end
		end
	end
	table.sort(found, function(a, b) return a.distance < b.distance end)
	return found
end

local function remove_incident()
	if incident and incident.mark then incident.mark:remove() end
	incident = nil
end

local function set_status(index)
	status_index = math.max(1, math.min(#statuses, index))
	persist()
end

local function set_channel(index)
	channel_index = math.max(1, math.min(#channels, index))
	persist()
	malice.notify("Radio channel: %s", channels[channel_index])
end

local function close_shift()
	if not on_duty then return end
	on_duty = false
	transmitting = false
	offer = nil
	remove_incident()
	pad.take()
	radio_hud:set("")
	radio_hint:set("")
	persist()
	malice.notify("EMS: You are now off duty.")
end

local function start_shift()
	if on_duty then return end
	on_duty = true
	career.shifts = career.shifts + 1
	status_index = 1
	set_status(1)
	persist()
	duty_row:set(true)
	malice.notify("EMS: %s %02d is on duty. Dispatch is available.", roles[role_index], unit_number)
end

local function request_call()
	if not on_duty then return malice.notify("Go on duty first.") end
	if incident or offer then return malice.notify("You already have an active dispatch.") end
	local nearby = injured_people(250)
	if #nearby == 0 then
		return malice.notify("Dispatch: no injured civilians detected nearby.")
	end
	local p = nearby[1].ped
	local hp, max_hp = health_of(p)
	offer = {
		ped = p, hp = hp, max = max_hp,
		expires = malice.now() + 25,
	}
	local street = malice.street(malice.where(p)) or "Unknown location"
	malice.notify("EMS Dispatch: injured person reported near %s. D-pad RIGHT accept, LEFT decline.", street)
	malice.sound("good")
end

local function accept_call()
	local o = offer
	offer = nil
	if not o or not alive(o.ped) then
		return malice.notify("Dispatch: call is no longer available.")
	end
	incident = {
		ped = o.ped,
		created = malice.now(),
		stage = "En route",
		lost = 0,
		mark = malice.mark(o.ped, {style = "objective", icon = "npc_target"}),
	}
	career.calls = career.calls + 1
	set_status(2)
	persist()
	malice.notify("Dispatch: %s %02d assigned. Proceed to the patient.", roles[role_index], unit_number)
end

local function examine_patient()
	if not on_duty then return malice.notify("Go on duty first.") end
	local target = incident and incident.ped
	if not alive(target) then
		local nearby = injured_people(8)
		target = nearby[1] and nearby[1].ped
	end
	if not alive(target) then return malice.notify("No patient close enough to examine.") end
	if distance(target) > 8 then return malice.notify("Move closer to the patient.") end

	local hp, max_hp = health_of(target)
	if not hp then return malice.notify("Patient vitals are unavailable.") end
	local ratio = hp / max_hp
	local condition = ratio <= 0.25 and "CRITICAL"
		or ratio <= 0.50 and "SERIOUS"
		or ratio <= 0.75 and "MODERATE" or "MINOR"
	last_exam = ("%s | Health %d/%d"):format(condition, hp, max_hp)
	if not patient_records[target] then career.patients = career.patients + 1 end
	patient_records[target] = {
		health = hp, maximum = max_hp, condition = condition,
		examined_at = malice.now(),
	}
	career.examinations = career.examinations + 1
	persist()
	exam_row:set(last_exam)
	malice.notify("Patient examination: %s. Health %d of %d.", condition, hp, max_hp)
	if incident and incident.ped == target then
		incident.stage = "On scene"
		set_status(3)
	end
end

local function close_call()
	if not incident then return malice.notify("There is no active call.") end
	remove_incident()
	set_status(1)
	patient_row:set("No active patient")
	malice.notify("Dispatch: incident closed.")
end

-- ---- dedicated Malice Medical menu page ----
menu.heading("MALICE MEDICAL | EMS")
duty_row = menu.toggle("On duty", false, function(on)
	if on then start_shift() else close_shift() end
end)
role_row = menu.choice("Medical role", roles, role_index, function(index)
	role_index = index
	persist()
end)
status_row = menu.choice("Unit status", statuses, status_index, set_status)
channel_row = menu.choice("Radio channel", channels, channel_index, set_channel)
radio_row = menu.toggle("Radio monitor", true, function(on)
	radio_enabled = on
	if not on then transmitting = false end
end)
menu.button("Request emergency dispatch", request_call)
menu.button("Examine nearest patient", examine_patient)
menu.button("Close active incident", close_call)
patient_row = menu.info("Active patient", "No active patient")
exam_row = menu.info("Last examination", last_exam)
stats_row = menu.info("Shift statistics", "")

local radio_hud = malice.text("", 0.02, 0.08, {
	size = 27, color = 0x9fe6ff, outline = true
})
local radio_hint = malice.text("", 0.02, 0.12, {
	size = 23, color = 0xffffff, outline = true
})

-- Dispatch offer controls and radio PTT use the controller without opening a menu.
malice.on("button", function(name)
	if not on_duty then return end
	if offer then
		if name == "right" then accept_call()
		elseif name == "left" then
			offer = nil
			malice.notify("Dispatch: call declined.")
		end
	end
end)

-- Radio monitor: L1 is the default push-to-talk key. The SDK exposes controller
-- button state and local sound playback, but not microphone capture or network voice.
malice.every(0.05, function()
	if not on_duty or not radio_enabled then
		transmitting = false
		radio_hud:set("")
		radio_hint:set("")
		pad.take()
		return
	end

	pad.take("l1")
	local held = pad.down("l1")
	if held and not transmitting then
		transmitting = true
		last_tx_beep = malice.now()
		malice.sound("good")
	elseif not held and transmitting then
		transmitting = false
		malice.sound("good")
	end

	local tx = transmitting and "TRANSMITTING" or "STANDBY"
	local status = statuses[status_index]
	radio_hud:set("EMS RADIO  |  %s  |  %s", channels[channel_index], tx)
	radio_hint:set("UNIT EMS-%02d  |  %s  |  HOLD L1 TO PTT", unit_number, status)

	if incident and alive(incident.ped) then
		patient_row:set("%s | %.0f m", incident.stage, distance(incident.ped))
	elseif not incident then
		patient_row:set("No active patient")
	end
end)

-- Keep dispatch offers from hanging forever; keep unit status and counters current.
malice.every(1, function()
	if offer and malice.now() > offer.expires then
		offer = nil
		malice.notify("Dispatch: offer expired.")
	end
	if incident and not alive(incident.ped) then
		remove_incident()
		set_status(1)
		malice.notify("Dispatch: patient is no longer available. Incident closed.")
	end
	stats_row:set(("Shifts %d | Calls %d | Patients %d | Exams %d"):format(
		career.shifts, career.calls, career.patients, career.examinations))
end)

malice.on("unload", function()
	on_duty = false
	transmitting = false
	offer = nil
	remove_incident()
	pad.take()
	radio_hud:remove()
	radio_hint:remove()
end)

malice.notify("Malice Medical loaded. Open Plugins > Malice Medical.")
