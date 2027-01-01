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
	handoffs = math.max(0, math.tointeger(saved.handoffs) or 0),
	admissions = math.max(0, math.tointeger(saved.admissions) or 0),
	discharges = math.max(0, math.tointeger(saved.discharges) or 0),
	xp = math.max(0, math.tointeger(saved.xp) or 0),
	trauma_kits = math.max(0, math.tointeger(saved.trauma_kits) or 6),
	cpr_kits = math.max(0, math.tointeger(saved.cpr_kits) or 3),
}
local hospital_sites = type(saved.hospital_sites) == "table" and saved.hospital_sites or {}
local hospital_interiors = {}
local hospital_seen = {}
for _, interior in ipairs(type(saved.hospital_interiors) == "table" and saved.hospital_interiors or {}) do
	local id = math.tointeger(interior)
	if id and id > 0 and not hospital_seen[id] then
		hospital_seen[id] = true
		hospital_interiors[#hospital_interiors + 1] = id
	end
end
local role_index = math.max(1, math.min(#roles, math.tointeger(saved.role) or 1))
local channel_index = math.max(1, math.min(#channels, math.tointeger(saved.channel) or 1))
local status_index = 1
local unit_number = math.max(1, math.min(99, math.tointeger(saved.unit) or 1))
local on_duty = false
local radio_enabled = true
local transmitting = false
local incident, offer
local hospital_patient
local hospital_patient_bed
local hospital_beds = {false, false, false}
local hospital_treatment_busy = false
local hospital_assessment_busy = false
local hospital_transfer_busy = false
local ambulance, ambulance_mark
local stretcher, stretcher_patient, stretcher_loaded_in_ambulance
local stretcher_mark, stretcher_row
local gurney_mark
local crew = {}
local siren_mode = 0
local hospital_mark, hospital_destination
local remove_ambulance, remove_stretcher
local nearest_hospital_route
local set_status
local hospital_sites_row, hospital_patient_row, hospital_beds_row, hospital_history_row
local hospital_history_index = 0
local hospital_bed_rows = {}
local hospital_treatment_options = {"Trauma stabilization", "Recovery care"}
local hospital_treatment_index = 1
local patient_records = {}
local last_examined_patient
local current_interior_id
local care_busy = false
local last_exam = "No patient examined"
local radio_history = type(saved.radio_history) == "table" and saved.radio_history or {}
local dispatch_history = type(saved.dispatch_history) == "table" and saved.dispatch_history or {}
local radio_alerts = type(saved.radio_alerts) == "table" and saved.radio_alerts or {}
local radio_history_index, dispatch_history_index, radio_alert_index = 1, 1, 1

-- Forward-declare rows and HUD objects used by callbacks defined below.
local duty_row, role_row, status_row, channel_row, radio_row
local patient_row, exam_row, stats_row, care_row, ambulance_row, radio_log_row
local radio_hud, radio_hint
local patient_ui = {helpers = {}}

local earned_certs
local function persist()
	malice.save({
		shifts = career.shifts, calls = career.calls,
		examinations = career.examinations, patients = career.patients,
		handoffs = career.handoffs,
		admissions = career.admissions, discharges = career.discharges,
		xp = career.xp, certifications = earned_certs, radio_history = radio_history, dispatch_history = dispatch_history, radio_alerts = radio_alerts,
 		trauma_kits = career.trauma_kits, cpr_kits = career.cpr_kits,
		hospital_interiors = hospital_interiors, hospital_sites = hospital_sites,
		role = role_index, channel = channel_index, unit = unit_number,
	})
end


local career_ranks = {
	{xp = 0, name = "CADET"}, {xp = 100, name = "EMT"},
	{xp = 300, name = "PARAMEDIC"}, {xp = 700, name = "SENIOR PARAMEDIC"},
	{xp = 1300, name = "MEDICAL SUPERVISOR"}, {xp = 2200, name = "FIELD TRAINING OFFICER"},
}
local function career_rank()
	local rank = career_ranks[1]
	for _, candidate in ipairs(career_ranks) do if career.xp >= candidate.xp then rank = candidate end end
	return rank
end
local certifications = {
  {name = "Field care", xp = 0},
  {name = "Resuscitation", xp = 100},
  {name = "Advanced trauma", xp = 300},
  {name = "Hospital care", xp = 700},
}
earned_certs = type(saved.certifications) == "table" and saved.certifications or {}
local function certified(index)
  return index == 1 or earned_certs[tostring(index)] == true
end
local function enroll_cert(index)
  local cert = certifications[index]
  if not cert then return end
  if certified(index) then return malice.notify("Already certified: %s", cert.name) end
  if career.xp < cert.xp then return malice.notify("%s requires %d career XP.", cert.name, cert.xp) end
  earned_certs[tostring(index)] = true
  persist()
  malice.notify("EMS certification unlocked: %s", cert.name)
end
local function supply_capacity()
	local rank = career_rank()
	local tier = 1
	for index, candidate in ipairs(career_ranks) do if rank == candidate then tier = index end end
	return 6 + (tier - 1) * 2, 3 + (tier - 1)
end
local function award_xp(amount, reason)
	local before = career_rank().name
	career.xp = career.xp + math.max(0, math.tointeger(amount) or 0)
	local after = career_rank().name
	persist()
	if before ~= after then malice.notify("EMS PROMOTION: %s | %d career XP", after, career.xp)
	else malice.notify("EMS career +%d XP | %d total | %s", amount, career.xp, reason or "Service recorded") end
end
local function push_history(list, message, limit)
	table.insert(list, 1, ("%.0f | %s"):format(malice.now(), tostring(message)))
	while #list > limit do table.remove(list) end
end
local function record_dispatch(message)
	push_history(dispatch_history, message, 20)
	persist()
end
local last_voice_stage
local last_eta_voice_bucket
local function play_voice_clip(name)
	malice.run(function()
		local ok, result = pcall(malice.play, "audio/" .. name, 0.88)
		if not ok then malice.log("EMS voice clip failed: %s", tostring(result)) end
	end)
end
local function announce_voice_stage(stage)
	if last_voice_stage == stage then return end
	last_voice_stage = stage
	last_eta_voice_bucket = nil
	local clips = {
		["En route"] = "dispatch.wav",
		["On scene"] = "on_scene.wav",
		["Transporting"] = "transport.wav",
		["At hospital"] = "hospital.wav",
	}
	local clip = clips[stage]
	if clip then play_voice_clip(clip) end
end

local function queue_radio_alert(priority, message)
	local level = math.max(1, math.min(4, math.tointeger(priority) or 3))
	table.insert(radio_alerts, 1, {at = malice.now(), priority = level, message = tostring(message)})
	while #radio_alerts > 8 do table.remove(radio_alerts) end
	radio_alert_index = 1
	persist()
	malice.sound(level == 1 and "bad" or "good")
	malice.notify("RADIO PRIORITY %d | %s", level, tostring(message))
end
local function show_radio_alert(delta)
	if #radio_alerts == 0 then return malice.notify("No queued radio alerts.") end
	radio_alert_index = math.max(1, math.min(#radio_alerts, radio_alert_index + delta))
	local alert = radio_alerts[radio_alert_index]
	malice.notify("ALERT %d/%d | P%d | %s", radio_alert_index, #radio_alerts, alert.priority or 3, alert.message or "")
end
local function clear_radio_alerts()
	radio_alerts = {}
	radio_alert_index = 1
	persist()
	malice.notify("Radio alert queue cleared.")
end
local function show_radio_history(delta)
	if #radio_history == 0 then return malice.notify("No radio traffic recorded yet.") end
	radio_history_index = math.max(1, math.min(#radio_history, radio_history_index + delta))
	radio_log_row:set("%s", radio_history[radio_history_index])
	malice.notify("RADIO LOG %d/%d: %s", radio_history_index, #radio_history, radio_history[radio_history_index])
end
local function show_dispatch_history(delta)
	if #dispatch_history == 0 then return malice.notify("No dispatch history recorded yet.") end
	dispatch_history_index = math.max(1, math.min(#dispatch_history, dispatch_history_index + delta))
	malice.notify("CALL LOG %d/%d: %s", dispatch_history_index, #dispatch_history, dispatch_history[dispatch_history_index])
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

local function estimate_call_eta()
	if not incident or not alive(incident.ped) then return nil end
	local destination
	if incident.stage == "Transporting" then
		if not hospital_destination then return nil end
		destination = hospital_destination
	else
		destination = malice.where(incident.ped)
	end
	local origin = ambulance and malice.exists(ambulance) and malice.where(ambulance) or malice.where()
	local metres = origin:distance(destination)
	return math.max(1, math.ceil((metres * 1.25 / 10.0 + 20.0) / 60.0))
end

local function health_of(p)
	local hp = game.GET_ENTITY_HEALTH(p)
	local max_hp = game.GET_ENTITY_MAX_HEALTH(p, false)
	if not hp or not max_hp or max_hp <= 0 then return nil end
	return hp, max_hp
end

local function is_admitted_patient(p)
	for _, occupant in ipairs(hospital_beds) do
		if occupant == p then return true end
	end
	return false
end

local function injured_people(range)
	local found = {}
	for _, p in ipairs(malice.people(range or 180)) do
		if alive(p) and not is_admitted_patient(p) then
			local hp, max_hp = health_of(p)
			if hp and max_hp and hp < max_hp then
				found[#found + 1] = {ped = p, hp = hp, max = max_hp, distance = distance(p)}
			end
		end
	end
	table.sort(found, function(a, b) return a.distance < b.distance end)
	return found
end

remove_stretcher = function()
	if stretcher_patient and malice.exists(stretcher_patient) then
		local drop = stretcher and malice.exists(stretcher) and malice.where(stretcher) or malice.where(stretcher_patient)
		if stretcher_loaded_in_ambulance and ambulance and malice.exists(ambulance) then
			local ok, at = pcall(game.GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, ambulance, vec(0, -3.0, 0))
			if ok and at then drop = at end
		end
		pcall(game.DETACH_ENTITY, stretcher_patient, false, true)
		pcall(game.SET_ENTITY_COLLISION, stretcher_patient, true, true, false)
		pcall(game.SET_ENTITY_COORDS, stretcher_patient, drop, false, false, false, false, 0.0)
	end
	if stretcher and malice.exists(stretcher) then
		pcall(game.DETACH_ENTITY, stretcher, false, true)
		malice.delete(stretcher)
	end
	if stretcher_mark then stretcher_mark:remove() stretcher_mark = nil end
	stretcher, stretcher_patient, stretcher_loaded_in_ambulance = nil, nil, false
	if stretcher_row then stretcher_row:set("Not deployed") end
end

remove_ambulance = function()
	remove_stretcher()
	for _, member in ipairs(crew) do if malice.exists(member) then malice.delete(member) end end
	crew = {}
	crew.follow_modes = {}
	siren_mode = 0
	if ambulance_mark then ambulance_mark:remove() ambulance_mark = nil end
	if ambulance and malice.exists(ambulance) then malice.delete(ambulance) end
	ambulance = nil
	if ambulance_row then ambulance_row:set("No EMS vehicle deployed") end
end

local function deploy_ambulance()
	if not on_duty then return malice.notify("Go on duty first.") end
	if ambulance and malice.exists(ambulance) then
		return malice.notify("An EMS vehicle is already deployed.")
	end
	malice.run(function()
		local vehicle = malice.spawn_car("ambulance", malice.ahead(8), malice.heading())
		if not vehicle then return malice.notify("Ambulance model unavailable. Check this GTA build's vehicle model names.") end
		ambulance = vehicle
		-- Crew are owned by this plugin and removed with the ambulance.
		for i = 1, 2 do
			local model = i == 1 and "s_m_m_doctor_01" or "s_f_y_scrubs_01"
			local ok, member = pcall(malice.spawn_person, model, malice.ahead(4 + i), malice.heading())
			if (not ok or not member) and i == 1 then
				-- Fall back to the known paramedic ped if this game build lacks the doctor model.
				ok, member = pcall(malice.spawn_person, "s_m_m_paramedic_01", malice.ahead(5), malice.heading())
			end
			if ok and member then
				crew[#crew + 1] = member
				pcall(game.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, member, true)
				pcall(game.SET_PED_KEEP_TASK, member, true)
				local offset = i == 1 and vec(1.15, -1.8, 0) or vec(-1.15, -2.6, 0)
				game.TASK_FOLLOW_TO_OFFSET_OF_ENTITY(member, malice.me(), offset, 2.0, -1, 2.0, true, false, false, false, false)
				crew.follow_modes[member] = "follow"
			end
		end
		ambulance_mark = malice.mark(vehicle, {style = "personal_vehicle", icon = "van"})
		ambulance_row:set("EMS ambulance deployed")
		malice.notify("EMS ambulance deployed nearby. Enter it and return to the patient.")
	end)
end

-- Keep the nurse and doctor with the player while on duty. They board the EMS
-- ambulance when the player enters it, and return to a walking escort on foot.
-- Active on-scene assignments are left alone so patient-care orders are not
-- overwritten by the follow controller.
malice.every(1.5, function()
	if not on_duty or #crew == 0 then return end
	local player = malice.me()
	local player_in_ambulance = ambulance and malice.exists(ambulance)
		and game.IS_PED_IN_VEHICLE(player, ambulance, false, false, false)
	local transporting = incident and incident.stage == "Transporting"
	local at_scene = incident and incident.stage == "On scene"
	for index, member in ipairs(crew) do
		if alive(member) then
			local mode = crew.follow_modes[member]
			if at_scene then
				crew.follow_modes[member] = "scene"
			elseif player_in_ambulance or transporting then
				if ambulance and malice.exists(ambulance)
					and game.IS_PED_IN_VEHICLE(member, ambulance, false, false, false) then
					crew.follow_modes[member] = "ride"
				elseif game.IS_PED_IN_ANY_VEHICLE(member, false, false, false) then
					if mode ~= "leaving" then
						game.TASK_LEAVE_ANY_VEHICLE(member, 0, 0)
						crew.follow_modes[member] = "leaving"
					end
				elseif ambulance and malice.exists(ambulance) and mode ~= "entering" then
					game.TASK_ENTER_VEHICLE(member, ambulance, -1, index, 2.0, 1)
					crew.follow_modes[member] = "entering"
				end
			else
				if game.IS_PED_IN_ANY_VEHICLE(member, false, false, false) then
					if mode ~= "leaving" then
						game.TASK_LEAVE_ANY_VEHICLE(member, 0, 0)
						crew.follow_modes[member] = "leaving"
					end
				elseif mode ~= "follow" then
					local offset = index == 1 and vec(1.15, -1.8, 0) or vec(-1.15, -2.6, 0)
					game.TASK_FOLLOW_TO_OFFSET_OF_ENTITY(member, player, offset, 2.0, -1, 2.0, true, false, false, false, false)
					crew.follow_modes[member] = "follow"
				end
			end
		else
			crew.follow_modes[member] = nil
		end
	end
end)


local function stage_crew_at_stretcher()
	if not stretcher or not malice.exists(stretcher) then return end
	local sent = 0
	for _, member in ipairs(crew) do
		if alive(member) then
			sent = sent + 1
			malice.run(function()
				if game.IS_PED_IN_ANY_VEHICLE(member, false, false, false) then
					game.TASK_LEAVE_ANY_VEHICLE(member, 0, 0)
					malice.wait_until(function()
						return not alive(member) or not game.IS_PED_IN_ANY_VEHICLE(member, false, false, false)
					end, 8)
				end
				if not alive(member) or not stretcher or not malice.exists(stretcher) then return end
				game.TASK_GO_TO_ENTITY(member, stretcher, -1, 1.5, 1.0)
				local arrived = malice.wait_until(function()
					return not alive(member) or not stretcher or not malice.exists(stretcher)
						or malice.where(member):distance(malice.where(stretcher)) <= 2.0
				end, 25)
				if arrived and alive(member) then game.TASK_STAND_STILL(member, 15000) end
			end)
		end
	end
	if sent == 0 then malice.notify("No active backup medics. Deploy backup medical staff for stretcher assistance.") end
end

local function deploy_physical_stretcher()
	if not on_duty then return malice.notify("Go on duty first.") end
	if stretcher and malice.exists(stretcher) then return malice.notify("A physical stretcher is already deployed.") end
	local target = incident and incident.ped
	if not alive(target) then return malice.notify("Accept or select an active patient first.") end
	if distance(target) > 8.0 then return malice.notify("Move closer to the active patient before deploying the stretcher.") end
	local at = game.GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(target, vec(0, 1.5, 0))
	local heading = game.GET_ENTITY_HEADING(target)
	malice.run(function()
		local ok, object = pcall(malice.spawn_object, "prop_am_gurney_01a", at, heading)
		if not ok or not object or not malice.exists(object) then
			return malice.notify("Physical stretcher could not be created. Check the Malice object-host build and model availability.")
		end
		stretcher = object
		stretcher_mark = malice.mark(object, {style = "objective", icon = "objective"})
		if stretcher_row then stretcher_row:set("Physical stretcher deployed | Awaiting patient") end
		malice.notify("Physical hospital stretcher deployed beside the patient.")
	end)
end

local function check_stretcher_carry_support()
	if not stretcher or not malice.exists(stretcher) then
		return malice.notify("Deploy the physical stretcher before checking carry support.")
	end
	local ok, carriable = pcall(game.GET_IS_CARRIABLE_ENTITY, stretcher)
	if not ok then
		malice.log("EMS stretcher carry diagnostic failed: %s", tostring(carriable))
		return malice.notify("Carry diagnostic unavailable. Check the Malice native bridge log.")
	end

	-- Probe the game's optimal configs and request their assets. This never
	-- starts TASK_CARRIABLE; pressing again later checks async load completion.
	local model_ok, model_hash = pcall(game.GET_ENTITY_MODEL, stretcher)
	local state_ok, state = pcall(game.GET_CARRIABLE_ENTITY_STATE, stretcher)
	local crew_parts = {}
	for index, member in ipairs(crew) do
		if alive(member) then
			local distance_ok, metres = pcall(function()
				return malice.where(member):distance(malice.where(stretcher))
			end)
			crew_parts[#crew_parts + 1] = ("%d:%s"):format(index,
				distance_ok and ("%.1fm"):format(metres) or "distance-unavailable")
		else
			crew_parts[#crew_parts + 1] = ("%d:unavailable"):format(index)
		end
	end
	local config_parts, load_parts = {}, {}
	for index = 0, 3 do
		local config_ok, config = pcall(game._GET_OPTIMAL_CARRY_CONFIG, stretcher, index)
		if config_ok and config and config ~= 0 then
			config_parts[#config_parts + 1] = ("%d=%s"):format(index, tostring(config))
			local request_ok, request_err = pcall(game._REQUEST_CARRIABLE_CONFIG, config, stretcher)
			local loaded_ok, loaded = pcall(game._HAS_REQUESTED_CARRIABLE_CONFIG_LOADED, config, stretcher)
			load_parts[#load_parts + 1] = ("%d:%s"):format(index,
				loaded_ok and (loaded and "loaded" or (request_ok and "pending" or "request-failed"))
					or (request_ok and "load-check-unavailable" or tostring(request_err)))
		else
			config_parts[#config_parts + 1] = ("%d=%s"):format(index, config_ok and "none" or "unavailable")
			load_parts[#load_parts + 1] = ("%d:n/a"):format(index)
		end
	end
	local state_text = state_ok and tostring(state) or "unavailable"
	local configs_text, loads_text = table.concat(config_parts, ", "), table.concat(load_parts, ", ")
	malice.log("EMS gurney diagnostic: entity=%s model=%s carriable=%s state=%s crew_distances={%s} optimal_configs={%s} config_loads={%s}",
		tostring(stretcher), model_ok and tostring(model_hash) or "unavailable",
		tostring(carriable), state_text, table.concat(crew_parts, ", "), configs_text, loads_text)
	if carriable then
		malice.notify("GURNEY CHECK | carriable YES | state %s | config load results logged. No carry task started.", state_text)
	else
		malice.notify("GURNEY CHECK | carriable NO | state %s | config load results logged. No carry task started.", state_text)
	end
end

local function load_patient_onto_stretcher()
	if not on_duty then return malice.notify("Go on duty first.") end
	if not stretcher or not malice.exists(stretcher) then return malice.notify("Deploy a physical stretcher first.") end
	local target = incident and incident.ped
	if not alive(target) then return malice.notify("No active living patient.") end
	if stretcher_patient then return malice.notify("A patient is already assigned to this stretcher.") end
	if game.IS_PED_IN_ANY_VEHICLE(target, false, false, false) then return malice.notify("Patient is already inside a vehicle.") end
	if malice.where(target):distance(malice.where(stretcher)) > 3.5 then
		return malice.notify("Move the stretcher within 3.5 metres of the patient.")
	end
	local ok = pcall(function()
		game.ATTACH_ENTITY_TO_ENTITY(target, stretcher, -1, vec(0, 0, 0.78), vec(90, 0, 0), false, false, false, true, 0)
		game.SET_ENTITY_COLLISION(target, false, false, false)
	end)
	if not ok or not game.IS_ENTITY_ATTACHED_TO_ENTITY(target, stretcher) then
		pcall(game.SET_ENTITY_COLLISION, target, true, true, false)
		return malice.notify("Patient attachment failed. Reposition the stretcher and retry.")
	end
	stretcher_patient = target
	stretcher_loaded_in_ambulance = false
	if stretcher_row then stretcher_row:set("Patient secured on physical stretcher") end
	stage_crew_at_stretcher()
	malice.notify("Patient secured on the physical stretcher. Backup medics are moving to assist.")
end

local function load_stretcher_into_ambulance()
	if not on_duty then return malice.notify("Go on duty first.") end
	if not ambulance or not malice.exists(ambulance) then return malice.notify("Deploy an EMS ambulance first.") end
	if not stretcher or not malice.exists(stretcher) or not stretcher_patient or not alive(stretcher_patient)
		or not incident or incident.ped ~= stretcher_patient then
		return malice.notify("Deploy the stretcher and secure the active patient on it first.")
	end
	if not game.IS_ENTITY_ATTACHED_TO_ENTITY(stretcher_patient, stretcher) then
		return malice.notify("The patient is no longer secured to the stretcher.")
	end
	if malice.where(stretcher):distance(malice.where(ambulance)) > 8.0 then
		return malice.notify("Bring the ambulance within 8 metres of the stretcher.")
	end
	if malice.where():distance(malice.where(ambulance)) > 12.0 then
		return malice.notify("Move beside the ambulance to supervise stretcher loading.")
	end
	local speed = game.GET_ENTITY_SPEED(ambulance)
	if speed and speed > 1.0 then return malice.notify("Stop the ambulance before loading the stretcher.") end
	local ok = pcall(function()
		game.ATTACH_ENTITY_TO_ENTITY(stretcher, ambulance, -1, vec(0, -2.1, 0.85), vec(0, 0, 0), false, false, false, false, 0)
	end)
	if not ok or not game.IS_ENTITY_ATTACHED_TO_ENTITY(stretcher, ambulance) then
		return malice.notify("Stretcher could not be secured to the ambulance. Check rear access and reposition.")
	end
	stretcher_loaded_in_ambulance = true
	for _, member in ipairs(crew) do
		if alive(member) then game.TASK_GO_TO_ENTITY(member, ambulance, -1, 2.5, 1.0) end
	end
	incident.stage = "Transporting"
	announce_voice_stage("Transporting")
	set_status(4)
	if not nearest_hospital_route() then malice.notify("Register a hospital interior to enable automatic routing.") end
	if stretcher_row then stretcher_row:set("Patient + stretcher secured in ambulance") end
	patient_row:set("Patient on stretcher | Transporting")
	malice.send("malice-medical:patient_loaded", ("EMS-%02d"):format(unit_number), stretcher_patient, ambulance)
	malice.notify("Patient and physical stretcher secured in the ambulance. Drive to the hospital.")
end


local patient_loading_busy = false
local function load_patient()
	if not on_duty then return malice.notify("Go on duty first.") end
	if patient_loading_busy then return malice.notify("Patient loading is already in progress.") end
	if not ambulance or not malice.exists(ambulance) then
		return malice.notify("Deploy an EMS ambulance first.")
	end
	local target = incident and incident.ped
	if not alive(target) then return malice.notify("No active patient to load.") end
	if stretcher_patient == target then return malice.notify("Patient is on the physical stretcher. Use Load stretcher into ambulance.") end
	if distance(target) > 5.0 or malice.where(ambulance):distance(malice.where(target)) > 7.0 then
		return malice.notify("Bring the ambulance within 5 metres of the patient.")
	end
	if malice.where():distance(malice.where(ambulance)) > 12.0 then
		return malice.notify("Move closer to the ambulance before supervising patient loading.")
	end
	local vehicle_speed = game.GET_ENTITY_SPEED(ambulance)
	if vehicle_speed and vehicle_speed > 1.0 then
		return malice.notify("Stop the ambulance completely before loading a patient.")
	end
	if game.IS_PED_IN_ANY_VEHICLE(target, false, false, false) then
		return malice.notify("Patient is already inside a vehicle.")
	end
	local seats = game.GET_VEHICLE_MODEL_NUMBER_OF_SEATS(game.GET_ENTITY_MODEL(ambulance))
	if not seats or seats < 2 then return malice.notify("This vehicle has no passenger seat available.") end
	local seat
	for candidate = 1, seats - 2 do
		if game.IS_VEHICLE_SEAT_FREE(ambulance, candidate) then seat = candidate break end
	end
	if not seat then return malice.notify("No rear passenger seat is free. Clear a seat before loading.") end
	patient_loading_busy = true
	patient_row:set("Assisting patient into ambulance...")
	malice.notify("Assisting patient into the ambulance. Keep the vehicle stopped and nearby.")
	malice.run(function()
		-- Use the game's vehicle-entry task rather than teleporting the patient into a seat.
		game.TASK_ENTER_VEHICLE(target, ambulance, 12000, seat, 1.0, 1)
		local loading_failure
		local loaded = malice.wait_until(function()
			if not on_duty or not alive(target) or not incident or incident.ped ~= target then
				loading_failure = "The duty shift or active patient changed."
				return true
			end
			if not ambulance or not malice.exists(ambulance) then
				loading_failure = "The EMS ambulance is no longer available."
				return true
			end
			if malice.where():distance(malice.where(ambulance)) > 12.0 then
				loading_failure = "Move back beside the ambulance to supervise loading."
				return true
			end
			local current_speed = game.GET_ENTITY_SPEED(ambulance)
			if current_speed and current_speed > 1.0 then
				loading_failure = "The ambulance started moving during patient loading."
				return true
			end
			return game.GET_PED_IN_VEHICLE_SEAT(ambulance, seat) == target
		end, 12)
		patient_loading_busy = false
		if loading_failure then
			patient_row:set("Patient loading cancelled | " .. loading_failure)
			return malice.notify("Patient loading cancelled: %s", loading_failure)
		end
		if not on_duty or not alive(target) or not incident or incident.ped ~= target then
			patient_row:set("Patient loading cancelled")
			return malice.notify("Patient loading cancelled: the incident or patient is no longer active.")
		end
		if not loaded or not ambulance or not malice.exists(ambulance)
			or game.GET_PED_IN_VEHICLE_SEAT(ambulance, seat) ~= target then
			patient_row:set("Assisted loading failed | reposition ambulance")
			return malice.notify("Patient could not enter the ambulance. Check the rear access and try again.")
		end
		incident.stage = "Transporting"
		announce_voice_stage("Transporting")
		set_status(4)
		if not nearest_hospital_route() then malice.notify("Register a hospital interior to enable automatic routing.") end
		patient_row:set("Patient loaded | Transporting")
		malice.send("malice-medical:patient_loaded", ("EMS-%02d"):format(unit_number), target, ambulance)
		malice.notify("Patient secured in ambulance. Drive to the hospital and complete the ED handoff.")
	end)
end

local function deploy_backup_medics()
	if not on_duty then return malice.notify("Go on duty first.") end
	for i = #crew, 1, -1 do
		if not alive(crew[i]) then table.remove(crew, i) end
	end
	if #crew >= 4 then return malice.notify("All four EMS crew slots are already assigned.") end
	local models = {"s_m_m_paramedic_01", "s_f_y_scrubs_01"}
	local target = incident and alive(incident.ped) and incident.ped or malice.me()
	local added = 0
	malice.run(function()
		for _, model in ipairs(models) do
			if #crew >= 4 then break end
			local ok, member = pcall(malice.spawn_person, model, malice.ahead(3 + #crew, malice.me()), malice.heading())
			if ok and member and alive(member) then
				crew[#crew + 1] = member
				added = added + 1
				game.TASK_GO_TO_ENTITY(member, target, -1, 2.0, 1.0)
			end
		end
		malice.notify(added > 0 and ("Backup medical team deployed: %d additional medic(s)."):format(added)
			or "Backup team could not be spawned. Check available ped models and plugin log.")
		if added > 0 then play_voice_clip("backup.wav") end
	end)
end

local function stage_crew_at_patient()
	if not on_duty then return malice.notify("Go on duty first.") end
	local target = incident and incident.ped
	if not alive(target) then return malice.notify("No active living patient to respond to.") end
	local sent = 0
	for _, member in ipairs(crew) do
		if alive(member) then
			sent = sent + 1
			malice.run(function()
				if game.IS_PED_IN_ANY_VEHICLE(member, false, false, false) then
					game.TASK_LEAVE_ANY_VEHICLE(member, 0, 0)
					malice.wait_until(function()
						return not alive(member) or not game.IS_PED_IN_ANY_VEHICLE(member, false, false, false)
					end, 8)
				end
				if not alive(member) or not alive(target) then return end
				game.TASK_GO_TO_ENTITY(member, target, -1, 1.5, 1.0)
				local arrived = malice.wait_until(function()
					return not alive(member) or not alive(target)
						or malice.where(member):distance(malice.where(target)) <= 2.0
				end, 25)
				if arrived and alive(member) and alive(target) then
					game.TASK_STAND_STILL(member, 15000)
				end
			end)
		end
	end
	if sent == 0 then
		return malice.notify("No active EMS crew. Deploy an ambulance first.")
	end
	malice.notify("EMS crew responding to the active patient. Field treatment remains under your control.")
end

local function locate_existing_gurney()
	-- Locate only an existing world object; do not call the unsafe async creator.
	local ok, found = pcall(function()
		local model = malice.model("prop_am_gurney_01a")
		if not model or model == 0 or not game.IS_MODEL_VALID(model) then
			return "MODEL_UNAVAILABLE"
		end
		local object = game.GET_CLOSEST_OBJECT_OF_TYPE(
			malice.where(), 80.0, model, false, false, false
		)
		if not object or object == 0 or not malice.exists(object)
			or not game.IS_ENTITY_AN_OBJECT(object) then
			return nil
		end
		return object
	end)
	if not ok then return malice.notify("Gurney scan failed safely. Check the plugin log.") end
	if found == "MODEL_UNAVAILABLE" then
		return malice.notify("This GTA build does not expose the hospital gurney model.")
	end
	if not found then
		return malice.notify("No existing hospital gurney found within 80 metres. Try inside a hospital.")
	end
	if gurney_mark then gurney_mark:remove() gurney_mark = nil end
	gurney_mark = malice.mark(found, {style = "objective", icon = "objective"})
	local distance_metres = malice.where(found):distance(malice.where())
	malice.notify("Existing hospital gurney located | %.0f m | GPS marker set. This does not spawn or move a stretcher.", distance_metres)
end

local function clear_gurney_marker()
	if gurney_mark then gurney_mark:remove() gurney_mark = nil end
end

local function remove_incident()
	if incident and incident.mark then incident.mark:remove() end
	incident = nil
	last_voice_stage = nil
	last_eta_voice_bucket = nil
end

local function radio_log(message)
	push_history(radio_history, message, 20)
	radio_history_index = 1
	if radio_log_row then radio_log_row:set("%s", message) end
	persist()
end

local function broadcast_radio(message)
	if not on_duty then return malice.notify("Go on duty first.") end
	if not radio_enabled then return malice.notify("Radio monitor is disabled.") end
	local channel = channels[channel_index]
	local unit = ("EMS-%02d"):format(unit_number)
	malice.send("malice-medical:radio", channel, unit, message)
	radio_log(("TX %s | %s"):format(channel, message))
	malice.notify("EMS radio [%s]: %s", channel, message)
	if tostring(message):find("Patient critical", 1, true) then
		play_voice_clip("critical.wav")
	end
end

set_status = function(index)
	status_index = math.max(1, math.min(#statuses, index))
	persist()
	malice.send("malice-medical:unit_status", ("EMS-%02d"):format(unit_number), roles[role_index], statuses[status_index], channels[channel_index])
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
	patient_loading_busy = false
	hospital_transfer_busy = false
	hospital_treatment_busy = false
	hospital_assessment_busy = false
	offer = nil
	set_status(6)
	remove_incident()
	remove_ambulance()
	clear_gurney_marker()
	if hospital_mark then hospital_mark:remove() hospital_mark = nil end
	hospital_destination = nil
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
	award_xp(10, "EMS shift started")
	status_index = 1
	record_dispatch(("SHIFT START | EMS-%02d | %s"):format(unit_number, roles[role_index]))
	set_status(1)
	persist()
	duty_row:set(true)
	malice.send("malice-medical:unit_status", ("EMS-%02d"):format(unit_number), roles[role_index], statuses[status_index], channels[channel_index])
	deploy_ambulance()
	malice.notify("EMS: %s %02d is on duty. Dispatch is available.", roles[role_index], unit_number)
end

local function request_call()
	if not on_duty then return malice.notify("Go on duty first.") end
	if incident or offer then return malice.notify("You already have an active dispatch.") end
	local nearby = injured_people(250)
	if #nearby == 0 then
		return malice.notify("Dispatch: no injured civilians detected nearby.")
	end
	table.sort(nearby, function(a, b)
		local ar, br = a.hp / a.max, b.hp / b.max
		if ar == br then return a.distance < b.distance end
		return ar < br
	end)
	local selected = nearby[1]
	local p, hp, max_hp = selected.ped, selected.hp, selected.max
	local ratio = hp / max_hp
	local priority = ratio <= 0.25 and "PRIORITY 1 - CRITICAL"
		or ratio <= 0.50 and "PRIORITY 2 - URGENT"
		or ratio <= 0.75 and "PRIORITY 3 - ROUTINE" or "PRIORITY 4 - LOW"
	local complaints = {"Traffic accident", "Fall injury", "Sick civilian", "Medical distress"}
	local candidates = {}
	for _, candidate in ipairs(nearby) do
		if #candidates >= 5 then break end
		local ratio = candidate.hp / candidate.max
		local candidate_priority = ratio <= 0.25 and "PRIORITY 1 - CRITICAL"
			or ratio <= 0.50 and "PRIORITY 2 - URGENT"
			or ratio <= 0.75 and "PRIORITY 3 - ROUTINE" or "PRIORITY 4 - LOW"
		candidates[#candidates + 1] = {ped = candidate.ped, hp = candidate.hp, max = candidate.max, priority = candidate_priority, complaint = complaints[math.random(#complaints)]}
	end
	local complaint = candidates[1].complaint
	offer = {ped = p, hp = hp, max = max_hp, priority = priority, complaint = complaint, candidates = candidates, selected = 1, expires = malice.now() + 35}
	malice.notify("Dispatch: %s | %s", complaint, priority)
	local street = malice.street(malice.where(p)) or "Unknown location"
	record_dispatch(("OFFER | %s | %s"):format(priority, street))
	malice.notify("DISPATCH OFFER: %s near %s. %d nearby calls. D-pad UP/DOWN selects; RIGHT accepts; LEFT declines.",
		priority, street, #candidates)
	malice.sound("good")
	play_voice_clip("incoming.wav")
end

local next_dispatch_at = 0
local function cycle_dispatch_offer(delta)
	if not offer or not offer.candidates or #offer.candidates < 2 then
		return malice.notify("No additional dispatch offers are available.")
	end
	for _ = 1, #offer.candidates do
		offer.selected = ((offer.selected - 1 + delta) % #offer.candidates) + 1
		local candidate = offer.candidates[offer.selected]
		if alive(candidate.ped) then
			offer.ped, offer.hp, offer.max, offer.priority = candidate.ped, candidate.hp, candidate.max, candidate.priority
			offer.complaint = candidate.complaint
			local street = malice.street(malice.where(candidate.ped)) or "Unknown location"
			return malice.notify("CALL %d/%d | %s | %s | %s", offer.selected, #offer.candidates, candidate.complaint, candidate.priority, street)
		end
	end
	offer = nil
	malice.notify("All offered dispatch patients are no longer available.")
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
		priority = o.priority,
		complaint = o.complaint or "Medical call",
		lost = 0,
		mark = malice.mark(o.ped, {style = "objective", icon = "npc_target"}),
	}
	career.calls = career.calls + 1
	record_dispatch(("ASSIGNED | %s | %s"):format(o.priority, malice.street(malice.where(o.ped)) or "Unknown location"))
	award_xp(20, "Dispatch assignment")
	set_status(2)
	announce_voice_stage("En route")
	last_eta_voice_bucket = nil
	persist()
	malice.send("malice-medical:dispatch", ("EMS-%02d"):format(unit_number), incident.ped, incident.priority)
	broadcast_radio(("Dispatch assigned: %s | %s. Proceed to patient."):format(incident.complaint, incident.priority))
	malice.notify("Dispatch: %s %02d assigned. %s. Proceed to the patient.", roles[role_index], unit_number, incident.priority)
end

local function examine_patient(target_override)
	if not on_duty then return malice.notify("Go on duty first.") end
	local target = target_override or (incident and incident.ped)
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
	local injury = ratio <= 0.25 and "Major trauma suspected"
		or ratio <= 0.50 and "Significant injury suspected"
		or ratio <= 0.75 and "Minor injury suspected" or "Stable / monitor"
	local previous = patient_records[target] or {}
	local bleeding = previous.bleeding == false and false or ratio <= 0.35
	if previous.bleeding == false then bleeding = false end
	last_exam = ("%s | %s | %s | HP %d/%d"):format(
		condition, injury, bleeding and "BLEEDING RISK" or "No active bleed indicator", hp, max_hp)
	if incident and incident.ped == target then
		last_exam = (incident.complaint or "Medical call") .. " | " .. last_exam
	end
	if not patient_records[target] then career.patients = career.patients + 1 end
	patient_records[target] = {
		health = hp, maximum = max_hp, condition = condition,
		injury = injury,
		bleeding = previous.bleeding == true or bleeding,
		bleeding_checked = malice.now(),
		bleed_next_tick = previous.bleed_next_tick or (bleeding and malice.now() + 8 or nil),
		last_treatment = previous.last_treatment,
		examined_at = malice.now(),
	}
	career.examinations = career.examinations + 1
	persist()
	exam_row:set(last_exam)
	malice.notify("Triage: %s. %s. %s. Health %d/%d.", condition, injury,
		bleeding and "Bleeding risk identified" or "No bleeding indicator", hp, max_hp)
	if incident and incident.ped == target then
		incident.stage = "On scene"
		announce_voice_stage("On scene")
		set_status(3)
	end
end

local function record_field_assessment(target)
	if not on_duty then return malice.notify("Go on duty first.") end
	if not alive(target) then return malice.notify("No living patient available for a primary survey.") end
	if distance(target) > 8.0 then return malice.notify("Move within 8 metres of the patient.") end
	local hp, max_hp = health_of(target)
	if not hp then return malice.notify("Patient health indicator is unavailable.") end
	local ratio = hp / max_hp
	local responsiveness = (game.IS_PED_FATALLY_INJURED(target) or game.IS_PED_DEAD_OR_DYING(target, false)) and "UNRESPONSIVE" or "RESPONSIVE"
	local circulation = ratio <= 0.25 and "SEVERELY COMPROMISED" or ratio <= 0.50 and "COMPROMISED" or "NO GAMEPLAY RED FLAG"
	local breathing = responsiveness == "UNRESPONSIVE" and "NOT ASSESSABLE" or "NOT EXPOSED BY SDK"
	local record = patient_records[target] or {}
	last_examined_patient = target
	local bleeding = record.bleeding == true or (record.bleeding ~= false and ratio <= 0.35)
	local condition = ratio <= 0.25 and "CRITICAL" or ratio <= 0.50 and "SERIOUS" or ratio <= 0.75 and "MODERATE" or "MINOR"
	local injury = ratio <= 0.25 and "Major trauma suspected" or ratio <= 0.50 and "Significant injury suspected" or ratio <= 0.75 and "Minor injury suspected" or "Stable / monitor"
	local survey = {at = malice.now(), health = hp, maximum = max_hp, ratio = ratio,
		condition = condition, responsiveness = responsiveness, circulation = circulation, breathing = breathing,
		bleeding = bleeding and "SIMULATED BLEEDING" or "NO BLEED FLAG"}
	if not patient_records[target] then career.patients = career.patients + 1 end
	record.health, record.maximum, record.condition, record.injury = hp, max_hp, condition, injury
	record.bleeding = bleeding
	record.bleeding_checked = malice.now()
	record.bleed_next_tick = record.bleed_next_tick or (bleeding and malice.now() + 8 or nil)
	record.field_assessments = record.field_assessments or {}
	table.insert(record.field_assessments, 1, survey)
	while #record.field_assessments > 10 do table.remove(record.field_assessments) end
	record.last_field_assessment = survey
	patient_records[target] = record
	career.examinations = career.examinations + 1
	last_exam = ("PRIMARY SURVEY | %s | %s | HP %d/%d"):format(survey.condition, responsiveness, hp, max_hp)
	if exam_row then exam_row:set(last_exam) end
	if incident and incident.ped == target then incident.stage = "On scene"; announce_voice_stage("On scene"); set_status(3) end
	persist()
	malice.notify("PRIMARY SURVEY | %s | %s | Circulation: %s | %s | HP %d/%d. Breathing/pulse/BP/SpO2 are not exposed as real vitals by this SDK.", survey.condition, responsiveness, circulation, survey.bleeding, hp, max_hp)
end
local function examine_patient()
	if not on_duty then return malice.notify("Go on duty first.") end
	local target = incident and incident.ped
	if not alive(target) then
		local nearby = injured_people(8)
		target = nearby[1] and nearby[1].ped
	end
	if not alive(target) then return malice.notify("No patient close enough to examine.") end
	record_field_assessment(target)
end
local function secondary_survey()
  if not on_duty then return malice.notify("Go on duty first.") end
  local target = incident and incident.ped or last_examined_patient
  if not alive(target) or distance(target) > 8 then return malice.notify("Move within 8 metres of the patient.") end
  local record = patient_records[target]
  if not record or not record.last_field_assessment then return malice.notify("Complete a primary survey first.") end
  local hp, max_hp = health_of(target)
  if not hp then return malice.notify("Patient health unavailable.") end
  local primary = record.last_field_assessment
  local snapshot = {at = malice.now(), health = hp, maximum = max_hp,
    change = hp - primary.health, condition = primary.condition,
    bleeding = record.bleeding == true, injury = record.injury or "Unclassified"}
  record.secondary_surveys = record.secondary_surveys or {}
  table.insert(record.secondary_surveys, 1, snapshot)
  while #record.secondary_surveys > 10 do table.remove(record.secondary_surveys) end
  record.last_secondary_survey = snapshot
  malice.notify("SECONDARY SURVEY | %s | HP %d/%d | Change %+d | %s", snapshot.injury, hp, max_hp, snapshot.change, snapshot.bleeding and "BLEED FLAG" or "NO BLEED FLAG")
end
local function show_field_assessment(delta)
	local target = incident and incident.ped or last_examined_patient
	if not alive(target) then return malice.notify("No active patient chart.") end
	local record = patient_records[target] or {}
	local history = record.field_assessments or {}
	if #history == 0 then return malice.notify("No primary-survey snapshots recorded.") end
	local index = math.max(1, math.min(#history, (record.field_assessment_index or 1) + delta))
	record.field_assessment_index = index
	patient_records[target] = record
	local item = history[index]
	malice.notify("FIELD CHART %d/%d | %s | %s | %s | HP %d/%d | %.0f%%", index, #history, item.condition, item.responsiveness, item.bleeding, item.health, item.maximum, item.ratio * 100)
end

local function examine_self()
	local player = malice.me()
	local hp, max_hp = health_of(player)
	if not hp then return malice.notify("Your health data is unavailable.") end
	local ratio = hp / max_hp
	local condition = ratio <= 0.25 and "CRITICAL"
		or ratio <= 0.50 and "SERIOUS"
		or ratio <= 0.75 and "MODERATE" or "STABLE"
	last_exam = ("SELF | %s | Health %d/%d"):format(condition, hp, max_hp)
	exam_row:set(last_exam)
	malice.notify("Self-check: %s. Health %d of %d.", condition, hp, max_hp)
end

-- ---- patient care: timed field treatment and CPR ----
local function nearest_care_target()
	if incident and valid_person(incident.ped) and distance(incident.ped) <= 8 then
		return incident.ped
	end
	local nearest, nearest_distance
	for _, p in ipairs(malice.people(8)) do
		if valid_person(p) then
			local d = distance(p)
			if not nearest_distance or d < nearest_distance then
				nearest, nearest_distance = p, d
			end
		end
	end
	return nearest
end

local function begin_patient_care(kind, target_override)
	if not on_duty then return malice.notify("Go on duty first.") end
	if care_busy then return malice.notify("A patient-care procedure is already in progress.") end
	if kind == "CPR" and not certified(2) then return malice.notify("Resuscitation certification required. Earn 100 XP and enroll in Career.") end
	if kind == "CPR" and career.cpr_kits <= 0 then return malice.notify("No CPR kits left. Restock at a hospital handoff.") end
	if kind ~= "CPR" and career.trauma_kits <= 0 then return malice.notify("No trauma kits left. Restock at a hospital handoff.") end
	local target = target_override or nearest_care_target()
	if not target then return malice.notify("No patient close enough for treatment.") end
	if distance(target) > 3.0 then return malice.notify("Move within 3 metres of the patient.") end

	if kind == "Simulated injection" then
		local hp, max_hp = health_of(target)
		if not hp or hp / max_hp <= 0.5 then return malice.notify("Emergency patient: stabilize and arrange transport instead.") end
	end
	local fatal = game.IS_ENTITY_DEAD(target) or game.IS_PED_FATALLY_INJURED(target)
		or game.IS_PED_DEAD_OR_DYING(target, false)
	if kind == "CPR" and not fatal then
		return malice.notify("CPR is only available for an unresponsive / critically downed patient.")
	end
	if kind ~= "CPR" and fatal then
		return malice.notify("Patient is unresponsive. Start CPR instead.")
	end

	local record = patient_records[target] or {}
	if kind ~= "CPR" and record.last_treatment and malice.now() - record.last_treatment < 20 then
		return malice.notify("Further treatment is not available yet. Continue monitoring the patient.")
	end
	care_busy = true
	care_row:set(("%s in progress"):format(kind))
	local start = malice.where()
	local duration = kind == "CPR" and 12 or 6
	malice.notify("%s started. Stay beside the patient.", kind)
	malice.run(function()
		for elapsed = 1, duration do
			care_row:set(("%s: %d/%d sec"):format(kind, elapsed - 1, duration))
			malice.wait(1)
			if not on_duty or not valid_person(target) or distance(target) > 4.0
				or malice.where():distance(start) > 1.8 then
					care_busy = false
					care_row:set(("%s cancelled"):format(kind))
					return malice.notify("%s cancelled: keep the patient close and remain in position.", kind)
				end
			if kind == "CPR" and alive(target) and not game.IS_PED_FATALLY_INJURED(target) then
				care_busy = false
				care_row:set("CPR stopped")
				return malice.notify("CPR stopped: the patient is no longer in cardiac arrest.")
			end
		end

		if kind == "CPR" then
			-- These are documented SDK natives. CPR animation is intentionally not faked:
			-- TASK_PLAY_ANIM is not exposed by this SDK's generated task library.
			game.REVIVE_INJURED_PED(target)
			game.SET_ENTITY_HEALTH(target, math.max(25, math.floor(game.GET_ENTITY_MAX_HEALTH(target, false) * 0.30)), malice.me(), false, false)
			if alive(target) then
				career.cpr_kits = math.max(0, career.cpr_kits - 1)
				award_xp(30, "Successful resuscitation")
				if not patient_records[target] then career.patients = career.patients + 1 end
				record = patient_records[target] or {}
				record.last_treatment = malice.now()
				record.condition = "RESUSCITATED"
				record.bleeding = false
				record.bleed_next_tick = nil
				record.injury = "Resuscitated; monitor closely"
				patient_records[target] = record
				persist()
				malice.notify("CPR successful: patient revived. Continue monitoring and arrange transport.")
			else
				malice.notify("CPR attempt completed, but the game did not revive this patient.")
			end
		else
			local hp, max_hp = health_of(target)
			if not hp then
				malice.notify("Treatment stopped: patient vitals are unavailable.")
			else
				local restored = math.min(max_hp, hp + math.max(15, math.floor(max_hp * 0.20)))
				game.SET_ENTITY_HEALTH(target, restored, malice.me(), false, false)
				local actual_hp = health_of(target)
				if actual_hp and actual_hp > hp then
					career.trauma_kits = math.max(0, career.trauma_kits - 1)
					award_xp(15, "Successful field treatment")
					if not patient_records[target] then career.patients = career.patients + 1 end
					record = patient_records[target] or {}
					record.last_treatment = malice.now()
					record.condition = "TREATED"
					record.bleeding = false
					record.injury = "Bleeding controlled; reassessment required"
					patient_records[target] = record
					persist()
					malice.notify("Field treatment complete. Patient health: %d / %d. Reassess before transport.", actual_hp, max_hp)
				else
					malice.notify("Treatment could not change patient health. Reassess and try again.")
				end
			end
		end
		care_busy = false
		care_row:set(("%s complete"):format(kind))
	end)
end

local function resupply_equipment()
	if not on_duty then return malice.notify("Go on duty first.") end
	local id = current_interior_id()
	if id <= 0 or not hospital_seen[id] then return malice.notify("Equipment resupply requires a registered hospital interior.") end
	if care_busy or hospital_transfer_busy or hospital_treatment_busy or hospital_assessment_busy then return malice.notify("Finish the current patient procedure before resupplying.") end
	local trauma_max, cpr_max = supply_capacity()
	local before_trauma, before_cpr = career.trauma_kits, career.cpr_kits
	career.trauma_kits, career.cpr_kits = trauma_max, cpr_max
	persist()
	malice.notify("EMS loadout replenished | Trauma %d/%d | CPR %d/%d | Rank %s", career.trauma_kits, trauma_max, career.cpr_kits, cpr_max, career_rank().name)
end

current_interior_id = function()
	local id = game.GET_INTERIOR_FROM_ENTITY(malice.me())
	return math.tointeger(id) or 0
end

local function update_hospital_sites_row()
	if hospital_sites_row then
		hospital_sites_row:set(("Registered hospital interiors: %d"):format(#hospital_interiors))
	end
end

local function register_current_hospital_interior()
	if not on_duty then return malice.notify("Go on duty first.") end
	local id = current_interior_id()
	if id <= 0 then
		return malice.notify("You are not inside a loaded interior. Enter the hospital interior, then register it.")
	end
	local pos = malice.where()
	hospital_sites[tostring(id)] = {x = pos.x, y = pos.y, z = pos.z}
	if hospital_seen[id] then
		persist()
		return malice.notify("Hospital route location updated for interior ID %d.", id)
	end
	hospital_seen[id] = true
	hospital_interiors[#hospital_interiors + 1] = id
	table.sort(hospital_interiors)
	persist()
	update_hospital_sites_row()
	malice.notify("Hospital interior registered: ID %d. Only register a confirmed hospital interior.", id)
end

local function unregister_current_hospital_interior()
	local id = current_interior_id()
	if id <= 0 or not hospital_seen[id] then
		return malice.notify("Current interior is not in the hospital registry.")
	end
	hospital_seen[id] = nil
	hospital_sites[tostring(id)] = nil
	for i, registered in ipairs(hospital_interiors) do
		if registered == id then table.remove(hospital_interiors, i) break end
	end
	persist()
	update_hospital_sites_row()
	malice.notify("Hospital interior ID %d removed from the registry.", id)
end

nearest_hospital_route = function()
	if not incident or incident.stage ~= "Transporting" then return false end
	local origin = malice.where()
	local best, best_distance
	for _, id in ipairs(hospital_interiors) do
		local site = hospital_sites[tostring(id)]
		if type(site) == "table" and type(site.x) == "number" and type(site.y) == "number" and type(site.z) == "number" then
			local pos = vec(site.x, site.y, site.z)
			local d = origin:distance(pos)
			if not best_distance or d < best_distance then best, best_distance = pos, d end
		end
	end
	if not best then return false end
	hospital_destination = best
	if hospital_mark then hospital_mark:remove() end
	hospital_mark = malice.mark(best, {style = "objective", icon = "objective"})
	malice.notify("Dispatch: nearest registered hospital marked (%.0f m).", best_distance)
	return true
end

local function cycle_siren()
	if not ambulance or not malice.exists(ambulance) then return malice.notify("Deploy an ambulance first.") end
	local mode = (siren_mode + 1) % 3
	local ok = pcall(function()
		game.SET_VEHICLE_SIREN(ambulance, mode ~= 0)
		game.SET_VEHICLE_HAS_MUTED_SIRENS(ambulance, mode ~= 2)
	end)
	if not ok then return malice.notify("Ambulance siren control unavailable.") end
	siren_mode = mode
	malice.notify("Ambulance: %s", ({"OFF", "LIGHTS ONLY", "LIGHTS + SIREN"})[mode + 1])
end

local function set_hospital_destination()
	if not incident or incident.stage ~= "Transporting" then
		return malice.notify("Load an active patient before setting the hospital route.")
	end
	if not game.IS_WAYPOINT_ACTIVE() then
		return malice.notify("Set a GPS waypoint on your chosen hospital first.")
	end
	local destination = game._GET_WAYPOINT_COORDS()
	if not destination then return malice.notify("GPS waypoint coordinates are unavailable.") end
	hospital_destination = destination
	if hospital_mark then hospital_mark:remove() end
	hospital_mark = malice.mark(destination, {style = "objective", icon = "objective"})
	malice.notify("Hospital route set from your GPS waypoint. Drive there with the patient.")
end

local function update_hospital_history_row(patient)
	if not hospital_history_row then return end
	local record = patient and patient_records[patient]
	local events = record and record.hospital_events
	local count = events and #events or 0
	if count == 0 then
		hospital_history_index = 0
		hospital_history_row:set("No hospital events recorded for selected patient")
		return
	end
	hospital_history_index = math.max(1, math.min(count, hospital_history_index))
	local event = events[hospital_history_index]
	local elapsed = event.at and math.max(0, malice.now() - event.at) or 0
	hospital_history_row:set(("Chart %d/%d | %s | %s | %.0fs ago"):format(
		hospital_history_index, count, event.event, event.detail or "", elapsed))
end

local function move_hospital_history(direction)
	local record = hospital_patient and patient_records[hospital_patient]
	local events = record and record.hospital_events
	if not events or #events == 0 then return malice.notify("No chart history is available for this patient.") end
	hospital_history_index = math.max(1, math.min(#events, hospital_history_index + direction))
	update_hospital_history_row(hospital_patient)
end

local function record_hospital_event(patient, event, detail)
	if not patient then return end
	local record = patient_records[patient] or {}
	record.hospital_events = record.hospital_events or {}
	local events = record.hospital_events
	events[#events + 1] = {at = malice.now(), event = event, detail = detail or ""}
	while #events > 10 do
		table.remove(events, 1)
		hospital_history_index = math.max(1, hospital_history_index - 1)
	end
	patient_records[patient] = record
	if hospital_patient == patient then
		hospital_history_index = #events
		update_hospital_history_row(patient)
	end
end

local function update_hospital_beds_row()
	local occupied = 0
	for index, patient in ipairs(hospital_beds) do
		if patient and alive(patient) then
			occupied = occupied + 1
			local hp, max_hp = health_of(patient)
			local record = patient_records[patient] or {}
			local tier = record.ed_condition or record.condition or "UNASSESSED"
			local acuity = record.admission_acuity or "NOT TRIAGED"
			local score = record.admission_triage_score
			local stage = record.hospital_stage or "ADMITTED"
			if hospital_bed_rows[index] then
				hospital_bed_rows[index]:set(("OCCUPIED | %s | %s | TRIAGE %s%s | %s"):format(
					stage, tier, acuity, score and (" (" .. score .. ")") or "",
					hp and ("%d/%d HP"):format(hp, max_hp) or "Vitals unavailable"))
			end
		else
			if hospital_bed_rows[index] then hospital_bed_rows[index]:set("EMPTY") end
		end
	end
	if hospital_beds_row then
		hospital_beds_row:set(("ED beds: %d/3 occupied | Active patient bed: %s"):format(
			occupied, hospital_patient_bed and tostring(hospital_patient_bed) or "none"))
	end
end

local function allocate_hospital_bed(patient)
	for index, occupant in ipairs(hospital_beds) do
		if occupant == patient then return index end
	end
	for index = 1, #hospital_beds do
		if not hospital_beds[index] then
			hospital_beds[index] = patient
			return index
		end
	end
	return nil
end

local function select_hospital_patient(index)
	local patient = hospital_beds[index]
	if not patient or not alive(patient) then return malice.notify("ED bed %d is empty or unavailable.", index) end
	if hospital_transfer_busy or hospital_treatment_busy or hospital_assessment_busy then
		return malice.notify("Finish the current patient procedure before switching ED patients.")
	end
	hospital_patient = patient
	hospital_patient_bed = index
	local record = patient_records[patient] or {}
	hospital_history_index = record.hospital_events and #record.hospital_events or 0
	update_hospital_history_row(patient)
	local hp, max_hp = health_of(patient)
	if hospital_patient_row then
		hospital_patient_row:set(("Bed %d | %s | %s"):format(index, record.hospital_stage or "ADMITTED", hp and ("%d/%d HP"):format(hp, max_hp) or "Vitals unavailable"))
	end
	update_hospital_beds_row()
	malice.notify("Selected ED bed %d. Patient-care actions now target this patient.", index)
end

local function release_hospital_bed(patient)
	for index, occupant in ipairs(hospital_beds) do
		if occupant == patient then hospital_beds[index] = false end
	end
	if hospital_patient == patient then
		hospital_patient, hospital_patient_bed = nil, nil
		for index, occupant in ipairs(hospital_beds) do
			if occupant and alive(occupant) then hospital_patient, hospital_patient_bed = occupant, index break end
		end
		if hospital_patient_row then
			if hospital_patient then hospital_patient_row:set(("Bed %d selected | %s"):format(hospital_patient_bed, (patient_records[hospital_patient] or {}).hospital_stage or "ADMITTED"))
			else hospital_patient_row:set("No admitted patient") end
		end
		update_hospital_history_row(hospital_patient)
	end
	update_hospital_beds_row()
end

local function reconcile_hospital_beds()
	local changed = false
	for index, occupant in ipairs(hospital_beds) do
		if occupant and not alive(occupant) then
			hospital_beds[index] = false
			if hospital_patient == occupant then
				hospital_patient, hospital_patient_bed = nil, nil
				if hospital_patient_row then hospital_patient_row:set("Selected patient unavailable") end
			end
			changed = true
		end
	end
	if hospital_patient then
		local assigned = hospital_patient_bed and hospital_beds[hospital_patient_bed] == hospital_patient
		if not assigned then
			hospital_patient_bed = nil
			for index, occupant in ipairs(hospital_beds) do
				if occupant == hospital_patient then hospital_patient_bed = index break end
			end
		end
	end
	if not hospital_patient then
		for index, occupant in ipairs(hospital_beds) do
			if occupant and alive(occupant) then
				hospital_patient, hospital_patient_bed = occupant, index
				if hospital_patient_row then hospital_patient_row:set(("Bed %d selected | %s"):format(index, (patient_records[occupant] or {}).hospital_stage or "ADMITTED")) end
				update_hospital_history_row(occupant)
				changed = true
				break
			end
		end
	end
	if changed then update_hospital_beds_row() end
end

local function complete_hospital_handoff()
	if not on_duty then return malice.notify("Go on duty first.") end
	if hospital_transfer_busy then return malice.notify("Patient transfer is already in progress.") end
	if not incident or incident.stage ~= "Transporting" or not alive(incident.ped) then
		return malice.notify("No living patient is ready for hospital handoff.")
	end
	if not ambulance or not malice.exists(ambulance) then
		return malice.notify("Your EMS ambulance is not available.")
	end
	if not hospital_destination then
		return malice.notify("Set the hospital GPS waypoint first.")
	end
	if malice.where():distance(hospital_destination) > 30 then
		return malice.notify("Hospital waypoint not reached. Get within 30 metres.")
	end
	local interior_id = current_interior_id()
	if interior_id <= 0 or not hospital_seen[interior_id] then
		return malice.notify("Hospital not verified: enter a registered hospital interior before handoff.")
	end
	local patient = incident.ped
	local using_stretcher = stretcher_patient == patient and stretcher_loaded_in_ambulance
		and stretcher and malice.exists(stretcher)
	if using_stretcher then
		if not game.IS_ENTITY_ATTACHED_TO_ENTITY(stretcher, ambulance)
			or not game.IS_ENTITY_ATTACHED_TO_ENTITY(patient, stretcher) then
			return malice.notify("The patient and stretcher must remain secured inside the ambulance.")
		end
	elseif not game.IS_PED_IN_ANY_VEHICLE(patient, false, false, false)
		or game.GET_VEHICLE_PED_IS_USING(patient, false) ~= ambulance then
		return malice.notify("The assigned patient must still be inside your EMS ambulance.")
	end
	if distance(patient) > 12.0 then
		return malice.notify("Park near the hospital entrance before starting patient transfer.")
	end
	local vehicle_speed = game.GET_ENTITY_SPEED(ambulance)
	if vehicle_speed and vehicle_speed > 1.0 then
		return malice.notify("Stop the ambulance completely before unloading the patient.")
	end
	if malice.where():distance(malice.where(ambulance)) > 12.0 then
		return malice.notify("Move beside the ambulance to supervise hospital unloading.")
	end
	local bed_index = allocate_hospital_bed(patient)
	if not bed_index then return malice.notify("Emergency department is full. Discharge a patient before accepting another admission.") end
	hospital_transfer_busy = true
	patient_row:set(("Hospital transfer in progress | ED bed %d reserved"):format(bed_index))
	malice.notify(using_stretcher and "Hospital stretcher handoff started." or "Hospital transfer started. Waiting for patient to exit the ambulance safely.")
	malice.run(function()
		local transferred = false
		local failure_reason = "Patient did not exit the ambulance within 12 seconds."
		if using_stretcher then
			game.DETACH_ENTITY(stretcher, false, true)
			if game.IS_ENTITY_ATTACHED_TO_ENTITY(stretcher, ambulance) then
				failure_reason = "Stretcher could not be safely unloaded from the ambulance."
			else
				stretcher_loaded_in_ambulance = false
				local stretcher_drop = game.GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(ambulance, vec(0, -3.0, 0))
				game.SET_ENTITY_COORDS(stretcher, stretcher_drop, false, false, false, false, 0.0)
				pcall(game.PLACE_OBJECT_ON_GROUND_PROPERLY, stretcher, false, false)
				local patient_drop = game.GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(stretcher, vec(0, 0, 0.78))
				game.DETACH_ENTITY(patient, false, true)
				game.SET_ENTITY_COLLISION(patient, true, true, false)
				game.SET_ENTITY_COORDS(patient, patient_drop, false, false, false, false, 0.0)
				local patient_attached = game.IS_ENTITY_ATTACHED_TO_ENTITY(patient, stretcher)
				transferred = not patient_attached and not game.IS_PED_IN_ANY_VEHICLE(patient, false, false, false)
				if transferred then stretcher_patient = nil
				elseif not patient_attached then stretcher_patient = nil end
				if not transferred then failure_reason = "Patient could not be safely detached from the stretcher." end
			end
		else
			game.TASK_LEAVE_VEHICLE(patient, ambulance, 0, 0, 0)
			for elapsed = 1, 12 do
				malice.wait(1)
				if not on_duty or not alive(patient) or incident == nil or incident.ped ~= patient then
					failure_reason = "Transfer cancelled because the duty shift or active patient changed."
					break
				end
				if not ambulance or not malice.exists(ambulance) then
					failure_reason = "Transfer cancelled because the EMS ambulance is no longer available."
					break
				end
				if malice.where():distance(malice.where(ambulance)) > 12.0 then
					failure_reason = "Transfer paused because the EMS supervisor moved away from the ambulance."
					break
				end
				local current_speed = game.GET_ENTITY_SPEED(ambulance)
				if current_speed and current_speed > 1.0 then
					failure_reason = "Transfer cancelled because the ambulance started moving."
					break
				end
				if not game.IS_PED_IN_ANY_VEHICLE(patient, false, false, false)
					and distance(patient) <= 12.0 then
					transferred = true
					break
				end
			end
		end
		if not transferred then
			release_hospital_bed(patient)
			hospital_transfer_busy = false
			patient_row:set("Patient transfer failed | " .. failure_reason)
			return malice.notify("Hospital transfer failed: %s Reposition and retry.", failure_reason)
		end
		local record = patient_records[patient] or {}
		record.condition = "HANDOFF COMPLETE"
		record.bleeding = false
		record.bleed_next_tick = nil
		record.handed_off_at = malice.now()
		record.hospital_stage = "ADMITTED"
		record.hospital_treatment_complete = false
		local admitted_hp, admitted_max = health_of(patient)
		local admitted_ratio = admitted_hp and admitted_max and admitted_hp / admitted_max or 1
		local priority_rank = incident and incident.priority and tonumber(incident.priority:match("PRIORITY (%d)")) or 4
		local priority_bonus = ({[1] = 30, [2] = 20, [3] = 10, [4] = 0})[priority_rank] or 0
		record.admission_triage_score = math.min(100, math.max(0, math.floor((1 - admitted_ratio) * 70 + priority_bonus + 0.5)))
		record.admission_acuity = record.admission_triage_score >= 75 and "CRITICAL"
			or record.admission_triage_score >= 55 and "URGENT"
			or record.admission_triage_score >= 30 and "ROUTINE" or "LOW"
		record.admission_triaged_at = malice.now()
		record.ed_condition = record.admission_acuity
		patient_records[patient] = record
		record_hospital_event(patient, "ADMITTED", ("ED bed %d"):format(bed_index))
		hospital_patient = patient
		hospital_patient_bed = bed_index
		update_hospital_history_row(patient)
		update_hospital_beds_row()
		if hospital_patient_row then hospital_patient_row:set(("Bed %d | ADMITTED | Awaiting treatment"):format(bed_index)) end
		career.handoffs = career.handoffs + 1
		career.admissions = career.admissions + 1
		record_dispatch(("HOSPITAL ADMISSION | ED BED %d"):format(bed_index))
		award_xp(20, "Confirmed hospital admission")
		local trauma_max, cpr_max = supply_capacity()
		career.trauma_kits = math.min(trauma_max, career.trauma_kits + 2)
		career.cpr_kits = math.min(cpr_max, career.cpr_kits + 1)
		persist()
		if using_stretcher then remove_stretcher() end
		remove_incident()
		if hospital_mark then hospital_mark:remove() hospital_mark = nil end
		hospital_destination = nil
		set_status(5)
		announce_voice_stage("At hospital")
		patient_row:set("Hospital admission in progress")
		if hospital_patient_row then hospital_patient_row:set("Admitted | Awaiting hospital treatment") end
		malice.send("malice-medical:handoff", ("EMS-%02d"):format(unit_number), patient, "admitted")
		hospital_transfer_busy = false
		malice.notify("Patient transfer confirmed. Hospital admission recorded. Complete treatment before discharge.")
	end)
end

local function begin_hospital_treatment()
	if not on_duty then return malice.notify("Go on duty first.") end
	if hospital_treatment_busy then return malice.notify("Hospital treatment is already in progress.") end
	local patient = hospital_patient
	if not alive(patient) then return malice.notify("There is no living admitted patient.") end
	if not certified(4) then return malice.notify("Hospital care certification required. Enroll in Career at 700 XP.") end
	if hospital_treatment_index == 1 and not certified(3) then return malice.notify("Advanced trauma certification required. Enroll in Career at 300 XP.") end
	local pathway = hospital_treatment_options[hospital_treatment_index]
	local kit_cost = hospital_treatment_index == 1 and 2 or 1
	local heal_fraction = hospital_treatment_index == 1 and 0.60 or 0.35
	local duration = hospital_treatment_index == 1 and 12 or 8
	if career.trauma_kits < kit_cost then
		return malice.notify("%s requires %d trauma kit(s). Available: %d.", pathway, kit_cost, career.trauma_kits)
	end
	local interior_id = current_interior_id()
	if interior_id <= 0 or not hospital_seen[interior_id] then
		return malice.notify("Hospital treatment is only available inside a registered hospital interior.")
	end
	if distance(patient) > 12.0 then return malice.notify("Bring the admitted patient within 12 metres.") end
	local record = patient_records[patient] or {}
	if record.hospital_treatment_complete then return malice.notify("Hospital treatment is already complete. Discharge is available.") end
	hospital_treatment_busy = true
	if hospital_patient_row then hospital_patient_row:set(("%s in progress | %d sec"):format(pathway, duration)) end
	local start = malice.where()
	malice.notify("%s started. Remain with the patient.", pathway)
	malice.run(function()
		for elapsed = 1, duration do
			malice.wait(1)
			if not on_duty or not alive(patient) or hospital_patient ~= patient or distance(patient) > 14.0
				or malice.where():distance(start) > 2.0 then
				hospital_treatment_busy = false
				if hospital_patient_row then hospital_patient_row:set("Hospital treatment cancelled") end
				return malice.notify("Hospital treatment cancelled: stay near the admitted patient.")
			end
		end
		local hp, max_hp = health_of(patient)
		if not hp then
			hospital_treatment_busy = false
			return malice.notify("Hospital treatment failed: patient health unavailable.")
		end
		local restored = math.min(max_hp, hp + math.max(20, math.floor(max_hp * heal_fraction)))
		game.SET_ENTITY_HEALTH(patient, restored, malice.me(), false, false)
		local actual = health_of(patient)
		if actual and actual > hp then
			career.trauma_kits = math.max(0, career.trauma_kits - kit_cost)
			record = patient_records[patient] or {}
			record.condition = "HOSPITAL TREATED"
			record.hospital_stage = "READY FOR DISCHARGE"
			record.hospital_treatment_complete = true
			record.hospital_treatment_pathway = pathway
			record.discharge_assessment_complete = false
			record.bleeding = false
			record.bleed_next_tick = nil
			record.injury = "Hospital treatment completed; discharge assessment required"
			record.last_hospital_treatment = malice.now()
			patient_records[patient] = record
			record_hospital_event(patient, "TREATMENT COMPLETE", ("%s | %d/%d HP | %d kit(s)"):format(pathway, actual, max_hp, kit_cost))
			persist()
			update_hospital_beds_row()
			if hospital_patient_row then hospital_patient_row:set(("Treated (%s) | HP %d/%d"):format(pathway, actual, max_hp)) end
			malice.notify("%s complete. Patient health %d/%d. Used %d trauma kit(s); discharge assessment is now available.", pathway, actual, max_hp, kit_cost)
		else
			if hospital_patient_row then hospital_patient_row:set("Treatment applied no health change") end
			malice.notify("Hospital treatment could not change patient health.")
		end
		hospital_treatment_busy = false
	end)
end

-- Discharge requires a separate reassessment after hospital treatment.
local function begin_discharge_assessment()
	if not on_duty then return malice.notify("Go on duty first.") end
	if hospital_assessment_busy then return malice.notify("A discharge assessment is already in progress.") end
	if hospital_treatment_busy then return malice.notify("Wait for hospital treatment to finish first.") end
	local patient = hospital_patient
	if not alive(patient) then return malice.notify("There is no living admitted patient to assess.") end
	local interior_id = current_interior_id()
	if interior_id <= 0 or not hospital_seen[interior_id] then
		return malice.notify("Discharge assessment requires a registered hospital interior.")
	end
	if distance(patient) > 12.0 then return malice.notify("Bring the admitted patient within 12 metres.") end
	local record = patient_records[patient] or {}
	if not record.hospital_treatment_complete then return malice.notify("Complete hospital treatment before discharge assessment.") end
	if record.discharge_assessment_complete then return malice.notify("Discharge assessment is already complete.") end
	hospital_assessment_busy = true
	if hospital_patient_row then hospital_patient_row:set("Discharge assessment in progress | 8 sec") end
	local start = malice.where()
	malice.notify("Discharge assessment started. Remain with the patient.")
	malice.run(function()
		for elapsed = 1, 8 do
			malice.wait(1)
			if not on_duty or not alive(patient) or hospital_patient ~= patient
				or distance(patient) > 14.0 or malice.where():distance(start) > 2.0 then
				hospital_assessment_busy = false
				if hospital_patient_row then hospital_patient_row:set("Discharge assessment cancelled") end
				return malice.notify("Discharge assessment cancelled: stay with the admitted patient while on duty.")
			end
		end
		local hp, max_hp = health_of(patient)
		if not hp or not max_hp then
			hospital_assessment_busy = false
			return malice.notify("Assessment failed: patient vitals are unavailable.")
		end
		local ratio = hp / max_hp
		if ratio < 0.60 then
			record.discharge_assessment_complete = false
			record.discharge_assessment_at = malice.now()
			record.discharge_assessment_result = "NOT CLEARED"
			patient_records[patient] = record
			hospital_assessment_busy = false
			if hospital_patient_row then hospital_patient_row:set(("Not cleared | HP %d/%d | Continue care"):format(hp, max_hp)) end
			return malice.notify("Discharge not cleared: patient health remains below the 60%% gameplay threshold. Continue care and reassess.")
		end
		record.discharge_assessment_complete = true
		record.discharge_assessment_at = malice.now()
		record.discharge_assessment_result = "CLEARED"
		record.discharge_assessment_health = hp
		record.discharge_assessment_max = max_hp
		patient_records[patient] = record
		record_hospital_event(patient, "DISCHARGE ASSESSMENT PASSED", ("%d/%d HP"):format(hp, max_hp))
		persist()
		hospital_assessment_busy = false
		if hospital_patient_row then hospital_patient_row:set(("Assessment cleared | HP %d/%d | Ready for discharge"):format(hp, max_hp)) end
		malice.notify("Discharge assessment passed. Patient health %d/%d. Discharge is now available.", hp, max_hp)
	end)
end

local function discharge_hospital_patient()
	if not on_duty then return malice.notify("Go on duty first.") end
	local patient = hospital_patient
	if hospital_transfer_busy or hospital_treatment_busy or hospital_assessment_busy then return malice.notify("Wait for the current hospital procedure to finish.") end
	if not alive(patient) then return malice.notify("No living admitted patient is ready for discharge.") end
	local interior_id = current_interior_id()
	if interior_id <= 0 or not hospital_seen[interior_id] then
		return malice.notify("Discharge is only available inside a registered hospital interior.")
	end
	local record = patient_records[patient] or {}
	if not record.hospital_treatment_complete then return malice.notify("Complete hospital treatment before discharge.") end
	if not record.discharge_assessment_complete then return malice.notify("Complete and pass the separate discharge assessment first.") end
	if distance(patient) > 12.0 then return malice.notify("Bring the patient within 12 metres for discharge.") end
	record.hospital_stage = "DISCHARGED"
	record.discharged_at = malice.now()
	patient_records[patient] = record
	record_hospital_event(patient, "DISCHARGED", "ED record closed")
	career.discharges = career.discharges + 1
	record_dispatch("PATIENT DISCHARGED | ED record closed")
	award_xp(15, "Successful patient discharge")
	persist()
	malice.send("malice-medical:discharge", ("EMS-%02d"):format(unit_number), patient, "discharged")
	release_hospital_bed(patient)
	patient_row:set("Hospital discharge complete")
	if hospital_patient then
		local next_record = patient_records[hospital_patient] or {}
		if hospital_patient_row then hospital_patient_row:set(("Bed %d selected | %s"):format(hospital_patient_bed or 0, next_record.hospital_stage or "ADMITTED")) end
	else
		if hospital_patient_row then hospital_patient_row:set("No admitted patient") end
	end
	set_status(hospital_patient and 5 or 1)
	malice.notify("Hospital discharge completed. EMS patient-care record closed.")
end

local function close_call()
	if not incident then return malice.notify("There is no active call.") end
	remove_stretcher()
	remove_incident()
	if hospital_mark then hospital_mark:remove() hospital_mark = nil end
	hospital_destination = nil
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
menu.number("EMS unit number", unit_number, 1, 99, 1, function(value)
	unit_number = math.max(1, math.min(99, math.tointeger(value) or 1))
	persist()
end)
status_row = menu.choice("Unit status", statuses, status_index, set_status)
channel_row = menu.choice("Radio channel", channels, channel_index, set_channel)
radio_row = menu.toggle("Radio monitor", true, function(on)
	radio_enabled = on
	if not on then transmitting = false end
end)
radio_log_row = menu.info("Radio log", "No radio traffic")
menu.button("Radio: Request backup", function() broadcast_radio("Requesting backup at my location.") end)
menu.button("Radio: Patient critical", function() broadcast_radio("Patient critical. Requesting advanced support.") end)
menu.button("Radio: Transporting", function() broadcast_radio("Patient loaded. Transporting to hospital waypoint.") end)
menu.button("Radio: Unit available", function() broadcast_radio("Unit available for new assignment.") end)
menu.button("Request emergency dispatch", request_call)
menu.button("Deploy EMS ambulance", deploy_ambulance)
menu.button("Load active patient into ambulance", load_patient)
menu.button("Deploy physical stretcher", deploy_physical_stretcher)
menu.button("Load patient onto stretcher", load_patient_onto_stretcher)
menu.button("Load stretcher into ambulance", load_stretcher_into_ambulance)
menu.button("Stage crew at stretcher", stage_crew_at_stretcher)
menu.button("Check stretcher carry support", check_stretcher_carry_support)
menu.button("Remove physical stretcher", function() remove_stretcher() end)
menu.button("Set hospital route from GPS waypoint", set_hospital_destination)
menu.button("Register current hospital interior", register_current_hospital_interior)
menu.button("Unregister current interior", unregister_current_hospital_interior)
hospital_sites_row = menu.info("Hospital registry", "Registered hospital interiors: " .. #hospital_interiors)
menu.button("Complete hospital patient handoff", complete_hospital_handoff)
hospital_patient_row = menu.info("Hospital patient", hospital_patient and "Admitted" or "No admitted patient")
hospital_beds_row = menu.info("Emergency department beds", "ED beds: 0/3 occupied | Active patient bed: none")
hospital_bed_rows[1] = menu.info("ED Bed 1", "EMPTY")
hospital_bed_rows[2] = menu.info("ED Bed 2", "EMPTY")
hospital_bed_rows[3] = menu.info("ED Bed 3", "EMPTY")
hospital_history_row = menu.info("Selected patient history", "No hospital events recorded")
menu.button("Previous chart event", function() move_hospital_history(-1) end)
menu.button("Next chart event", function() move_hospital_history(1) end)
menu.choice("Hospital care pathway", hospital_treatment_options, hospital_treatment_index, function(index)
	hospital_treatment_index = math.max(1, math.min(#hospital_treatment_options, index))
	malice.notify("Hospital care pathway: %s", hospital_treatment_options[hospital_treatment_index])
end)
menu.button("Select ED bed 1", function() select_hospital_patient(1) end)
menu.button("Select ED bed 2", function() select_hospital_patient(2) end)
menu.button("Select ED bed 3", function() select_hospital_patient(3) end)
menu.button("Reassess selected ED patient", function()
	if not on_duty then return malice.notify("Go on duty first.") end
	if hospital_transfer_busy or hospital_treatment_busy or hospital_assessment_busy then return malice.notify("Wait for the current ED procedure to finish.") end
	local patient = hospital_patient
	if not alive(patient) then return malice.notify("Select a living admitted patient first.") end
	local hp, max_hp = health_of(patient)
	if not hp then return malice.notify("Patient vitals are unavailable.") end
	local record = patient_records[patient] or {}
	local ratio = hp / max_hp
	local condition = ratio <= 0.25 and "CRITICAL" or ratio <= 0.50 and "URGENT" or ratio <= 0.75 and "ROUTINE" or "STABLE"
	record.last_ed_reassessment = malice.now()
	record.health, record.max_health, record.ed_condition = hp, max_hp, condition
	record.last_monitor_rank = ratio <= 0.25 and 4 or ratio <= 0.50 and 3 or ratio <= 0.75 and 2 or 1
	patient_records[patient] = record
	record_hospital_event(patient, "ED REASSESSMENT", ("%s | %d/%d HP"):format(condition, hp, max_hp))
	update_hospital_beds_row()
	if hospital_patient_row then hospital_patient_row:set(("Bed %d | %s | %d/%d HP"):format(hospital_patient_bed or 0, condition, hp, max_hp)) end
	malice.notify("ED reassessment: %s | %d/%d health.", condition, hp, max_hp)
end)
menu.button("Begin hospital treatment", begin_hospital_treatment)
menu.button("Run discharge assessment", begin_discharge_assessment)
menu.button("Discharge cleared patient", discharge_hospital_patient)
ambulance_row = menu.info("EMS vehicle", "No EMS vehicle deployed")
stretcher_row = menu.info("Physical stretcher", "Not deployed")
menu.button("Return / remove EMS ambulance", remove_ambulance)
menu.button("Examine nearest patient", examine_patient)
menu.button("Examine own health", examine_self)
menu.button("Apply field treatment / control bleeding", function() begin_patient_care("Field treatment") end)
menu.button("Perform CPR / resuscitation", function() begin_patient_care("CPR") end)
care_row = menu.info("Patient care", "Idle")
local supplies_row = menu.info("Medical supplies", "")
menu.button("Close active incident", close_call)
patient_row = menu.info("Active patient", "No active patient")
exam_row = menu.info("Last examination", last_exam)
stats_row = menu.info("Shift statistics", "")

radio_hud = malice.text("", 0.02, 0.08, {
	size = 27, color = 0x9fe6ff, outline = true
})
radio_hint = malice.text("", 0.02, 0.12, {
	size = 23, color = 0xffffff, outline = true
})

-- A separate in-game dispatch detail screen; it never opens the EMS management menu.
local call_screen_open = false
local call_screen_combo_at = -1
local call_screen_panel = malice.panel(0.02, 0.205, 0.44, 0.47, {
	hidden = true, color = 0x0b0f16, alpha = 0.94, round = 20
})
local call_screen_header = malice.panel(0.02, 0.205, 0.44, 0.065, {
	hidden = true, color = 0x176b86, alpha = 1, round = 20
})
local call_screen_title = malice.text("", 0.04, 0.225, {
	size = 27, color = 0xffffff, font = "heavy", outline = true
})
local call_screen_rows = {}
for i = 1, 8 do
	call_screen_rows[i] = malice.text("", 0.04, 0.29 + (i - 1) * 0.039, {
		size = 21, color = 0xffffff, outline = true
	})
end
local call_screen_footer = malice.text("", 0.04, 0.625, {
	size = 19, color = 0xcbd4dc, outline = true
})
local function call_screen_refresh()
	if not call_screen_open then return end
	local subject = incident and incident.ped or offer and offer.ped
	local lines = {}
	if incident and alive(incident.ped) then
		local patient = incident.ped
		local hp, max_hp = health_of(patient)
		local record = patient_records[patient] or {}
		local condition = record.condition or "NOT ASSESSED"
		if hp and max_hp then
			local ratio = hp / max_hp
			condition = record.condition or (ratio <= 0.25 and "CRITICAL" or ratio <= 0.50 and "SERIOUS" or ratio <= 0.75 and "MODERATE" or "MINOR")
		end
		local street, crossing = malice.street(malice.where(patient))
		local location = street or "Unknown street"
		if crossing then location = location .. " / " .. crossing end
		local eta = estimate_call_eta()
		local eta_text
		if incident.stage == "On scene" then eta_text = "ON SCENE"
		elseif incident.stage == "Transporting" then eta_text = eta and ("HOSPITAL ~%d MIN"):format(eta) or "NO HOSPITAL ROUTE"
		else eta_text = eta and ("SCENE ~%d MIN"):format(eta) or "AMBULANCE NOT DEPLOYED" end
		local crew_count = 0
		for _, member in ipairs(crew) do if alive(member) then crew_count = crew_count + 1 end end
		lines = {
			"CALL: " .. tostring(incident.complaint or "Medical emergency"),
			"PRIORITY: " .. tostring(incident.priority or "UNASSIGNED"),
			"STATUS: " .. tostring(incident.stage or "DISPATCHED"),
			"LOCATION: " .. location,
			"PATIENT: " .. (hp and ("%s | %d/%d HP"):format(condition, hp, max_hp) or condition),
			"RANGE: " .. ("%.0f METRES"):format(distance(patient)),
			"AMBULANCE ETA: " .. eta_text,
			"CREW: " .. ("%d ASSIGNED | EMS-%02d"):format(crew_count, unit_number),
		}
	elseif offer and alive(offer.ped) then
		local street = malice.street(malice.where(offer.ped)) or "Unknown street"
		lines = {
			"CALL: " .. tostring(offer.complaint or "Medical emergency"),
			"PRIORITY: " .. tostring(offer.priority or "UNASSIGNED"),
			"STATUS: INCOMING OFFER",
			"LOCATION: " .. street,
			"PATIENT: AWAITING ACCEPTANCE",
			"RANGE: " .. ("%.0f METRES"):format(distance(offer.ped)),
			"AMBULANCE ETA: ACCEPT CALL TO ESTIMATE",
			"DISPATCH: D-PAD RIGHT ACCEPT | LEFT DECLINE",
		}
	else
		lines = {
			"CALL: NO ACTIVE DISPATCH",
			"PRIORITY: --",
			"STATUS: UNIT STANDBY",
			"LOCATION: --",
			"PATIENT: --",
			"RANGE: --",
			"AMBULANCE ETA: --",
			("UNIT: EMS-%02d | %s"):format(unit_number, statuses[status_index]),
		}
	end
	call_screen_title:set("EMS DISPATCH  /  CALL DETAILS")
	for i = 1, 8 do call_screen_rows[i]:set("%s", lines[i] or "") end
	call_screen_footer:set("L3 + TRIANGLE TOGGLE     CIRCLE CLOSE")
end
local function call_screen_show(on)
	call_screen_open = on
	call_screen_panel:show(on)
	call_screen_header:show(on)
	if on then
		call_screen_title:set("EMS DISPATCH  /  CALL DETAILS")
		call_screen_footer:set("L3 + TRIANGLE TOGGLE     CIRCLE CLOSE")
		call_screen_refresh()
	else
		call_screen_title:set("")
		call_screen_footer:set("")
		for _, row in ipairs(call_screen_rows) do row:set("") end
	end
end


-- ---- Contextual GTA-style EMS radio prompt (separate from management menu) ----
local radio_prompt_open = false
local radio_prompt_selected = 1
local radio_prompt_combo_at = -1
local radio_prompt_actions = {
	{label = "REQUEST BACKUP", hint = "Dispatch, request another medical unit.", run = function() broadcast_radio("Requesting backup at my location.") end},
	{label = "PATIENT CRITICAL", hint = "Request advanced medical support.", run = function() broadcast_radio("Patient critical. Requesting advanced support.") end},
	{label = "REQUEST HOSPITAL", hint = "Request hospital destination.", run = function() broadcast_radio("Dispatch, requesting nearest hospital for patient transport.") end},
	{label = "TRANSPORTING", hint = "Advise dispatch patient is aboard.", run = function() broadcast_radio("Patient loaded. Transporting to hospital waypoint.") end},
	{label = "UNIT AVAILABLE", hint = "Mark this unit available.", run = function() set_status(1); broadcast_radio("10-8 | Unit available for new assignment.") end},
	{label = "10-4 ACKNOWLEDGE", hint = "Acknowledge the last radio message.", run = function() broadcast_radio("10-4 | Message received and acknowledged.") end},
}
local radio_prompt_panel = malice.panel(0.675, 0.56, 0.305, 0.34, {
	hidden = true, color = 0x0b0f16, alpha = 0.94, round = 16
})
local radio_prompt_header = malice.panel(0.675, 0.56, 0.305, 0.055, {
	hidden = true, color = 0x176b86, alpha = 1, round = 16
})
local radio_prompt_title = malice.text("", 0.69, 0.574, {
	size = 25, color = 0xffffff, font = "heavy", outline = true
})
local radio_prompt_rows = {}
for i = 1, #radio_prompt_actions do
	radio_prompt_rows[i] = malice.text("", 0.695, 0.625 + (i - 1) * 0.039, {
		size = 22, color = 0xffffff, outline = true
	})
end
local radio_prompt_footer = malice.text("", 0.69, 0.865, {
	size = 17, color = 0xcbd4dc, outline = true
})
local function radio_prompt_draw()
	if not radio_prompt_open then return end
	radio_prompt_title:set("EMS RADIO  |  EMS-%02d", unit_number)
	for i, item in ipairs(radio_prompt_actions) do
		local row = radio_prompt_rows[i]
		row:set("%s%s", i == radio_prompt_selected and "> " or "  ", item.label)
		row:color(i == radio_prompt_selected and 0x75e6ff or 0xffffff)
	end
	radio_prompt_footer:set("UP/DOWN SELECT   CROSS SEND   CIRCLE CLOSE")
end
local function radio_prompt_show(on)
	radio_prompt_open = on
	radio_prompt_panel:show(on)
	radio_prompt_header:show(on)
	if on then radio_prompt_draw()
	else
		radio_prompt_title:set("")
		radio_prompt_footer:set("")
		for _, row in ipairs(radio_prompt_rows) do row:set("") end
	end
end
local function radio_prompt_button(name)
	if not radio_prompt_open then return false end
	if name == "up" then
		radio_prompt_selected = (radio_prompt_selected - 2) % #radio_prompt_actions + 1
	elseif name == "down" then
		radio_prompt_selected = radio_prompt_selected % #radio_prompt_actions + 1
	elseif name == "circle" or name == "left" then
		radio_prompt_show(false)
		pad.take()
		return true
	elseif name == "cross" then
		local item = radio_prompt_actions[radio_prompt_selected]
		local ok, err = pcall(item.run)
		if not ok then malice.log("EMS radio prompt failed: %s", tostring(err)); malice.notify("Radio action failed. Check plugin log.") end
		malice.sound("good")
		radio_prompt_show(false)
		pad.take()
		return true
	end
	radio_prompt_draw()
	return true
end

-- ---- Malice-PD-style EMS settings UI ----
-- The original plugin page remains available as a fallback. This custom panel is the
-- primary EMS interface and uses only the documented Malice drawing/controller APIs.
local ems_ui_open = false
local ems_combo_at = -1
local ems_page
local radio_page
local ems_panel = malice.panel(0.49, 0.185, 0.49, 0.44, {
	hidden = true, color = 0x0b0f16, alpha = 0.92, round = 24
})
local ems_header = malice.panel(0.49, 0.185, 0.49, 0.064, {
	hidden = true, color = 0x176b86, alpha = 1, round = 24
})
local ems_highlight = malice.panel(0.498, 0.265, 0.474, 0.044, {
	hidden = true, color = 0xe8f4f7, alpha = 0.96, round = 10
})
local ems_title = malice.text("", 0.506, 0.217, {
	size = 44, color = 0xffffff, font = "heavy", outline = true
})
local ems_footer = malice.text("D-PAD  NAVIGATE     ✕ SELECT     ○ BACK", 0.506, 0.615, {
	size = 28, color = 0xcbd4dc, outline = true
})
local ems_rows = {}
for i = 1, 8 do
	ems_rows[i] = {
		name = malice.text("", 0.51, 0.275 + (i - 1) * 0.043, {size = 39, color = 0xffffff, outline = true}),
		value = malice.text("", 0.963, 0.275 + (i - 1) * 0.043, {size = 33, color = 0xcbd4dc, align = "right", outline = true}),
	}
end

local function ems_page(title, entries)
	return {title = title, entries = entries, selected = 1}
end
local function ems_action(label, fn, value)
	return {label = label, run = fn, value = value}
end
local function ems_submenu(label, child, value)
	return {label = label, child = child, value = value}
end

local ems_pages = {}
local function ems_build_pages()
	local duty = ems_page("DUTY & UNIT", {})
	local dispatch = ems_page("DISPATCH", {})
	local radio = ems_page("RADIO", {})
	radio_page = radio
	local field = ems_page("FIELD MEDICAL", {})
	local ambulance_ops = ems_page("AMBULANCE", {})
	local ed = ems_page("EMERGENCY DEPARTMENT", {})
	local records = ems_page("CAREER & RECORDS", {})
	ems_pages.root = ems_page("MALICE MEDICAL | EMS", {
		ems_submenu("Duty & unit", duty, function() return on_duty and "ON DUTY" or "OFF DUTY" end),
		ems_submenu("Dispatch", dispatch, function() return offer and "CALL OFFER" or incident and "ACTIVE CALL" or "READY" end),
		ems_submenu("Radio communications", radio, function() return channels[channel_index] end),
		ems_submenu("Field medical care", field, function() return ("TRAUMA %d | CPR %d"):format(career.trauma_kits, career.cpr_kits) end),
		ems_submenu("Ambulance operations", ambulance_ops, function() return ambulance and malice.exists(ambulance) and "DEPLOYED" or "NOT DEPLOYED" end),
		ems_submenu("Emergency department", ed, function() return ("%d/3 BEDS"):format((hospital_beds[1] and 1 or 0)+(hospital_beds[2] and 1 or 0)+(hospital_beds[3] and 1 or 0)) end),
		ems_submenu("Career & patient records", records),
	})
	duty.entries = {
		ems_action("Go on duty / off duty", function() if on_duty then close_shift() else start_shift() end end,
			function() return on_duty and "ON" or "OFF" end),
		ems_action("Change medical role", function() role_index = role_index % #roles + 1; persist(); malice.notify("Role: %s", roles[role_index]) end,
			function() return roles[role_index] end),
		ems_action("Increase unit number", function() unit_number = unit_number % 99 + 1; persist(); malice.notify("Unit: EMS-%02d", unit_number) end,
			function() return ("EMS-%02d"):format(unit_number) end),
		ems_action("Cycle unit status", function() set_status(status_index % #statuses + 1) end,
			function() return statuses[status_index] end),
		ems_action("Close shift", close_shift),
	}
	dispatch.entries = {
		ems_action("Request emergency dispatch", request_call),
		ems_action("Accept offered call", accept_call, function() return offer and offer.priority or "NO OFFER" end),
		ems_action("Decline offered call", function() if offer then offer=nil; malice.notify("Dispatch: call declined.") else malice.notify("No dispatch offer.") end end),
		ems_action("Examine active / nearest patient", examine_patient),
		ems_action("Close active incident", close_call),
	}
	radio.entries = {
		ems_action("Cycle radio channel", function() set_channel(channel_index % #channels + 1) end,
			function() return channels[channel_index] end),
		ems_action("Previous radio log", function() show_radio_history(1) end),
		ems_action("Next radio log", function() show_radio_history(-1) end),
		ems_action("Previous priority alert", function() show_radio_alert(1) end),
		ems_action("Next priority alert", function() show_radio_alert(-1) end),
		ems_action("Clear priority alert queue", clear_radio_alerts),
		ems_action("Toggle radio monitor", function() radio_enabled = not radio_enabled; if not radio_enabled then transmitting=false end; malice.notify("Radio monitor: %s", radio_enabled and "ON" or "OFF") end,
			function() return radio_enabled and "ON" or "OFF" end),
		ems_action("Request backup", function() broadcast_radio("Requesting backup at my location.") end),
		ems_action("Emergency dispatch", function() broadcast_radio("Emergency response requested. Priority one.") end),
		ems_action("Ambulance lights / siren", cycle_siren),
		ems_action("Request hospital", function() broadcast_radio("Dispatch, requesting nearest hospital for patient transport.") end),
		ems_action("Patient critical", function() broadcast_radio("Patient critical. Requesting advanced support.") end),
		ems_action("Transporting patient", function() broadcast_radio("Patient loaded. Transporting to hospital waypoint.") end),
		ems_action("Unit available", function() broadcast_radio("10-8 | Unit available for new assignment.") end),
		ems_action("10-4 | Acknowledged", function() broadcast_radio("10-4 | Message received and acknowledged.") end),
		ems_action("10-7 | Out of service", function() set_status(6); broadcast_radio("10-7 | Unit out of service.") end),
		ems_action("10- en route", function() set_status(2); broadcast_radio("10- en route to assigned call.") end),
	}
	field.entries = {
		ems_action("Primary survey / record vitals snapshot", examine_patient),
		ems_action("Secondary survey / compare vitals", secondary_survey),
		ems_action("Previous field assessment", function() show_field_assessment(1) end),
		ems_action("Next field assessment", function() show_field_assessment(-1) end),
		ems_action("Examine own health", examine_self),
		ems_action("Field treatment / control bleeding", function() begin_patient_care("Field treatment") end),
		ems_action("CPR / resuscitation", function() begin_patient_care("CPR") end),
		ems_action("Routine care / simulated injection", function() begin_patient_care("Simulated injection") end),
		ems_action("Supplies / unlocked capacity", function() local tm, cm = supply_capacity(); malice.notify("Trauma kits: %d/%d | CPR kits: %d/%d | Rank: %s", career.trauma_kits, tm, career.cpr_kits, cm, career_rank().name) end,
			function() local tm, cm = supply_capacity(); return ("%d/%d trauma | %d/%d CPR"):format(career.trauma_kits, tm, career.cpr_kits, cm) end),
		ems_action("Resupply equipment at hospital", resupply_equipment),
		ems_action("Previous field assessment", function() show_field_assessment(1) end),
		ems_action("Next field assessment", function() show_field_assessment(-1) end),
	}
	ambulance_ops.entries = {
		ems_action("Deploy EMS ambulance", deploy_ambulance),
		ems_action("Load active patient", load_patient),
		ems_action("Deploy physical stretcher", deploy_physical_stretcher),
		ems_action("Load patient onto stretcher", load_patient_onto_stretcher),
		ems_action("Load stretcher into ambulance", load_stretcher_into_ambulance),
		ems_action("Stage crew at stretcher", stage_crew_at_stretcher),
		ems_action("Check stretcher carry support", check_stretcher_carry_support),
		ems_action("Remove physical stretcher", remove_stretcher),
		ems_action("Crew follow player", function()
			if not on_duty then return malice.notify("Go on duty first.") end
			for index, member in ipairs(crew) do
				if alive(member) then
					local offset = index == 1 and vec(1.15, -1.8, 0) or vec(-1.15, -2.6, 0)
					game.TASK_FOLLOW_TO_OFFSET_OF_ENTITY(member, malice.me(), offset, 2.0, -1, 2.0, true, false, false, false, false)
					crew.follow_modes[member] = "follow"
				end
			end
			malice.notify("Doctor and nurse are following your position.")
		end),
		ems_action("Deploy backup medical team", deploy_backup_medics, function() return ("%d/4 CREW"):format(#crew) end),
		ems_action("Crew respond to active patient", stage_crew_at_patient),
		ems_action("Nurse: assess active patient", function() local p = incident and incident.ped or last_examined_patient; patient_ui.helpers.order_medical_staff(2, p, "Nurse", "assess") end),
		ems_action("Doctor: treat active patient", function() local p = incident and incident.ped or last_examined_patient; patient_ui.helpers.order_medical_staff(1, p, "Doctor", "treat") end),
		ems_action("Request patient BP / oxygen monitor", patient_ui.helpers.request_patient_vitals),
		ems_action("Locate existing hospital gurney", locate_existing_gurney),
		ems_action("Clear gurney GPS marker", clear_gurney_marker),
		ems_action("Cycle ambulance lights / siren", cycle_siren, function() return ({"OFF", "LIGHTS", "LIGHTS + SIREN"})[siren_mode + 1] end),
		ems_action("Route to nearest registered hospital", function() if not nearest_hospital_route() then malice.notify("Load patient and register a hospital first.") end end),
		ems_action("Set hospital route from GPS waypoint", set_hospital_destination),
		ems_action("Complete hospital handoff", complete_hospital_handoff),
		ems_action("Remove EMS ambulance", remove_ambulance),
	}
	ed.entries = {
		ems_action("Select ED bed 1", function() select_hospital_patient(1) end),
		ems_action("Select ED bed 2", function() select_hospital_patient(2) end),
		ems_action("Select ED bed 3", function() select_hospital_patient(3) end),
		ems_action("Reassess selected ED patient", function()
			if not on_duty then return malice.notify("Go on duty first.") end
			if hospital_transfer_busy or hospital_treatment_busy or hospital_assessment_busy then return malice.notify("Wait for the current ED procedure to finish.") end
			local patient = hospital_patient
			if not alive(patient) then return malice.notify("Select a living admitted patient first.") end
			local hp, max_hp = health_of(patient)
			if not hp then return malice.notify("Patient vitals are unavailable.") end
			local record = patient_records[patient] or {}
			local ratio = hp / max_hp
			local condition = ratio <= 0.25 and "CRITICAL" or ratio <= 0.50 and "URGENT" or ratio <= 0.75 and "ROUTINE" or "STABLE"
			record.last_ed_reassessment = malice.now()
			record.health, record.max_health, record.ed_condition = hp, max_hp, condition
			record.last_monitor_rank = ratio <= 0.25 and 4 or ratio <= 0.50 and 3 or ratio <= 0.75 and 2 or 1
			patient_records[patient] = record
			record_hospital_event(patient, "ED REASSESSMENT", ("%s | %d/%d HP"):format(condition, hp, max_hp))
			update_hospital_beds_row()
			malice.notify("ED reassessment: %s | %d/%d health.", condition, hp, max_hp)
		end),
		ems_action("Previous patient chart event", function() move_hospital_history(-1) end),
		ems_action("Next patient chart event", function() move_hospital_history(1) end),
		ems_action("Cycle treatment pathway", function()
			hospital_treatment_index = hospital_treatment_index % #hospital_treatment_options + 1
			malice.notify("Hospital care pathway: %s", hospital_treatment_options[hospital_treatment_index])
		end, function() return hospital_treatment_options[hospital_treatment_index] end),
		ems_action("Begin hospital treatment", begin_hospital_treatment),
		ems_action("Run discharge assessment", begin_discharge_assessment),
		ems_action("Discharge cleared patient", discharge_hospital_patient),
		ems_action("Register current hospital interior", register_current_hospital_interior),
		ems_action("Unregister current interior", unregister_current_hospital_interior),
	}
	records.entries = {
    ems_action("Enroll: resuscitation", function() enroll_cert(2) end, function() return certified(2) and "CERTIFIED" or "100 XP" end),
    ems_action("Enroll: advanced trauma", function() enroll_cert(3) end, function() return certified(3) and "CERTIFIED" or "300 XP" end),
    ems_action("Enroll: hospital care", function() enroll_cert(4) end, function() return certified(4) and "CERTIFIED" or "700 XP" end),
		ems_action("Show shift statistics", function()
			malice.notify("Shifts %d | Calls %d | Patients %d | Exams %d", career.shifts, career.calls, career.patients, career.examinations)
		end),
		ems_action("Show hospital statistics", function()
			malice.notify("Handoffs %d | Admissions %d | Discharges %d", career.handoffs, career.admissions, career.discharges)
		end),
		ems_action("Career rank and XP", function() malice.notify("%s | %d XP", career_rank().name, career.xp) end,
			function() return ("%s | %d XP"):format(career_rank().name, career.xp) end),
		ems_action("Previous dispatch record", function() show_dispatch_history(1) end),
		ems_action("Next dispatch record", function() show_dispatch_history(-1) end),
		ems_action("Previous radio log", function() show_radio_history(1) end),
		ems_action("Next radio log", function() show_radio_history(-1) end),
		ems_action("Previous priority alert", function() show_radio_alert(1) end),
		ems_action("Next priority alert", function() show_radio_alert(-1) end),
		ems_action("Clear priority alert queue", clear_radio_alerts),
		ems_action("Show latest patient examination", function() malice.notify("%s", last_exam) end),
		ems_action("Hospital interior registry", function() malice.notify("Registered hospital interiors: %d", #hospital_interiors) end),
	}
end
ems_build_pages()

local function ems_show(on)
	ems_ui_open = on
	ems_panel:show(on)
	ems_header:show(on)
	ems_highlight:show(on)
	ems_title:set(on and "MALICE MEDICAL  /  EMS" or "")
	ems_footer:set(on and "D-PAD  NAVIGATE     ✕ SELECT     ○ BACK" or "")
	for _, row in ipairs(ems_rows) do row.name:set(""); row.value:set("") end
	if on then
		ems_page = ems_pages.root
		ems_page.selected = 1
	end
end
local function ems_draw()
	if not ems_ui_open or not ems_page then return end
	local entries = ems_page.entries
	local total = #entries
	if total == 0 then return end
	local first = math.max(1, math.min(ems_page.selected - 7, total - 7))
	local visible_count = math.min(8, total)
	local panel_height = 0.072 + visible_count * 0.046 + 0.058
	ems_panel:size(0.49, panel_height)
	ems_header:size(0.49, 0.072)
	ems_title:set("%s", ems_page.title)
	for i = 1, 8 do
		local entry = entries[first + i - 1]
		local y = 0.275 + (i - 1) * 0.046
		if entry then
			ems_rows[i].name:move(0.51, y)
			ems_rows[i].value:move(0.963, y)
			ems_rows[i].name:set("%s", entry.label)
			local value = entry.value and (type(entry.value) == "function" and entry.value() or entry.value) or ""
			ems_rows[i].value:set("%s", tostring(value or ""))
			if first + i - 1 == ems_page.selected then
				ems_highlight:move(0.498, y - 0.010)
				ems_highlight:show(true)
				ems_rows[i].name:color(0x101820)
				ems_rows[i].value:color(0x176b86)
			else
				ems_rows[i].name:color(0xffffff)
				ems_rows[i].value:color(0xcbd4dc)
			end
		else
			ems_rows[i].name:set("")
			ems_rows[i].value:set("")
		end
	end
	ems_footer:set("D-PAD NAVIGATE   CROSS SELECT   CIRCLE BACK   |   %d/%d", ems_page.selected, total)
end
local function ems_back()
	if ems_page and ems_page.parent then
		ems_page = ems_page.parent
		ems_page.selected = ems_page.selected or 1
	else
		ems_show(false)
		pad.take()
	end
end
local function ems_button(name)
	if not ems_ui_open then return false end
	if name == "up" or name == "down" then
		local count = #ems_page.entries
		if count > 0 then
			ems_page.selected = name == "up" and ((ems_page.selected - 2) % count + 1) or (ems_page.selected % count + 1)
			malice.sound("good")
		end
	elseif name == "circle" or name == "left" then
		ems_back()
		malice.sound("bad")
	elseif name == "cross" then
		local entry = ems_page.entries[ems_page.selected]
		if entry then
			if entry.child then
				entry.child.parent = ems_page
				entry.child.selected = 1
				ems_page = entry.child
			elseif entry.run then
				local ok, err = pcall(entry.run)
				if not ok then malice.log("EMS menu action failed: %s", tostring(err)); malice.notify("EMS action failed. Check plugin log.") end
			end
			malice.sound("good")
		end
	end
	if ems_ui_open then ems_draw() end
	return true
end
malice.every(0.08, function()
	if call_screen_open then
		pad.take("circle", "l3", "triangle")
		call_screen_refresh()
	elseif ems_ui_open then
		pad.take("up", "down", "left", "right", "cross", "circle", "l3")
		ems_draw()
	elseif patient_ui.open then
		pad.take("up", "down", "cross", "circle", "left")
		patient_ui.draw()
	elseif radio_prompt_open then
		pad.take("up", "down", "cross", "circle", "right")
		radio_prompt_draw()
	else
		radio_prompt_panel:show(false)
		radio_prompt_header:show(false)
		ems_panel:show(false)
		ems_header:show(false)
		ems_highlight:show(false)
		call_screen_panel:show(false)
		call_screen_header:show(false)
	end
end)

-- Other Malice plugins can subscribe to these events to build a local dispatch/radio network.
malice.on("malice-medical:radio", function(channel, unit, message)
	if on_duty and radio_enabled and channel == channels[channel_index] then
		radio_log(("RX %s | %s: %s"):format(tostring(channel), tostring(unit), tostring(message)))
		local text = tostring(message)
		local priority = text:lower():find("critical", 1, true) and 1 or text:lower():find("backup", 1, true) and 2 or 3
		queue_radio_alert(priority, ("%s | %s: %s"):format(tostring(channel), tostring(unit), text))
	end
end)

malice.on("malice-medical:unit_status", function(unit, role, status, channel)
	if on_duty and radio_enabled and channel == channels[channel_index] then
		radio_log(("UNIT STATUS | %s | %s | %s"):format(tostring(unit), tostring(role), tostring(status)))
		queue_radio_alert(3, ("UNIT STATUS | %s | %s | %s"):format(tostring(unit), tostring(role), tostring(status)))
	end
end)

malice.on("malice-medical:dispatch", function(unit, patient, priority)
	if on_duty and radio_enabled then
		local level = tonumber(tostring(priority):match("PRIORITY (%d)")) or 2
		radio_log(("DISPATCH RX | %s | %s"):format(tostring(unit), tostring(priority)))
		queue_radio_alert(level, ("DISPATCH | %s assigned %s"):format(tostring(unit), tostring(priority)))
	end
end)


-- ---- Aim-at-patient interaction and field medical team ----
-- The prompt is attached to the aimed-at injured NPC. All vitals shown here are
-- gameplay estimates derived from GTA health, not real clinical measurements.
patient_ui.open = false
patient_ui.target = nil
patient_ui.selected = 1
patient_ui.actions = {}
patient_ui.panel = malice.panel(0.655, 0.49, 0.33, 0.31, {
	hidden = true, color = 0x0b1118, alpha = 0.96, round = 16
})
patient_ui.header = malice.panel(0.655, 0.49, 0.33, 0.055, {
	hidden = true, color = 0x176b86, alpha = 1, round = 16
})
patient_ui.title = malice.text("", 0.67, 0.503, {
	size = 25, color = 0xffffff, font = "heavy", outline = true
})
patient_ui.rows = {}
for i = 1, 5 do
	patient_ui.rows[i] = malice.text("", 0.675, 0.565 + (i - 1) * 0.041, {
		size = 21, color = 0xffffff, outline = true
	})
end
patient_ui.footer = malice.text("UP/DOWN SELECT   X CONFIRM   O CLOSE", 0.67, 0.765, {
	size = 16, color = 0xcbd4dc, outline = true
})
patient_ui.aim_hint = malice.text("", 0.5, 0.84, {
	size = 22, color = 0x8fe6ff, align = "center", outline = true
})
patient_ui.monitor_panel = malice.panel(0.69, 0.70, 0.29, 0.20, {
	hidden = true, color = 0x071018, alpha = 0.92, round = 14
})
patient_ui.monitor_header = malice.panel(0.69, 0.70, 0.29, 0.045, {
	hidden = true, color = 0x176b86, alpha = 1, round = 14
})
patient_ui.monitor_title = malice.text("", 0.705, 0.708, {
	size = 20, color = 0xffffff, font = "heavy", outline = true
})
patient_ui.monitor_lines = {}
for i = 1, 3 do
	patient_ui.monitor_lines[i] = malice.text("", 0.705, 0.755 + (i - 1) * 0.041, {
		size = 18, color = 0xdce8ee, outline = true
	})
end

patient_ui.aimed_injured_patient = function()
	if not on_duty then return nil end
	local target = malice.aimed_at()
	if not valid_person(target) or distance(target) > 10.0 then return nil end
	local hp, max_hp = health_of(target)
	local down = game.IS_ENTITY_DEAD(target) or game.IS_PED_FATALLY_INJURED(target)
		or game.IS_PED_DEAD_OR_DYING(target, false)
	if down or (hp and max_hp and hp < max_hp) then return target end
	return nil
end

patient_ui.vitals_estimate = function(target)
	if not valid_person(target) then return nil end
	local hp, max_hp = health_of(target)
	if not hp or not max_hp or max_hp <= 0 then return nil end
	local ratio = math.max(0, math.min(1, hp / max_hp))
	local systolic = math.floor(70 + ratio * 50 + 0.5)
	local oxygen = math.floor(75 + ratio * 25 + 0.5)
	local condition = ratio <= 0.25 and "CRITICAL" or ratio <= 0.50 and "URGENT"
		or ratio <= 0.75 and "ROUTINE" or "STABLE"
	return hp, max_hp, systolic, oxygen, condition, ratio
end

patient_ui.draw = function()
	if not patient_ui.open then return end
	local target = patient_ui.target
	if not valid_person(target) then
		patient_ui.open = false
		patient_ui.panel:show(false)
		patient_ui.header:show(false)
		return
	end
	local hp, max_hp, _, _, condition = patient_ui.vitals_estimate(target)
	patient_ui.title:set("PATIENT CARE  |  %s", condition or "ASSESS")
	for i = 1, 5 do
		local action = patient_ui.actions[i]
		local prefix = i == patient_ui.selected and "> " or "  "
		patient_ui.rows[i]:set("%s%s", prefix, action and action.label or "")
		patient_ui.rows[i]:color(i == patient_ui.selected and 0x8fe6ff or 0xffffff)
	end
	patient_ui.panel:show(true)
	patient_ui.header:show(true)
	patient_ui.footer:set("UP/DOWN SELECT   X CONFIRM   O CLOSE")
end

patient_ui.close = function()
	patient_ui.open = false
	patient_ui.target = nil
	patient_ui.panel:show(false)
	patient_ui.header:show(false)
	patient_ui.title:set("")
	patient_ui.footer:set("")
	for _, row in ipairs(patient_ui.rows) do row:set("") end
	pad.take()
end

patient_ui.helpers.order_medical_staff = function(index, target, role, task)
	if not on_duty then return malice.notify("Go on duty first.") end
	if not valid_person(target) then return malice.notify("No valid patient selected.") end
	local member = crew[index]
	if not alive(member) then
		return malice.notify("%s is not available. Deploy or restore the EMS crew first.", role)
	end
	-- During transport the doctor and nurse stay in the ambulance; never order them
	-- to exit a moving vehicle just to check or treat the patient.
	if incident and incident.ped == target and incident.stage == "Transporting" then
		local hp, max_hp, bp, oxygen, condition, ratio = patient_ui.vitals_estimate(target)
		if not hp then return malice.notify("%s: patient monitor unavailable.", role) end
		if task == "assess" then
			return malice.notify("NURSE REPORT | %s | HP %d/%d | SIM BP %d/%d | SIM SpO2 %d%%. Gameplay estimates only.",
				condition, hp, max_hp, bp, math.max(40, bp - 30), oxygen)
		end
		if task == "treat" then
			if hp <= 0 then return malice.notify("DOCTOR REPORT | CPR / resuscitation required. Continue emergency response.") end
			if career.trauma_kits <= 0 then return malice.notify("Doctor: no trauma kits remain.") end
			local restored = math.min(max_hp, hp + math.max(10, math.floor(max_hp * 0.12)))
			game.SET_ENTITY_HEALTH(target, restored, malice.me(), false, false)
			local actual = health_of(target)
			if actual and actual > hp then
				career.trauma_kits = math.max(0, career.trauma_kits - 1)
				local record = patient_records[target] or {}
				record.last_treatment = malice.now()
				record.condition = "DOCTOR TREATMENT"
				record.injury = "In-transport doctor treatment recorded; continue monitoring"
				patient_records[target] = record
				persist()
				return malice.notify("DOCTOR REPORT | Treatment given in ambulance. HP %d/%d. Continue transport.", actual, max_hp)
			end
			return malice.notify("Doctor treatment could not improve gameplay health.")
		end
	end
	malice.run(function()
		if game.IS_PED_IN_ANY_VEHICLE(member, false, false, false) then
			game.TASK_LEAVE_ANY_VEHICLE(member, 0, 0)
			malice.wait_until(function()
				return not alive(member) or not game.IS_PED_IN_ANY_VEHICLE(member, false, false, false)
			end, 8)
		end
		if not alive(member) or not valid_person(target) then return end
		game.TASK_GO_TO_ENTITY(member, target, -1, 1.6, 1.0)
		local arrived = malice.wait_until(function()
			return not alive(member) or not valid_person(target)
				or malice.where(member):distance(malice.where(target)) <= 2.0
		end, 20)
		if not arrived or not alive(member) or not valid_person(target) then
			return malice.notify("%s could not reach the patient.", role)
		end
		game.TASK_STAND_STILL(member, 12000)
		if task == "assess" then
			local _, _, bp, oxygen, condition = patient_ui.vitals_estimate(target)
			malice.notify("%s assessment: %s | SIM BP %d/%d | SIM SpO2 %d%%. Gameplay estimates only.",
				role, condition or "UNKNOWN", bp or 0, math.max(40, (bp or 0) - 30), oxygen or 0)
		elseif task == "treat" then
			local hp, max_hp = health_of(target)
			if not hp or not max_hp or hp <= 0 then
				return malice.notify("Doctor: patient needs CPR / emergency resuscitation.")
			end
			if career.trauma_kits <= 0 then return malice.notify("No trauma kits available for doctor treatment.") end
			local restored = math.min(max_hp, hp + math.max(10, math.floor(max_hp * 0.12)))
			game.SET_ENTITY_HEALTH(target, restored, malice.me(), false, false)
			local actual = health_of(target)
			if actual and actual > hp then
				career.trauma_kits = math.max(0, career.trauma_kits - 1)
				local record = patient_records[target] or {}
				record.last_treatment = malice.now()
				record.condition = "CREW TREATED"
				record.injury = "Doctor crew treatment recorded; reassess"
				patient_records[target] = record
				persist()
				malice.notify("Doctor treatment complete. Patient HP %d/%d. Continue monitoring / transport as needed.", actual, max_hp)
			else
				malice.notify("Doctor could not improve the patient's gameplay health.")
			end
		end
	end)
end

patient_ui.open_interaction = function(target)
	if not on_duty or not valid_person(target) then return end
	local hp, max_hp, _, _, condition = patient_ui.vitals_estimate(target)
	local fatal = game.IS_ENTITY_DEAD(target) or game.IS_PED_FATALLY_INJURED(target)
		or game.IS_PED_DEAD_OR_DYING(target, false)
	local critical = fatal or (hp and max_hp and hp / max_hp <= 0.25)
	patient_ui.target = target
	patient_ui.actions = {
		{label = "ASSESS PATIENT", run = function() examine_patient(target) end},
		{label = critical and "EMERGENCY STABILIZATION" or "ROUTINE INJECTION / RELEASE", run = function()
			if critical then begin_patient_care("Field treatment", target)
			else begin_patient_care("Simulated injection", target) end
		end},
		{label = fatal and "CPR / RESUSCITATION" or "CPR (NOT INDICATED)", run = function()
			if fatal then begin_patient_care("CPR", target)
			else malice.notify("CPR not indicated: patient is responsive. Continue assessment and treatment.") end
		end},
		{label = "NURSE: CHECK PATIENT / VITALS", run = function() patient_ui.helpers.order_medical_staff(2, target, "Nurse", "assess") end},
		{label = "DOCTOR: ASSESS + TREAT", run = function() patient_ui.helpers.order_medical_staff(1, target, "Doctor", "treat") end},
	}
	patient_ui.selected = 1
	patient_ui.open = true
	patient_ui.draw()
	malice.sound("good")
end

patient_ui.button = function(name)
	if not patient_ui.open then return false end
	if name == "up" then
		patient_ui.selected = (patient_ui.selected - 2) % #patient_ui.actions + 1
	elseif name == "down" then
		patient_ui.selected = patient_ui.selected % #patient_ui.actions + 1
	elseif name == "circle" or name == "left" then
		patient_ui.close()
		return true
	elseif name == "cross" then
		local action = patient_ui.actions[patient_ui.selected]
		if action and action.run then
			local ok, err = pcall(action.run)
			if not ok then malice.log("EMS patient action failed: %s", tostring(err)); malice.notify("Patient action failed. Check plugin log.") end
		end
		patient_ui.close()
		return true
	end
	patient_ui.draw()
	return true
end

patient_ui.update_monitor = function()
	local active = on_duty and incident and incident.stage == "Transporting" and alive(incident.ped)
	if not active then
		patient_ui.monitor_panel:show(false)
		patient_ui.monitor_header:show(false)
		patient_ui.monitor_title:set("")
		for _, line in ipairs(patient_ui.monitor_lines) do line:set("") end
		return
	end
	local hp, max_hp, bp, oxygen, condition, ratio = patient_ui.vitals_estimate(incident.ped)
	if not hp then return end
	patient_ui.monitor_title:set("AMBULANCE MONITOR  |  %s", condition)
	patient_ui.monitor_lines[1]:set("GAME HEALTH  %d/%d  (%d%%)", hp, max_hp, math.floor(ratio * 100))
	patient_ui.monitor_lines[2]:set("SIM BP  %d/%d mmHg", bp, math.max(40, bp - 30))
	patient_ui.monitor_lines[3]:set("SIM SpO2  %d%%  |  GAME ESTIMATE", oxygen)
	patient_ui.monitor_panel:show(true)
	patient_ui.monitor_header:show(true)
end

patient_ui.helpers.request_patient_vitals = function()
	local target = incident and incident.ped or patient_ui.target or last_examined_patient
	if not valid_person(target) then return malice.notify("No active patient to monitor.") end
	local hp, max_hp, bp, oxygen, condition, ratio = patient_ui.vitals_estimate(target)
	if not hp then return malice.notify("Patient gameplay health is unavailable.") end
	malice.notify("PATIENT MONITOR | %s | HP %d/%d (%.0f%%) | SIM BP %d/%d | SIM SpO2 %d%%. These are gameplay estimates, not real vitals.",
		condition, hp, max_hp, ratio * 100, bp, math.max(40, bp - 30), oxygen)

end

malice.every(0.35, function()
	if not on_duty then
		patient_ui.aim_hint:set("")
		patient_ui.panel:show(false)
		patient_ui.header:show(false)
		patient_ui.monitor_panel:show(false)
		patient_ui.monitor_header:show(false)
		return
	end
	if patient_ui.open then
		patient_ui.aim_hint:set("")
		patient_ui.draw()
	else
		local target = patient_ui.aimed_injured_patient()
		if target and not ems_ui_open and not radio_prompt_open and not call_screen_open then
			patient_ui.aim_hint:set("EMS PATIENT  |  X INTERACT")
		else
			patient_ui.aim_hint:set("")
		end
	end
	patient_ui.update_monitor()
end)

-- Dispatch offer controls and radio PTT use the controller without opening a menu.
malice.on("button", function(name)
	if patient_ui.open then
		if name == "up" or name == "down" or name == "cross" or name == "circle" or name == "left" then
			patient_ui.button(name)
			if patient_ui.open then pad.take("up", "down", "cross", "circle", "left") else pad.take() end
		end
		return
	end
	if name == "cross" and on_duty and not ems_ui_open and not radio_prompt_open and not call_screen_open then
		local target = patient_ui.aimed_injured_patient()
		if target then
			patient_ui.open_interaction(target)
			pad.take("up", "down", "cross", "circle", "left")
			return
		end
	end
	if call_screen_open then
		if (name == "l3" or name == "triangle") and pad.down("l3") and pad.down("triangle") then
			local now = malice.now()
			if now - call_screen_combo_at < 0.45 then return end
			call_screen_combo_at = now
			call_screen_show(false)
			pad.take()
			return
		elseif name == "circle" then
			call_screen_show(false)
			pad.take()
		end
		return
	end
	if radio_prompt_open then
		if name == "up" or name == "down" or name == "cross" or name == "circle" or name == "left" then
			radio_prompt_button(name)
			pad.take("up", "down", "cross", "circle", "right")
		end
		return
	end
	-- L3 + Triangle opens the separate live dispatch details screen.
	if (name == "l3" or name == "triangle") and pad.down("l3") and pad.down("triangle") then
		local now = malice.now()
		if now - call_screen_combo_at < 0.45 then return end
		call_screen_combo_at = now
		call_screen_show(true)
		pad.take("circle", "l3", "triangle")
		return
	end
	-- Cross (X) opens/closes the EMS management menu.
	-- Preserve L1 + Cross as the quick radio transmission.
	if name == "cross" and not pad.down("l1") then
		local now = malice.now()
		if now - ems_combo_at < 0.45 then return end
		ems_combo_at = now
		ems_show(not ems_ui_open)
		if ems_ui_open then pad.take("up", "down", "left", "right", "cross", "circle", "l3", "l1") else pad.take() end
		return
	end
	if ems_ui_open then
		ems_button(name)
		return
	end
	-- Radio transmissions remain available without opening the EMS menu:
	-- hold L1 and press Square/Triangle/Cross/Circle for quick calls.
	if on_duty and radio_enabled and pad.down("l1") then
		local quick = {
			square = "Requesting backup at my location.",
			triangle = "Patient critical. Requesting advanced support.",
			cross = "Patient loaded. Transporting to hospital waypoint.",
			circle = "Unit available for new assignment.",
		}
		if quick[name] then
			pad.take(name)
			broadcast_radio(quick[name])
			return
		end
	end
	if not on_duty then return end
	if name == "right" and not offer and radio_enabled then
		radio_prompt_show(true)
		radio_prompt_selected = 1
		pad.take("up", "down", "cross", "circle", "right")
		return
	end
	if offer then
		if name == "right" then
			accept_call()
		elseif name == "left" then
			record_dispatch(("DECLINED | %s"):format(offer.priority or "UNKNOWN"))
			offer = nil
			malice.notify("Dispatch: call declined.")
		elseif name == "up" then
			cycle_dispatch_offer(-1)
		elseif name == "down" then
			cycle_dispatch_offer(1)
		end
	end
end)

-- Radio monitor: L1 is the default push-to-talk key. The SDK exposes controller
-- button state and local sound playback, but not microphone capture or network voice.
malice.every(0.05, function()
	if call_screen_open then
		pad.take("circle", "l3", "triangle")
		transmitting = false
		radio_hud:set("")
		radio_hint:set("")
		call_screen_refresh()
		return
	end
	if patient_ui.open then
		pad.take("up", "down", "cross", "circle", "left")
		transmitting = false
		radio_hud:set("")
		radio_hint:set("")
		return
	end
	if radio_prompt_open then
		pad.take("up", "down", "cross", "circle", "right")
		transmitting = false
		radio_hud:set("")
		radio_hint:set("")
		return
	end
	if ems_ui_open then
		pad.take("l1", "up", "down", "left", "right", "cross", "circle", "l3")
		transmitting = false
		radio_hud:set("")
		radio_hint:set("")
		return
	end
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

malice.every(30, function()
	if not on_duty or not incident or not alive(incident.ped)
		or (incident.stage ~= "En route" and incident.stage ~= "Transporting") then
		last_eta_voice_bucket = nil
		return
	end
	local eta = estimate_call_eta()
	if eta and eta >= 1 and eta <= 5
		and (last_eta_voice_bucket == nil or eta < last_eta_voice_bucket) then
		last_eta_voice_bucket = eta
		play_voice_clip(("eta_%d.wav"):format(eta))
	end
end)

-- Automatic dispatch polling: only offer real nearby injured NPCs, never fabricate a patient.
-- Keep dispatch offers from hanging forever; keep unit status and counters current.
malice.every(1, function()
	if on_duty and status_index == 1 and not incident and not offer and malice.now() >= next_dispatch_at then
		next_dispatch_at = malice.now() + math.random(30, 60)
		if #injured_people(250) > 0 then request_call() end
	end
	if offer and malice.now() > offer.expires then
		record_dispatch(("EXPIRED | %s"):format(offer.priority or "UNKNOWN"))
		offer = nil
		malice.notify("Dispatch: offer expired.")
	end
	for ped in pairs(patient_records) do
		if not malice.exists(ped) then patient_records[ped] = nil end
	end
	if incident and alive(incident.ped) then
		local record = patient_records[incident.ped]
		if record and record.bleeding and record.bleed_next_tick and malice.now() >= record.bleed_next_tick then
			local hp, max_hp = health_of(incident.ped)
			if hp and hp > 1 then
				local reduced = math.max(1, hp - math.max(1, math.floor(max_hp * 0.025)))
				game.SET_ENTITY_HEALTH(incident.ped, reduced, malice.me(), false, false)
				record.bleed_next_tick = malice.now() + 8
				record.health = reduced
				record.condition = reduced / max_hp <= 0.25 and "CRITICAL" or "DETERIORATING"
				patient_records[incident.ped] = record
				malice.notify("EMS ALERT: patient condition deteriorating from simulated blood loss.")
			else
				record.bleed_next_tick = malice.now() + 8
			end
		end
	end
	reconcile_hospital_beds()
	for _, admitted_patient in ipairs(hospital_beds) do
		if admitted_patient and alive(admitted_patient) then
			local hp, max_hp = health_of(admitted_patient)
			if hp and max_hp > 0 then
				local ratio = hp / max_hp
				local tier = ratio <= 0.25 and "CRITICAL" or ratio <= 0.50 and "URGENT" or ratio <= 0.75 and "ROUTINE" or "STABLE"
				local rank = ratio <= 0.25 and 4 or ratio <= 0.50 and 3 or ratio <= 0.75 and 2 or 1
				local record = patient_records[admitted_patient] or {}
				if record.last_monitor_rank and rank > record.last_monitor_rank then
					malice.notify("ED ALERT: admitted patient deteriorating | %s | %d/%d HP.", tier, hp, max_hp)
					record_hospital_event(admitted_patient, "CONDITION WORSENED", ("%s | %d/%d HP"):format(tier, hp, max_hp))
				end
				record.last_monitor_rank = rank
				record.ed_condition = tier
				record.last_monitored_health = hp
				patient_records[admitted_patient] = record
			end
		end
	end
	update_hospital_beds_row()
	if hospital_patient and not alive(hospital_patient) then
		local deceased_patient = hospital_patient
		release_hospital_bed(deceased_patient)
		if hospital_patient_row and not hospital_patient then hospital_patient_row:set("Admitted patient unavailable") end
	end
	if incident and not alive(incident.ped) then
		remove_incident()
		if hospital_mark then hospital_mark:remove() hospital_mark = nil end
		hospital_destination = nil
		set_status(1)
		malice.notify("Dispatch: patient is no longer available. Incident closed.")
	end
	stats_row:set(("Shifts %d | Calls %d | Patients %d | Exams %d | Handoffs %d | Admissions %d | Discharges %d"):format(
		career.shifts, career.calls, career.patients, career.examinations, career.handoffs,
		career.admissions, career.discharges))
	supplies_row:set(("Trauma kits: %d | CPR kits: %d"):format(career.trauma_kits, career.cpr_kits))
end)

malice.on("unload", function()
	on_duty = false
	transmitting = false
	patient_loading_busy = false
	care_busy = false
	hospital_treatment_busy = false
	hospital_assessment_busy = false
	hospital_transfer_busy = false
	if hospital_patient then release_hospital_bed(hospital_patient) end
	hospital_patient = nil
	hospital_patient_bed = nil
	offer = nil
	remove_incident()
	remove_ambulance()
	if hospital_mark then hospital_mark:remove() hospital_mark = nil end
	hospital_destination = nil
	pad.take()
	ems_show(false)
	ems_panel:remove()
	ems_header:remove()
	ems_highlight:remove()
	ems_title:remove()
	ems_footer:remove()
	for _, row in ipairs(ems_rows) do row.name:remove(); row.value:remove() end
	for _, row in ipairs(call_screen_rows) do row:remove() end
	call_screen_panel:remove()
	call_screen_header:remove()
	call_screen_title:remove()
	call_screen_footer:remove()
	radio_hud:remove()
	radio_hint:remove()
	radio_prompt_panel:remove()
	radio_prompt_header:remove()
	radio_prompt_title:remove()
	radio_prompt_footer:remove()
	for _, row in ipairs(radio_prompt_rows) do row:remove() end
	patient_ui.panel:remove()
	patient_ui.header:remove()
	patient_ui.title:remove()
	patient_ui.footer:remove()
	for _, row in ipairs(patient_ui.rows) do row:remove() end
	patient_ui.aim_hint:remove()
	patient_ui.monitor_panel:remove()
	patient_ui.monitor_header:remove()
	patient_ui.monitor_title:remove()
	for _, line in ipairs(patient_ui.monitor_lines) do line:remove() end
end)

malice.notify("Malice Medical loaded. X: EMS menu | L3 + Triangle: call details | D-pad Right: on-screen radio prompts | L1 + face: quick calls.")