/* People and cars for plugins: one at a time, made the same way as the bodyguards and the flung cars. */

/* 1 on its way, 0 busy with another one, -1 the game has no such person or car */
int thing_make(int kind, uint64_t model, const float at[3], float heading)
{
	if (s_thing.phase || s_thing.result) return 0;
	if (kind == 2) {
		int answer = plugin_object_make(model, at, heading);
		if (answer > 0) s_thing.kind = 2;
		return answer;
	}
	if (kind < 0 || kind > 1) return -1;
	if (!(nat2(NATIVE_0xF848F103C6D37271, model, 0) & 1) ||
	    !(nat2(car ? NATIVE_IS_MODEL_A_VEHICLE : NATIVE_IS_MODEL_A_PED, model, 0) & 1))
		return -1;
	s_thing.kind = kind;
	s_thing.drop = false;
	s_thing.model = model;
	memcpy(s_thing.at, at, sizeof s_thing.at);
	s_thing.heading = heading * 0.0174533f;
	s_thing.since = (uint32_t)g_frame;
	s_thing.got = (Entity){{0, 0}};
	s_thing.phase = 1;
	return 1;
}
/* 0 not yet, 1 there it is, -1 it could not be made */
int thing_made(uint64_t out[2])
{
	if (s_thing.kind == 2) {
		int result = plugin_object_made(out);
		if (result) s_thing.kind = 0;
		return result;
	}
	int result = s_thing.result;
	s_thing.result = 0;
	out[0] = s_thing.got.slot[0];
	out[1] = s_thing.got.slot[1];
	return result;
}
/* Nobody waits for it any more: it is taken out again as soon as it is there. */
void thing_cancel(void)
{
	if (s_thing.kind == 2) {
		plugin_object_cancel();
		s_thing.kind = 0;
		return;
	}
	s_thing.drop = true;
	if (!s_thing.phase && s_thing.result > 0) thing_delete(s_thing.got.slot);
	s_thing.result = 0;
}
bool things_busy(void)
{
	return s_thing.phase != 0;
}
/* Never you, nor the car you are in. */
bool thing_delete(const uint64_t id[2])
{
	Entity e = {{id[0], id[1]}}, me = veh_player();
	intptr_t body = veh_resolve(&e);
	if (!body || same_ped(e, me)) return false;
	int type = *(uint8_t*)(body + 0x30);
	if (type != 2 && type != 3) return plugin_object_delete(id);
	if (type == 2 && veh_valid(me) && same_ped(e, veh_current(me))) return false;
	((void (*)(intptr_t))(uintptr_t)GAME_ENTITY_DELETE)(body);
	return true;
}

static void thing_done(bool made)
{
	if (s_thing.kind == 1) nat2(NATIVE_0xD742B065B5269106, s_thing.model, 0);
	s_thing.phase = 0;
	if (made && s_thing.drop) {
		thing_delete(s_thing.got.slot);
		return;
	}
	if (s_thing.drop) return;
	if (made) nat4(GN_MISSION_ENTITY, s_thing.got.slot[0], s_thing.got.slot[1], 1, 1); /* the game leaves it alone */
	s_thing.result = made ? 1 : -1;
}
static void thing_person(void)
{
	if (s_thing.phase == 1) {
		if (s_making >= 0) return;
		s_thing.phase = 3;
	}
	int made = ped_maker(s_thing.model, s_thing.at, &s_thing.got);
	if (made) thing_done(made > 0 && veh_valid(s_thing.got));
}
static void thing_car(void)
{
	uint32_t past = (uint32_t)g_frame - s_thing.since;
	if (s_thing.phase == 1) {
		nat2(NATIVE_REQUEST_MODEL, s_thing.model, 0);
		s_thing.phase = 2;
		return;
	}
	if (s_thing.phase == 2) {
		if (!(nat2(NATIVE_0x622A2E49ED7C4747, s_thing.model, 0) & 1)) {
			if (past > 600) thing_done(false);
			return;
		}
		if (s_mk.phase || g_vsPhase) return; /* another car is just being made */
		s_mk.model = s_thing.model;
		memcpy(s_mk.at, s_thing.at, sizeof s_mk.at);
		s_mk.heading = s_thing.heading;
		s_mk.plug = true;
		s_mk.phase = 1;
		s_thing.since = (uint32_t)g_frame;
		s_thing.phase = 3;
		return;
	}
	bool made = false, failed = past > 240;
	if (s_mk.phase == 1)
		failed |= !car_make();
	else
		made = car_found();
	if (!made && !failed) return;
	s_mk.phase = 0;
	s_mk.plug = false;
	if (made) s_thing.got = s_mk.made;
	thing_done(made);
}
void things_tick(void)
{
	if (!s_thing.phase) return;
	if (s_thing.kind == 1)
		thing_car();
	else
		thing_person();
}
