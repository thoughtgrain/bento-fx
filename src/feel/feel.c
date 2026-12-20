//
//  feel.c
//  Feel (MIDI FX): the timing and touch of what you play. It tightens
//  playing onto the grid as you play it, or loosens a stiff sequence.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Grid holds each note until the next grid line, so what reaches the
//  instrument is in time. It can only make a note later, never earlier, so
//  Forgive decides about notes that were a little late already: within that
//  share of a grid step after a line, a note plays at once instead of
//  waiting for the next line.
//
//  Swing pushes every other grid line later (50% is straight). It moves
//  sequenced notes too, since they sit on those lines.
//
//  Loosen makes each note up to 30 ms late, at random. Vel Rand scatters the
//  velocities, and Vel Crv squeezes them toward a medium touch (left) or
//  spreads them apart (right). Chance lets only that share of the notes
//  through. Length, above zero, gives every note the same length: that many
//  grid steps (16ths with Grid off).
//
//  A note keeps its length: its note-off is as late as its note-on was.
//

#include "../tg_midi.h"

enum { kGrid, kForgive, kSwing, kLoosen, kVelRand, kVelCurve, kLength, kChance, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "grid",    "Grid",     0.0f,  5.0f,  3.0f,  mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "forgive", "Forgive",  0.0f,  0.5f,  0.25f, mp_unit_percent, mp_curve_linear },
	{ "swing",   "Swing",    0.5f,  0.75f, 0.5f,  mp_unit_percent, mp_curve_linear },
	{ "loosen",  "Loosen",   0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "velrand", "Vel Rand", 0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "velcrv",  "Vel Crv",  -1.0f, 1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "length",  "Length",   0.0f,  2.0f,  0.0f,  mp_unit_none,    mp_curve_linear },	// Grid steps; 0 = as played
	{ "chance",  "Chance",   0.0f,  1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
};

static const char* const k_grid_names[] = { "Off", "1/8", "1/8t", "1/16", "1/16t", "1/32" };
static const float k_grid_beats[] = { 0.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f };
static const char* const* const k_choices[kParamCount] = { k_grid_names, 0, 0, 0, 0, 0, 0, 0 };

#define kLoosenSeconds	0.03f

typedef struct
{
	tgm_pool	pool;
	tgm_keys	keys;
	unsigned	seed;
} feel_state;

static void feel_reset(void* state)
{
	feel_state* st = (feel_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
}

static void feel_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Feel 1.0.0");
	feel_reset(state);
}

// How long a note at `pos` (beats) waits for its grid line
static float grid_wait(double pos, float grid, float forgive, float swing)
{
	if (grid <= 0.0f)
		return 0.0f;
	double lines = pos / (double)grid;
	int index = mp_floor_int(lines);
	float into = (float)(lines - (double)index);			// 0..1 past line `index`
	// Odd lines sit later by the swing (as a share of a step)
	float late = (index & 1) ? swing : 0.0f, late_next = (index & 1) ? 0.0f : swing;
	if (into < late)
		return (late - into) * grid;						// Before this line's swung place: wait for it
	if (into - late <= forgive)
		return 0.0f;										// Just after it: close enough
	return (1.0f + late_next - into) * grid;				// Wait for the next line
}

static void feel_process(void* state, mp_note_block* blk)
{
	feel_state* st = (feel_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);
	float grid = k_grid_beats[tgm_choice(p[kGrid], 5u)];
	float forgive = tgm_clampf(p[kForgive], 0.0f, 0.5f);
	float swing = 2.0f * (tgm_clampf(p[kSwing], 0.5f, 0.75f) - 0.5f);		// 0..0.5 of a step
	float fixed = tgm_clampf(p[kLength], 0.0f, 2.0f) * ((0.0f < grid) ? grid : 0.25f);
	unsigned at = 0;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON  ||  p[kChance] <= tgm_rnd(&st->seed))
			continue;

		float wait = grid_wait(tr->beat_pos + (double)offset * tr->beats_per_sample, grid, forgive, swing);
		wait += tgm_clampf(p[kLoosen], 0.0f, 1.0f) * tgm_rnd(&st->seed) * kLoosenSeconds * 48000.0f * bps;

		// Velocity: the curve around a medium touch (80), then the scatter
		float vel = (float)evt->velocity;
		float curve = tgm_clampf(p[kVelCurve], -1.0f, 1.0f);
		vel = 80.0f + (vel - 80.0f) * ((curve < 0.0f) ? 1.0f + curve : 1.0f + 1.5f * curve);
		vel += tgm_clampf(p[kVelRand], 0.0f, 1.0f) * 50.0f * (2.0f * tgm_rnd(&st->seed) - 1.0f);

		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		float len = (0.0f < fixed) ? fixed : src ? TGM_HELD : 0.25f;
		tgm_add(&st->pool, wait, len, evt->note, vel, evt->channel, evt->flags, (0.0f < fixed) ? 0u : src);
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_feel_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.feel", "Feel", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(feel_state),
	feel_init, feel_reset, feel_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_feel_desc);
