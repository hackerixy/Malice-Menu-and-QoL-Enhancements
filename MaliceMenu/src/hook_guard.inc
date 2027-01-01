/* Bodyguard and Animations menus. The ped setup, combat settings and scenario
 * calls follow Kerosene (MIT, see THIRD-PARTY.txt); creating the ped is this
 * menu's own model changer path. Included by hooks.c after hook_player.inc. */
#define GN_IN_COMBAT PN(0x6a4bed0)
#define GN_SHOOT_RATE PN(0x6a4c5c0)
#define GN_COMBAT_RANGE PN(0x6a4d6d0)
#define GN_COMBAT_ABILITY PN(0x6a4de30)
#define GN_COMBAT_MOVEMENT PN(0x6a4e520)
#define GN_COMBAT_FLAG PN(0x6a4f0e0)
#define GN_TARGET_LOSS PN(0x6a4f7f0)
#define GN_MAX_HEALTH PN(0x6a89d70)
#define GN_MISSION_ENTITY PN(0x6a8cf50)
#define GN_DAMAGED_BY PN(0x6a91230)
#define GN_SIDE_DAMAGE PN(0x6a94eb0)
#define GN_LAW_ROLE PN(0x6ae0f10)
#define GN_ACCURACY PN(0x6b586c0)
#define GN_KEEP_TASK PN(0x6b588d0)
#define GN_GET_GROUP PN(0x6b5abf0)
#define GN_JOIN_GROUP PN(0x6b629a0)
#define GN_RAGDOLL_BLOCK PN(0x6b72a90)
#define GN_GET_SIDE PN(0x6b796b0)
#define GN_SET_SIDE PN(0x6b7afd0)
#define GN_GROUP_TELEPORT PN(0x6b801d0)
#define GN_IGNORE_EVENTS PN(0x6b81500)
#define GN_SET_HOME_SIDE PN(0x6b85930)
#define GN_COMBAT_PED PN(0x6c36a30)
#define GN_CLEAR_TASKS PN(0x6c38560)
#define GN_STAND_STILL PN(0x6c3cfa0)
#define GN_LEAVE_VEHICLE PN(0x6c488c0)
#define GN_CLEAR_TASKS_NOW PN(0x6c50f50)
#define GN_FOLLOW PN(0x6c571b0)
#define GN_SCENARIO PN(0x6c5db00)
#define GN_SET_WEAPON PN(0x6c9a7c0)
#define GN_SEAT_FREE PN(0x6cb36f0)
#define GN_SEAT_COUNT PN(0x6cc6e70)

#define GUARDS 7
#define SIDE_COP 0xa49e591cu

enum { G_IDLE, G_FOLLOW, G_FIGHT, G_HOLD, G_RIDE, G_ANIMATE };

typedef struct Guard {
	Entity ped, foe;
	int state, pace, gun; /* gun: weapon index still to be put in hand, -1 when done */
	uint32_t tasked, armed, died;
} Guard;
static Guard s_guard[GUARDS];

static const uint64_t kGuardModel[8][2] = {
    {UINT64_C(0x338c29cb996d7d58), UINT64_C(0x416be529f9324d33)}, /* private security */
    {UINT64_C(0x1db6838691f188b1), UINT64_C(0x624c16a7fc448480)}, /* female security */
    {UINT64_C(0x9840711075ae2dd8), UINT64_C(0xe4fc08f0ea154ed0)}, /* elite coast guard */
    {UINT64_C(0x0cf7d6e42b585a9f), UINT64_C(0xafc1af61fa615800)}, /* penthouse security */
    {UINT64_C(0xf63449a8e51db6a3), UINT64_C(0x3b0b638338d40714)}, /* bouncers */
    {UINT64_C(0x47a40fb31d871395), UINT64_C(0x3a978560bd62cde3)}, /* Guardia */
    {UINT64_C(0x47552309e06e00eb), UINT64_C(0x47552309e06e00eb)}, /* the hitman */
    {UINT64_C(0x93dc85e366c863a5), UINT64_C(0x93dc85e366c863a5)}, /* Valentina's bodyguard */
};
static const int8_t kGuardGun[8] = {36, 17, 22, 4, 49, 79, -1, -1};
/* x right, y forward, metres */
static const float kGuardSlot[GUARDS][2] = {{-1.4f, -1.2f}, {1.4f, -1.2f}, {-2.4f, -2.6f}, {2.4f, -2.6f},
                                            {0.0f, -3.0f},  {-3.4f, -0.2f}, {3.4f, -0.2f}};

static bool ped_dead(intptr_t object)
{
	uint8_t* states = *(uint8_t**)(uintptr_t)GAME_ENTITY_STATES;
	return states && (uint8_t)(states[*(uint32_t*)(object + 0x9c) & 0x1ffff] - 5) < 2;
}
/* +0x70 is only the position inside a 32 m map sector; the sector is at +0x7c. */
static void ped_world(intptr_t object, float* out)
{
	const float* at = (const float*)(object + 0x70);
	const int16_t* sector = (const int16_t*)(object + 0x7c);
	out[0] = at[0] + (float)sector[0] * 32.0f;
	out[1] = at[1] + (float)sector[1] * 32.0f;
	out[2] = at[2];
}
/* DELETE_PED only acts for the script that owns the ped, and this hook is not a
 * script: use the engine's own delete, as v0.7 and the vehicle spawner do. */
static void guard_delete(Entity ped)
{
	intptr_t object = veh_resolve(&ped);
	if (object && *(uint8_t*)(object + 0x30) == 3) ((void (*)(intptr_t))(uintptr_t)GAME_ENTITY_DELETE)(object);
}
static float ped_gap2(intptr_t a, intptr_t b)
{
	float p[3], q[3];
	ped_world(a, p);
	ped_world(b, q);
	float x = p[0] - q[0], y = p[1] - q[1], z = p[2] - q[2];
	return x * x + y * y + z * z;
}
static uint64_t pair_xy(float x, float y)
{
	return nat_float(x) | nat_float(y) << 32;
}
/* A point in the player's own frame: x right, y forward. */
static void guard_spot(intptr_t me, int slot, float* out)
{
	const float *right = (const float*)(me + 0x40), *ahead = (const float*)(me + 0x50);
	float at[3];
	ped_world(me, at);
	float x = kGuardSlot[slot][0], y = kGuardSlot[slot][1];
	out[0] = at[0] + right[0] * x + ahead[0] * y;
	out[1] = at[1] + right[1] * x + ahead[1] * y;
	out[2] = at[2];
}
static void guard_place(Entity ped, intptr_t me, int slot)
{
	float p[3];
	guard_spot(me, slot, p);
	uint64_t args[8] = {ped.slot[0], ped.slot[1], pair_xy(p[0], p[1]), nat_float(p[2])};
	nat_call(GAME_ENTITY_SET_POSITION, args, 8);
}

/* The game puts peds back on their model's own side now and then: repeated. */
static void guard_ours(Entity ped, Entity me)
{
	uint32_t side = (uint32_t)ped2(GN_GET_SIDE, me);
	ped3(GN_LAW_ROLE, ped, 0);
	if (side) {
		ped3(GN_SET_SIDE, ped, side);
		ped3(GN_SET_HOME_SIDE, ped, side);
		nat4(GN_SIDE_DAMAGE, ped.slot[0], ped.slot[1], 0, side);
	}
	NativeResult group = nat_result(GN_GET_GROUP, me.slot, 2);
	if (group.slot[0] | group.slot[1]) {
		nat4(GN_JOIN_GROUP, ped.slot[0], ped.slot[1], group.slot[0], group.slot[1]);
		nat5(GN_GROUP_TELEPORT, ped.slot[0], ped.slot[1], group.slot[0], group.slot[1], 0);
	}
	ped3(GN_IGNORE_EVENTS, ped, 1);
	ped3(GN_KEEP_TASK, ped, 1);
}

static void guard_health(Entity ped)
{
	uint32_t health = g_gdHealth == 0 ? 200 : g_gdHealth == 1 ? 400 : 800;
	bool god = g_gdHealth == 3;
	ped3(GN_MAX_HEALTH, ped, health);
	uint64_t args[7] = {ped.slot[0], ped.slot[1], health};
	nat_call(PN_SET_HEALTH, args, 7);
	ped3(NATIVE_SET_ENTITY_INVINCIBLE, ped, god);
	ped3(PN_SET_CAN_BE_DAMAGED, ped, !god);
}

static void guard_combat(Entity ped)
{
	/* Never flee, keep shooting, chase on foot; no arrests. */
	static const uint8_t on[] = {7, 17, 23, 38, 42, 43, 48, 50, 61, 75, 113, 115, 127};
	static const uint8_t off[] = {8, 13, 16, 19, 22, 25, 64, 65, 76, 90, 122, 123, 124, 144, 145, 161};
	ped3(GN_COMBAT_ABILITY, ped, 2);
	ped3(GN_COMBAT_MOVEMENT, ped, 2);
	ped3(GN_COMBAT_RANGE, ped, 2);
	ped3(GN_TARGET_LOSS, ped, 1);
	for (unsigned i = 0; i < sizeof on; ++i) nat4(GN_COMBAT_FLAG, ped.slot[0], ped.slot[1], on[i], 1);
	for (unsigned i = 0; i < sizeof off; ++i) nat4(GN_COMBAT_FLAG, ped.slot[0], ped.slot[1], off[i], 0);
	ped3(GN_ACCURACY, ped, 70);
	ped3(GN_SHOOT_RATE, ped, 400);
	ped3(GN_RAGDOLL_BLOCK, ped, 17);
	ped3(PN_KNOCKED_OFF, ped, 1);
}

static void guard_wield(Entity ped, uint32_t hash)
{
	uint64_t args[8] = {ped.slot[0], ped.slot[1], hash, 1};
	nat_call(GN_SET_WEAPON, args, 8);
}

static void guard_follow(Guard* g, Entity me, int slot, int pace)
{
	uint64_t args[14] = {g->ped.slot[0], g->ped.slot[1], me.slot[0], me.slot[1],
	                     pair_xy(kGuardSlot[slot][0], kGuardSlot[slot][1]), 0, nat_float((float)pace),
	                     UINT32_MAX, nat_float(0.75f), 1};
	nat_call(GN_FOLLOW, args, 14);
	g->state = G_FOLLOW;
	g->pace = pace;
	g->tasked = (uint32_t)g_frame;
}

static int guard_index(Entity ped)
{
	for (int i = 0; i < GUARDS; ++i)
		if (veh_valid(s_guard[i].ped) && same_ped(s_guard[i].ped, ped)) return i;
	return -1;
}

/* Everyone fighting you or a guard, or that you hurt. A slice of the pool per
 * call, so a crowded street never costs much in one frame. */
#define FOES 12
static Entity s_foe[FOES];
static void guard_find_foes(Entity me, intptr_t mine)
{
	static uint32_t next;
	uint8_t* pool = *(uint8_t**)(uintptr_t)GAME_PED_POOL;
	if (!pool) return;
	uint32_t capacity = *(uint32_t*)(pool + 0xc), stride = *(uint32_t*)(pool + 8);
	uint32_t* slots = *(uint32_t**)(pool + 0x20);
	uint8_t* base = *(uint8_t**)pool;
	if (capacity - 1 >= 0xfff || !slots || !base) return;
	int asked = 0;
	for (uint32_t n = 0; n < 128 && n < capacity && asked < 8; ++n) {
		uint32_t i = next++ % capacity;
		if (~slots[i] & 0x1ffff) continue;
		intptr_t ped = (intptr_t)(base + (uintptr_t)stride * i);
		if (ped == mine || !*(uint8_t**)(ped + 0x20) || ped_dead(ped) || ped_gap2(ped, mine) > 70.0f * 70.0f) continue;
		Entity handle = {{0, 0}};
		((void (*)(intptr_t, uint64_t*, int))(uintptr_t)GAME_HANDLE_FROM_ENTITY)(ped, handle.slot, 2);
		if (!veh_valid(handle) || guard_index(handle) >= 0) continue;
		int free = -1;
		bool known = false;
		for (int k = 0; k < FOES; ++k) {
			if (!veh_valid(s_foe[k]))
				free = k;
			else if (same_ped(s_foe[k], handle))
				known = true;
		}
		if (known || free < 0) continue;
		++asked;
		bool hostile = nat4(GN_IN_COMBAT, handle.slot[0], handle.slot[1], me.slot[0], me.slot[1]) & 1;
		if (!hostile) hostile = nat6(GN_DAMAGED_BY, handle.slot[0], handle.slot[1], me.slot[0], me.slot[1], 1, 0) & 1;
		for (int k = 0; k < GUARDS && !hostile; ++k)
			if (veh_valid(s_guard[k].ped))
				hostile = nat4(GN_IN_COMBAT, handle.slot[0], handle.slot[1], s_guard[k].ped.slot[0],
				               s_guard[k].ped.slot[1]) & 1;
		if (hostile) s_foe[free] = handle;
	}
}

static void guard_think(int slot, Entity me, intptr_t mine, Entity car)
{
	Guard* g = &s_guard[slot];
	uint32_t now = (uint32_t)g_frame;
	intptr_t body = veh_resolve(&g->ped);
	if (!body) {
		*g = (Guard){0};
		return;
	}
	if (ped_dead(body)) {
		if (!g->died) g->died = now | 1;
		if (now - g->died > 900) {
			guard_delete(g->ped);
			*g = (Guard){0};
		}
		return;
	}
	if (g->gun >= 0) {
		uint32_t hash = kWeapons[g->gun].hash;
		if (weapon_owned(g->ped, hash)) {
			weapon_refill(g->ped, hash);
			guard_wield(g->ped, hash);
			g->gun = -1;
			++g_gdArmed;
		} else if (now - g->armed > 300)
			g->gun = -1;
	}

	Entity own = veh_current(g->ped);
	float gap = ped_gap2(body, mine);
	if (veh_valid(car)) {
		if (g_gdRide && !same_ped(own, car) && gap < 60.0f * 60.0f) {
			int seats = (int)ped2(GN_SEAT_COUNT, car);
			for (int seat = 0; seat < seats && seat < 16; ++seat) {
				if (!(ped3(GN_SEAT_FREE, car, (uint32_t)seat) & 1)) continue;
				uint64_t args[5] = {g->ped.slot[0], g->ped.slot[1], car.slot[0], car.slot[1], (uint32_t)seat};
				nat_call(NATIVE_0x61E3F9C208A4F29D, args, 5);
				g->state = G_RIDE;
				return;
			}
		}
	} else if (veh_valid(own)) {
		if (g->state == G_RIDE || now - g->tasked > 240) {
			nat4(GN_LEAVE_VEHICLE, g->ped.slot[0], g->ped.slot[1], 0, 0);
			g->state = G_IDLE;
			g->tasked = now;
		}
		return;
	}

	int best = -1;
	float best_gap = 0;
	if (g_gdFight)
		for (int k = 0; k < FOES; ++k) {
			intptr_t foe = veh_resolve(&s_foe[k]);
			if (!foe) continue;
			float d = ped_gap2(foe, body);
			if (best < 0 || d < best_gap) {
				best = k;
				best_gap = d;
			}
		}
	if (best >= 0 && gap < 80.0f * 80.0f) {
		if (g->state != G_FIGHT || !same_ped(g->foe, s_foe[best]) || now - g->tasked > 600) {
			g->foe = s_foe[best];
			uint64_t args[8] = {g->ped.slot[0], g->ped.slot[1], g->foe.slot[0], g->foe.slot[1]};
			nat_call(GN_COMBAT_PED, args, 8);
			g->state = G_FIGHT;
			g->tasked = now;
		}
		return;
	}
	if (g->state == G_FIGHT) {
		nat4(GN_CLEAR_TASKS, g->ped.slot[0], g->ped.slot[1], 0, 0);
		g->state = G_IDLE;
	}
	if (veh_valid(own) || g->state == G_ANIMATE) return;
	if (g_gdHold) {
		if (g->state != G_HOLD) {
			nat4(GN_CLEAR_TASKS, g->ped.slot[0], g->ped.slot[1], 0, 0);
			ped3(GN_STAND_STILL, g->ped, UINT32_MAX);
			g->state = G_HOLD;
		}
		return;
	}
	if (gap > 70.0f * 70.0f && !veh_valid(car)) {
		guard_place(g->ped, mine, slot);
		g->state = G_IDLE;
	}
	int pace = gap > 12.0f * 12.0f ? 3 : gap > 5.0f * 5.0f ? 2 : 1;
	if (g->state != G_FOLLOW || (pace > g->pace && now - g->tasked > 30) || (pace != g->pace && now - g->tasked > 90) ||
	    now - g->tasked > 900)
		guard_follow(g, me, slot, pace);
}

static int s_making = -1; /* the guard on its way in */
/* A person or car a plugin asked for (hook_things.inc); people are made one at a time, like the guards. */
static struct {
	int phase; /* 1 waits for its turn, 2 its model is on the way, 3 being made */
	int kind;
	bool drop;
	uint64_t model;
	float at[3], heading;
	uint32_t since;
	Entity got;
	int result;
} s_thing;
static void guard_tick(void)
{
	Entity me = veh_player();
	intptr_t mine = veh_resolve(&me);
	if (!mine) return;
	uint32_t now = (uint32_t)g_frame;

	int request = g_gdReq;
	g_gdReq = 0;
	if (request == 1) {
		int free = -1;
		for (int i = GUARDS - 1; i >= 0; --i)
			if (!veh_valid(s_guard[i].ped)) free = i;
		if (s_making >= 0 || free < 0)
			hook_sound(0xc9206cac);
		else
			s_making = free;
	} else if (request == 2) {
		for (int i = 0; i < GUARDS; ++i) {
			if (veh_valid(s_guard[i].ped)) guard_delete(s_guard[i].ped);
			s_guard[i] = (Guard){0};
		}
		hook_sound(0x45021b6f);
	} else if (request == 3) {
		for (int i = 0; i < GUARDS; ++i) {
			if (!veh_resolve(&s_guard[i].ped)) continue;
			Entity own = veh_current(s_guard[i].ped);
			if (veh_valid(own)) continue;
			guard_place(s_guard[i].ped, mine, i);
			s_guard[i].state = G_IDLE;
		}
		hook_sound(0x45021b6f);
	}

	if (s_making >= 0 && !(s_thing.phase == 3 && s_thing.kind == 0)) {
		static uint64_t model;
		static int gun;
		if (!model) {
			model = kGuardModel[g_gdModel & 7][s_making & 1];
			gun = kGuardGun[g_gdGun & 7];
		}
		float at[3];
		guard_spot(mine, s_making, at);
		Entity ped = {{0, 0}};
		int made = ped_maker(model, at, &ped);
		if (made) {
			model = 0;
			if (made > 0 && veh_valid(ped) && (uint32_t)ped2(GN_GET_SIDE, ped) == SIDE_COP) {
				/* Police models turn on you whatever side they are put on. */
				guard_delete(ped);
				made = -1;
			}
			if (made > 0 && veh_valid(ped)) {
				nat4(GN_MISSION_ENTITY, ped.slot[0], ped.slot[1], 1, 1);
				guard_ours(ped, me);
				guard_combat(ped);
				guard_health(ped);
				nat4(GN_CLEAR_TASKS_NOW, ped.slot[0], ped.slot[1], 0, 0);
				s_guard[s_making] = (Guard){.ped = ped, .gun = gun, .armed = now};
				if (gun >= 0) weapon_add(ped, kWeapons[gun].hash, 0, 0, UINT64_C(0x100000001));
				++g_gdMade;
				hook_sound(0x45021b6f);
			} else {
				++g_gdFail;
				hook_sound(0xc9206cac);
			}
			s_making = -1;
		}
	}

	int alive = 0;
	for (int i = 0; i < GUARDS; ++i) alive += veh_valid(s_guard[i].ped);
	if (!alive) {
		memset(s_foe, 0, sizeof s_foe);
		return;
	}
	static int health = -1;
	if (health != g_gdHealth) {
		health = g_gdHealth;
		for (int i = 0; i < GUARDS; ++i)
			if (veh_resolve(&s_guard[i].ped)) guard_health(s_guard[i].ped);
	}
	if (now % 2 == 0) {
		if (g_gdFight) guard_find_foes(me, mine);
		Entity* foe = &s_foe[now / 2 % FOES];
		intptr_t object = veh_resolve(foe);
		if (!g_gdFight || !object || ped_dead(object) || guard_index(*foe) >= 0 || same_ped(*foe, me) ||
		    ped_gap2(object, mine) > 90.0f * 90.0f)
			*foe = (Entity){{0, 0}};
	}
	int turn = (int)(now % 14);
	if (turn < GUARDS && veh_valid(s_guard[turn].ped)) guard_think(turn, me, mine, veh_current(me));
	uint32_t again = now % 180;
	if (again < GUARDS && veh_resolve(&s_guard[again].ped)) guard_ours(s_guard[again].ped, me);
}

static void anim_play(Entity ped, int index)
{
	nat4(GN_CLEAR_TASKS, ped.slot[0], ped.slot[1], 1, 0);
	if (index < 0) return;
	uint64_t args[8] = {ped.slot[0], ped.slot[1], kAnimList[index].hash, UINT32_MAX, g_anIntro != 0, 0,
	                    nat_float(-1.0f), 0};
	nat_call(GN_SCENARIO, args, 8);
}

/* g_anReq: 0 nothing, 1 stop, 2 + row of kAnimList */
static void anim_tick(void)
{
	int request = g_anReq;
	g_anReq = 0;
	if (!request) return;
	int index = request - 2;
	bool done = false;
	if (g_anWho != 1) {
		Entity me = veh_player();
		if (veh_resolve(&me) && !veh_valid(veh_current(me))) {
			anim_play(me, index);
			done = true;
		}
	}
	if (g_anWho)
		for (int i = 0; i < GUARDS; ++i) {
			Guard* g = &s_guard[i];
			intptr_t body = veh_resolve(&g->ped);
			if (!body || ped_dead(body) || veh_valid(veh_current(g->ped))) continue;
			anim_play(g->ped, index);
			g->state = index < 0 ? G_IDLE : G_ANIMATE;
			done = true;
		}
	hook_sound(done ? 0x45021b6f : 0xc9206cac);
}
