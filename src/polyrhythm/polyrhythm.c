//
//  polyrhythm.c
//  Polyrhythm (MIDI FX): four rhythm generators at once, each with its own
//  length, so the pattern they make together takes a long time to come
//  round again.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Each lane is a Euclidean pattern: Hits pulses spread as evenly as
//  they'll go over Steps steps, turned round by Rotate, playing Note. All
//  four step together at Rate, but a lane with 16 steps and one with 7
//  only line up again after 112 steps. The four as they come (16, 12, 10
//  and 7 steps) repeat after 105 bars.
//
//  What it plays: each lane's Note, while the song plays (or with Free on,
//  all the time). On a drum track, set the four Notes to the pads you
//  want. Hold keys and the lanes play those instead, lowest key on lane 1
//  and so on round, for as long as they're held: a chord becomes a
//  polyrhythm.
//
//  Mute 1 to 4, latching buttons, silence a lane. Accent is how much
//  quieter a lane's other pulses are than the first of its cycle, and
//  Chance drops pulses at random. Hits at 0 turns a lane off.
//
//  The input notes themselves aren't played: they're what it plays with.
//

#include "../tg_midi.h"

#define kLanes	4u
enum { kHits1, kSteps1, kRotate1, kNote1, kLaneParams = 4,
	   kRate = kLanes * kLaneParams, kGate, kVel, kAccent, kChance, kMute1, kMute2, kMute3, kMute4, kFree, kParamCount };

#define LANE(n, hits, steps, note) \
	{ "h" #n, "Hits " #n,   0.0f, 16.0f,  hits,  mp_unit_int, mp_curve_linear }, \
	{ "s" #n, "Steps " #n,  1.0f, 16.0f,  steps, mp_unit_int, mp_curve_linear }, \
	{ "r" #n, "Rotate " #n, 0.0f, 15.0f,  0.0f,  mp_unit_int, mp_curve_linear }, \
	{ "n" #n, "Note " #n,   0.0f, 127.0f, note,  mp_unit_int, mp_curve_linear }

static const mp_param_desc k_params[kParamCount] =
{
	LANE(1, 4.0f, 16.0f, 60.0f),
	LANE(2, 3.0f, 12.0f, 64.0f),
	LANE(3, 3.0f, 10.0f, 67.0f),
	LANE(4, 2.0f, 7.0f,  72.0f),
	{ "rate",   "Rate",     0.0f, 12.0f,  3.0f,   mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "gate",   "Gate",     0.1f, 1.0f,   0.5f,   mp_unit_percent, mp_curve_linear },
	{ "vel",    "Velocity", 1.0f, 127.0f, 100.0f, mp_unit_int,     mp_curve_linear },
	{ "accent", "Accent",   0.0f, 1.0f,   0.3f,   mp_unit_percent, mp_curve_linear },
	{ "chance", "Chance",   0.0f, 1.0f,   1.0f,   mp_unit_percent, mp_curve_linear },
	{ "m1",     "Mute 1",   0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
	{ "m2",     "Mute 2",   0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
	{ "m3",     "Mute 3",   0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
	{ "m4",     "Mute 4",   0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
	{ "free",   "Free",     0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
};

static const char* const* const k_choices[kParamCount] = { [kRate] = k_tgm_div_names };

typedef struct
{
	tgm_pool		pool;
	mp_held_notes	held;
	mp_tick_counter	ticks;
	unsigned		seed;
} polyrhythm_state;

static void polyrhythm_reset(void* state)
{
	polyrhythm_state* st = (polyrhythm_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	mp_held_clear(&st->held);
	mp_ticks_reset(&st->ticks);
}

static void polyrhythm_init(void* state, const mp_init_info* info)
{
	polyrhythm_reset(state);
}

static void polyrhythm_process(void* state, mp_note_block* blk)
{
	polyrhythm_state* st = (polyrhythm_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);

	mp_held_update(&st->held, blk);
	unsigned char order[MP_MAX_HELD];
	unsigned held = mp_held_sorted(&st->held, order);

	float rate = tgm_div(p[kRate]);
	float len = tgm_clampf(p[kGate], 0.1f, 1.0f) * rate;
	unsigned short offsets[16];
	int index[16];
	unsigned ticks = mp_clock_ticks(tr, blk->frames, (double)rate, &st->ticks, offsets, index, 16);
	unsigned running = held  ||  tr->playing  ||  tgm_on(p[kFree]);

	for (unsigned k = 0; running  &&  k < ticks; k++)
		for (unsigned lane = 0; lane < kLanes; lane++)
		{
			const float* q = p + lane * kLaneParams;
			unsigned steps = tgm_choice(q[kSteps1], 16u), hits = tgm_choice(q[kHits1], 16u);
			if (steps == 0u)
				steps = 1u;
			if (steps < hits)
				hits = steps;
			if (tgm_on(p[kMute1 + lane]))
				continue;
			unsigned s = (unsigned)(((index[k] % (int)steps) + (int)steps) % (int)steps);
			unsigned turned = (s + steps - tgm_choice(q[kRotate1], 15u) % steps) % steps;
			if (hits <= (turned * hits) % steps  ||  p[kChance] <= tgm_rnd(&st->seed))
				continue;
			float level = (turned == 0u) ? 1.0f : 1.0f - 0.6f * tgm_clampf(p[kAccent], 0.0f, 1.0f);
			float when = (float)offsets[k] * bps;
			if (held)
			{
				unsigned h = order[lane % held];
				tgm_add(&st->pool, when, len, st->held.note[h], (float)st->held.velocity[h] * level, st->held.channel[h], 0, 0);
			}
			else
				tgm_add(&st->pool, when, len, tgm_int(q[kNote1]), p[kVel] * level, 0, 0, 0);
		}
	tgm_run(&st->pool, blk, 0, blk->frames, bps);
}

const mp_note_desc mp_polyrhythm_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.polyrhythm", "Polyrhythm", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(polyrhythm_state),
	polyrhythm_init, polyrhythm_reset, polyrhythm_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_polyrhythm_desc);
