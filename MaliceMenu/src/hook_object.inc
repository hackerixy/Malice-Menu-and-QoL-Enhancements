/* Object Spooner, Game Mods and No clip. Included by hooks.c after hook_guard.inc.
 * Objects are made the way v0.7 made them (its FUN_001af752): fill a creation
 * request, hand it to the engine's object queue, wait for the entity id. The
 * addresses are 100% body matches, confirmed through native 0x5E25DF8A99A4AFA9. */
#define OB_SUBMIT PN(0x17a1cb0)
#define OB_SCRIPT_ID PN(0x141750)
#define OB_MANAGER PN(0xd61ba00)
#define OB_POOL PN(0xdc08000)
#define ON_SET_COORDS PN(0x6a8b640)
#define ON_SET_ROTATION PN(0x6a829d0)
#define ON_SET_COLLISION PN(0x6a843e0)
#define ON_FREEZE PN(0x6a85ba0)
#define ON_SET_VELOCITY PN(0x6a82dd0)
#define ON_TO_GROUND PN(0x6b3a5c0)
#define ON_TIME_SCALE PN(0x6ae6420)
#define ON_HAS_GRAVITY PN(0x6a85370)
#define ON_FORCE PN(0x6a837a0)

#define OBJECTS 40
#define OBJECT_ROWS ((int)(sizeof kObjects / sizeof kObjects[0]))

typedef struct Spooned {
	Entity e;
	int row;
	bool frozen;
} Spooned;
static Spooned s_obj[OBJECTS];
static int s_objN;

/* Degrees, 0 along +y and growing anticlockwise, as the game counts headings. */
static float heading_of(float x, float y)
{
	float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
	if (ax + ay < 0.0001f) return 0;
	bool steep = ax > ay;
	float t = steep ? ay / ax : ax / ay, t2 = t * t;
	float a = t * (57.2957795f - t2 * (18.7356f - t2 * (9.4538f - t2 * 3.0140f)));
	if (steep) a = 90.0f - a;
	if (y < 0) a = 180.0f - a;
	return x > 0 ? -a : a;
}
static void entity_coords(Entity e, const float* p)
{
	uint64_t args[8] = {e.slot[0], e.slot[1], pair_xy(p[0], p[1]), nat_float(p[2]), 1, 1, 0, nat_float(-1.0f)};
	nat_call(ON_SET_COORDS, args, 8);
}
static void entity_rotation(Entity e, float pitch, float yaw)
{
	uint64_t args[6] = {e.slot[0], e.slot[1], pair_xy(pitch, 0), nat_float(yaw), 2, 1};
	nat_call(ON_SET_ROTATION, args, 6);
}
static void entity_collision(Entity e, bool on)
{
	nat5(ON_SET_COLLISION, e.slot[0], e.slot[1], on, on, 0);
}
/* The spot in front of the player that Distance and Height describe. */
static float object_spot(intptr_t me, float* p)
{
	const float* f = (const float*)(me + 0x50);
	float n = esp_sqrt(f[0] * f[0] + f[1] * f[1]);
	float x = n > 0.01f ? f[0] / n : 0.0f, y = n > 0.01f ? f[1] / n : 1.0f;
	ped_world(me, p);
	p[0] += x * (float)g_obDist;
	p[1] += y * (float)g_obDist;
	p[2] += (float)g_obHeight * 0.1f - 1.0f;
	return heading_of(x, y);
}
static intptr_t object_resolve(Entity* e)
{
	intptr_t object = veh_resolve(e);
	uint8_t type = object ? *(uint8_t*)(object + 0x30) : 0;
	return object && type != 2 && type != 3 ? object : 0;
}

/* Nearest object of a model around a point, leaving out the ones in skip. */
static __attribute__((minsize)) intptr_t object_find(uint64_t hash, const float* at, float range, const intptr_t* skip, int skips)
{
	uint8_t* pool = *(uint8_t**)(uintptr_t)OB_POOL;
	if (!pool) return 0;
	uint8_t* base = *(uint8_t**)pool;
	uint32_t stride = *(uint32_t*)(pool + 8), capacity = *(uint32_t*)(pool + 0xc), live = *(uint32_t*)(pool + 0x28);
	uint32_t* slots = *(uint32_t**)(pool + 0x20);
	if (!base || !slots || !live || capacity >= 0x40000) return 0;
	intptr_t best = 0;
	float near = range * range;
	for (uint32_t i = 0; i < capacity; ++i) {
		if (~slots[i] & live) continue;
		intptr_t object = (intptr_t)(base + (uintptr_t)stride * i);
		uint8_t* model = *(uint8_t**)(object + 0x20);
		if (!model || *(uint64_t*)(model + 0x60) != hash) continue;
		bool skipped = false;
		for (int k = 0; k < skips; ++k) skipped |= skip[k] == object;
		if (skipped) continue;
		float p[3];
		ped_world(object, p);
		float x = p[0] - at[0], y = p[1] - at[1], d = x * x + y * y;
		if (d < near) {
			near = d;
			best = object;
		}
	}
	return best;
}

typedef struct ObjectCallbacks {
	uint64_t none[16];
} ObjectCallbacks;

static __attribute__((minsize)) int object_submit(uint64_t hash, const float* at, float fx, float fy, void* out)
{
	static _Alignas(32) uint8_t r[0x100];
	static _Alignas(16) uint8_t none[16];
	uintptr_t manager = *(uintptr_t*)(uintptr_t)OB_MANAGER;
	if (!manager || *(uint32_t*)(manager + 0x18) == *(uint32_t*)(manager + 0x1c)) return -2; /* queue full */
	memset(r, 0, sizeof r);
	memset(none, 0, sizeof none);
	const float matrix[16] = {fy, -fx, 0, 0, fx, fy, 0, 0, 0, 0, 1, 0, at[0], at[1], at[2], 0};
	memcpy(r + 0x10, matrix, sizeof matrix);
	r[0x50] = 2;
	*(uint32_t*)(r + 0x54) = 0x3fffff;
	*(uint32_t*)(r + 0x58) = 0xffffffff;
	*(uint32_t*)(r + 0x5c) = 0x3fffff;
	*(uint64_t*)(r + 0x60) = hash;
	*(uint32_t*)(r + 0x68) = 0x1ffff;
	*(uint32_t*)(r + 0x70) = 5;
	*(float*)(r + 0x78) = 1.0f;
	uint32_t id = 0;
	((void (*)(uint32_t*))OB_SCRIPT_ID)(&id);
	*(uint32_t*)(r + 0x7c) = id;
	memset(r + 0x88, 0xff, 16);
	*(uint64_t*)(r + 0x98) = UINT64_C(0xdffffffff);
	*(uint16_t*)(r + 0xa1) = 0x821;
	*(uint16_t*)(r + 0xb8) = 1;
	return ((int (*)(uintptr_t, void*, int, void*, void*, int, ObjectCallbacks))OB_SUBMIT)(manager, r, 0, none, out, 0,
	                                                                                       (ObjectCallbacks){{0}});
}


/* One serialized object request shared by the menu spooner and plugin host. */
typedef struct ObjectSpawnState {
	int phase, row, ticks, skips, owner, result;
	uint64_t hash;
	float at[3], fx, fy;
	uint32_t* out;
	intptr_t skip[8];
	Entity entity;
	bool cancel;
} ObjectSpawnState;
static ObjectSpawnState s_spawn;
static _Alignas(16) uint32_t s_spawn_out[16][8];
static unsigned s_spawn_next_out;

static __attribute__((minsize)) void object_heading_vector(float heading, float* fx, float* fy)
{
	const float pi = 3.14159265f, half = 1.57079633f;
	float a = -heading * 0.01745329252f;
	while (a > pi) a -= 2.0f * pi;
	while (a < -pi) a += 2.0f * pi;
	float sign = 1.0f;
	if (a > half) { a = pi - a; sign = -1.0f; }
	else if (a < -half) { a = -pi - a; sign = -1.0f; }
	float q = a * a, q2 = q * q;
	*fx = a * (1.0f - q / 6.0f + q2 / 120.0f - q2 * q / 5040.0f);
	*fy = sign * (1.0f - q / 2.0f + q2 / 24.0f - q2 * q / 720.0f);
}
__attribute__((minsize)) int plugin_object_make(uint64_t hash, const float* at, float heading)
{
	if (s_spawn.owner || s_spawn.phase || s_spawn.result) return 0;
	if (!(nat2(NATIVE_0xF848F103C6D37271, hash, 0) & 1)) return -1;
	s_spawn.hash = hash;
	memcpy(s_spawn.at, at, sizeof s_spawn.at);
	object_heading_vector(heading, &s_spawn.fx, &s_spawn.fy);
	s_spawn.phase = 1;
	s_spawn.owner = 2;
	s_spawn.ticks = s_spawn.skips = 0;
	s_spawn.result = 0;
	s_spawn.cancel = false;
	memset(&s_spawn.entity, 0, sizeof s_spawn.entity);
	nat2(NATIVE_REQUEST_MODEL, hash, 0);
	return 1;
}
__attribute__((minsize)) int plugin_object_made(uint64_t out[2])
{
	if (!s_spawn.result) return 0;
	int result = s_spawn.result;
	if (result > 0) {
		out[0] = s_spawn.entity.slot[0];
		out[1] = s_spawn.entity.slot[1];
	}
	s_spawn.result = 0;
	s_spawn.owner = 0;
	memset(&s_spawn.entity, 0, sizeof s_spawn.entity);
	return result;
}
__attribute__((minsize)) bool plugin_object_delete(const uint64_t id[2])
{
	Entity e = {{id[0], id[1]}};
	intptr_t body = object_resolve(&e);
	if (!body) return false;
	((void (*)(intptr_t))(uintptr_t)GAME_ENTITY_DELETE)(body);
	return true;
}
__attribute__((minsize)) void plugin_object_cancel(void)
{
	s_spawn.cancel = true;
	if (!s_spawn.phase) {
		if (s_spawn.result > 0) plugin_object_delete(s_spawn.entity.slot);
		s_spawn.result = 0;
		s_spawn.owner = 0;
	}
}

static char* text_append(char* out, const char* text)
{
	while ((*out = *text++)) ++out;
	return out;
}
static void object_label(void)
{
	char* end = g_obText;
	if (s_objN) {
		end = iapp(end, g_obSel);
		end = text_append(end, " of ");
		end = iapp(end, s_objN);
		end = text_append(end, ", ");
		text_append(end, kObjectText + kObjects[s_obj[g_obSel - 1].row].text_offset);
	} else
		text_append(end, "none yet");
	++g_rev;
}

static void object_spawn_tick(Entity me, intptr_t mine)
{
	ObjectSpawnState* s = &s_spawn;
	int request = g_obReq;
	g_obReq = 0;
	if (request) {
		if (s->phase || s->owner || s_objN >= OBJECTS || request > OBJECT_ROWS) {
			hook_sound(0xc9206cac);
		} else {
			s->row = request - 1;
			s->hash = kObjects[s->row].hash;
			if (!(nat2(NATIVE_0xF848F103C6D37271, s->hash, 0) & 1)) {
				++g_obFail;
				hook_sound(0xc9206cac);
			} else {
				s->owner = 1;
				s->phase = 1;
				s->ticks = s->skips = 0;
				s->cancel = false;
				nat2(NATIVE_REQUEST_MODEL, s->hash, 0);
			}
		}
	}
	if (!s->phase) return;
	if (s->owner == 2 && s->cancel && s->phase == 1) {
		nat2(NATIVE_0xD742B065B5269106, s->hash, 0);
		s->phase = 0;
		s->owner = 0;
		return;
	}
	(void)me;
	static uint32_t waited;
	if (!beat(&waited)) return;
	++s->ticks;
	if (s->phase == 1) {
		if (nat2(NATIVE_0x622A2E49ED7C4747, s->hash, 0) & 1) {
			if (s->owner == 1) {
				const float* f = (const float*)(mine + 0x50);
				float n = esp_sqrt(f[0] * f[0] + f[1] * f[1]);
				float yaw = object_spot(mine, s->at);
				s->at[2] += 0.5f;
				s->fx = n > 0.01f ? f[0] / n : 0.0f;
				s->fy = n > 0.01f ? f[1] / n : 1.0f;
				(void)yaw;
			}
			for (s->skips = 0; s->skips < 8; ++s->skips) {
				intptr_t old = object_find(s->hash, s->at, 1000.0f, s->skip, s->skips);
				if (!old) break;
				s->skip[s->skips] = old;
			}
			if (s->owner == 2 && s->skips == 8 && object_find(s->hash, s->at, 1000.0f, s->skip, s->skips)) goto failed;
			s->out = s_spawn_out[s_spawn_next_out++ & 15];
			memset(s->out, 0, sizeof s_spawn_out[0]);
			int sent = object_submit(s->hash, s->at, s->fx, s->fy, s->out);
			if (s->owner == 1) g_obSent = sent;
			if (sent >= 0) {
				s->phase = 2;
				s->ticks = 0;
				return;
			}
		} else if (s->ticks % 30 == 0)
			nat2(NATIVE_REQUEST_MODEL, s->hash, 0);
		if (s->ticks < 180) return;
	} else {
		intptr_t object = object_find(s->hash, s->at, 3.0f, s->skip, s->skips);
		if (object) {
			Entity made = {{0, 0}};
			((void (*)(intptr_t, uint64_t*, int))(uintptr_t)GAME_HANDLE_FROM_ENTITY)(object, made.slot, 2);
			if (object_resolve(&made)) {
				nat4(ON_TO_GROUND, made.slot[0], made.slot[1], 0, 0);
				nat2(NATIVE_0xD742B065B5269106, s->hash, 0);
				s->phase = 0;
				if (s->owner == 2) {
					if (s->cancel) {
						plugin_object_delete(made.slot);
						s->owner = 0;
					} else {
						s->entity = made;
						s->result = 1;
					}
				} else {
					Spooned* o = &s_obj[s_objN];
					*o = (Spooned){.row = s->row, .frozen = g_obFreeze != 0};
					o->e = made;
					if (o->frozen) ped3(ON_FREEZE, o->e, 1);
					g_obSel = ++s_objN;
					object_label();
					++g_obMade;
					g_obTicks = s->ticks;
					s->owner = 0;
					hook_sound(0x45021b6f);
				}
				return;
			}
		}
		if (s->ticks < 300) return;
	}
failed:
	nat2(NATIVE_0xD742B065B5269106, s->hash, 0);
	s->phase = 0;
	if (s->owner == 2) {
		if (s->cancel) s->owner = 0;
		else s->result = -1;
	} else {
		s->owner = 0;
		++g_obFail;
		hook_sound(0xc9206cac);
	}
}

static void object_drop(int index)
{
	intptr_t object = object_resolve(&s_obj[index].e);
	if (object) ((void (*)(intptr_t))(uintptr_t)GAME_ENTITY_DELETE)(object);
	for (int i = index; i + 1 < s_objN; ++i) s_obj[i] = s_obj[i + 1];
	--s_objN;
}

static void object_tick(void)
{
	static Entity held;
	static int shown = -1;
	Entity me = veh_player();
	intptr_t mine = veh_resolve(&me);
	if (!mine) return;
	object_spawn_tick(me, mine);

	int act = g_obAct;
	g_obAct = 0;
	if ((uint32_t)g_frame % 60 == 0)
		for (int i = s_objN - 1; i >= 0; --i)
			if (!object_resolve(&s_obj[i].e)) {
				object_drop(i);
				shown = -1;
			}
	int most = s_objN ? s_objN : 1;
	if (g_obSel < 1) g_obSel = 1;
	if (g_obSel > most) g_obSel = most;
	Spooned* o = s_objN ? &s_obj[g_obSel - 1] : 0;

	if (veh_valid(held) && (!g_obHold || !o || !same_ped(held, o->e))) {
		if (object_resolve(&held)) {
			bool frozen = false;
			for (int i = 0; i < s_objN; ++i)
				if (same_ped(s_obj[i].e, held)) frozen = s_obj[i].frozen;
			entity_collision(held, true);
			ped3(ON_FREEZE, held, frozen);
		}
		held = (Entity){{0, 0}};
	}
	if (act) {
		bool ok = o && object_resolve(&o->e);
		if (act == 1 && ok) {
			g_obHold = 0;
			nat4(ON_TO_GROUND, o->e.slot[0], o->e.slot[1], 0, 0);
		} else if (act == 2 && ok) {
			o->frozen = !o->frozen;
			ped3(ON_FREEZE, o->e, o->frozen);
		} else if (act == 3 && ok) {
			object_drop(g_obSel - 1);
			g_obHold = 0;
			held = (Entity){{0, 0}};
		} else if (act == 4) {
			ok = s_objN != 0;
			while (s_objN) object_drop(s_objN - 1);
			g_obHold = 0;
			held = (Entity){{0, 0}};
		} else if (act == 5 && ok) {
			g_obReq = o->row + 1;
		}
		if (g_obSel > s_objN) g_obSel = s_objN ? s_objN : 1;
		shown = -1;
		hook_sound(ok ? 0x45021b6f : 0xc9206cac);
	} else if (g_obHold && o && object_resolve(&o->e)) {
		float p[3], yaw = object_spot(mine, p);
		if (!veh_valid(held)) {
			held = o->e;
			entity_collision(held, false);
			ped3(ON_FREEZE, held, 1);
		}
		entity_coords(held, p);
		entity_rotation(held, (float)g_obTilt, yaw + (float)g_obTurn);
	}
	int now = s_objN * 100 + g_obSel;
	if (now != shown) {
		shown = now;
		object_label();
	}
}

static void noclip_tick(void)
{
	static Entity flying;
	static float at[3];
	static uint32_t landing;
	uint32_t now = (uint32_t)g_frame;
	Entity me = veh_player();
	/* only a few times: a mission may want to hold the player itself later on */
	if (landing && !g_pNoclip && now - landing < 40 && now % 10 == 0)
		player_let_go(me, 1u << HOLD_NO_COLLISION | (g_slFreeze ? 0 : 1u << HOLD_FROZEN));
	if (landing && now - landing > 300) {
		landing = 0;
		if (!STAYS_ALIVE && veh_resolve(&me)) holds_release(veh_resolve(&me), 1u << HOLD_INVINCIBLE, HOLD_BY_NATIVE);
	}
	if (!g_pNoclip && !veh_valid(flying)) return;
	Entity car = veh_valid(me) ? veh_current(me) : me;
	Entity want = veh_valid(car) ? car : me;
	if (veh_valid(flying) && (!g_pNoclip || !same_ped(flying, want))) {
		if (veh_resolve(&flying)) {
			entity_collision(flying, true);
			ped3(ON_FREEZE, flying, 0);
			nat4(ON_SET_VELOCITY, flying.slot[0], flying.slot[1], 0, 0);
		}
		player_let_go(me, 1u << HOLD_FROZEN | 1u << HOLD_NO_COLLISION);
		flying = (Entity){{0, 0}};
		landing = now | 1; /* no fall damage for a few seconds */
	}
	intptr_t object = veh_resolve(&want);
	if (!g_pNoclip || !object) return;
	float real[3];
	ped_world(object, real);
	float x = real[0] - at[0], y = real[1] - at[1], z = real[2] - at[2];
	if (!veh_valid(flying)) {
		flying = want;
		memcpy(at, real, sizeof at);
		entity_collision(flying, false);
		ped3(ON_FREEZE, flying, 1);
		ped3(NATIVE_SET_ENTITY_INVINCIBLE, me, 1);
		landing = 0;
	} else if (x * x + y * y + z * z > 25.0f)
		memcpy(at, real, sizeof at); /* teleported by something else */
	uint32_t frame = *(uint32_t*)(uintptr_t)GAME_FRAME_BUFFER_INDEX;
	if (frame >= 2) return;
	/* The camera matrix keeps the backward direction at +0x60. */
	const float* back = (const float*)((uintptr_t)GAME_CAMERA_FRAME_BASE + frame * 0x730 + 0x60);
	const float f[3] = {-back[0], -back[1], -back[2]};
	float level = esp_sqrt(f[0] * f[0] + f[1] * f[1]);
	if (!(level > 0.01f && level < 1.1f)) return;
	uint32_t stick = (uint32_t)g_padStick;
	float side = ((float)(stick & 255) - 128.0f) / 128.0f, ahead = (128.0f - (float)(stick >> 8 & 255)) / 128.0f;
	if (side * side < 0.03f) side = 0;
	if (ahead * ahead < 0.03f) ahead = 0;
	float step = (float)g_pNoclipSpeed * (1.0f / 6.0f);
	at[0] += (f[0] * ahead + f[1] / level * side) * step;
	at[1] += (f[1] * ahead - f[0] / level * side) * step;
	at[2] += f[2] * ahead * step;
	entity_coords(flying, at);
	entity_rotation(flying, 0, heading_of(f[0], f[1]));
}

static void game_mods_tick(void)
{
	static const float speed[5] = {1.0f, 0.75f, 0.5f, 0.25f, 0.1f};
	static int slowed;
	static Entity light;
	int want = g_gmSpeed;
	if (want || slowed) {
		nat1(ON_TIME_SCALE, nat_float(speed[(uint32_t)want < 5 ? want : 0]));
		slowed = want;
	}
	/* SET_GRAVITY_LEVEL only stores its number in this build; nothing reads it.
	 * So take the car's own gravity away and give a share back as a push down
	 * each tick (a mass-scaled push of K changes the speed by K m/s). */
	if (!g_gmGravity && !veh_valid(light)) return;
	Entity me = veh_player();
	Entity car = veh_valid(me) ? veh_current(me) : me;
	if (veh_valid(light) && (!g_gmGravity || !same_ped(light, car))) {
		if (veh_resolve(&light)) ped3(ON_HAS_GRAVITY, light, 1);
		light = (Entity){{0, 0}};
	}
	if (!g_gmGravity || !veh_resolve(&car)) return;
	if (!veh_valid(light)) {
		light = car;
		ped3(ON_HAS_GRAVITY, light, 0);
	}
	static const float share[4] = {1.0f, 0.4f, 0.15f, 0.0f};
	float down = share[g_gmGravity & 3] * 9.8f / 30.0f;
	if (down > 0) {
		uint64_t args[13] = {light.slot[0], light.slot[1], 1, 0, nat_float(-down), 0, 0, 0, 0, 1, 1, 0, 1};
		nat_call(ON_FORCE, args, 13);
	}
}
