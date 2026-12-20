//
//  ccmotion.c
//  CC Motion (MIDI FX): an LFO that sends a MIDI controller, pitch bend or
//  aftertouch to the track, in time with the song. Whatever the track has
//  mapped to that controller moves; on an external track it goes out over
//  MIDI. Notes pass straight through.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Dest picks what it sends: a controller (number CC), pitch bend, or
//  channel pressure. Shape, Rate, Depth and Center are the LFO: it swings
//  Depth either side of Center. S&H jumps to a new random value each cycle,
//  and Drift glides between them.
//
//  It follows the song's position, so the motion sits at the same place in
//  the bar every time. Retrig, a latching button, starts the cycle over on
//  every note instead, for a shape per note.
//
//  It sends a value only when it changes, once a block at most (about 375
//  times a second), on the channel of the last note played.
//

#include "../tg_midi.h"

enum { kDest, kCC, kShape, kRate, kDepth, kCenter, kRetrig, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "dest",   "Dest",   0.0f, 2.0f,   0.0f, mp_unit_choice,  mp_curve_linear },
	{ "cc",     "CC",     0.0f, 127.0f, 1.0f, mp_unit_int,     mp_curve_linear },	// Mod wheel
	{ "shape",  "Shape",  0.0f, 6.0f,   0.0f, mp_unit_choice,  mp_curve_linear },
	{ "rate",   "Rate",   0.0f, 7.0f,   3.0f, mp_unit_choice,  mp_curve_linear },	// 1 bar
	{ "depth",  "Depth",  0.0f, 1.0f,   0.5f, mp_unit_percent, mp_curve_linear },
	{ "center", "Center", 0.0f, 1.0f,   0.5f, mp_unit_percent, mp_curve_linear },
	{ "retrig", "Retrig", 0.0f, 1.0f,   0.0f, mp_unit_toggle,  mp_curve_linear },
};

static const char* const k_dest_names[] = { "CC", "Pitch Bend", "Pressure" };
static const char* const k_shape_names[] = { "Sine", "Triangle", "Ramp", "Saw", "Square", "S&H", "Drift" };
static const char* const k_rate_names[] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" };
static const float k_rate_beats[] = { 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f };
static const char* const* const k_choices[kParamCount] = { k_dest_names, 0, k_shape_names, k_rate_names, 0, 0, 0 };
enum { dest_cc, dest_bend, dest_pressure };
enum { shape_sine, shape_tri, shape_ramp, shape_saw, shape_square, shape_sh, shape_drift };

typedef struct
{
	double		origin;			// Retrig: the beat the cycle started on
	int			cycle;			// The cycle the random values are for
	float		held, next;		// S&H and Drift: this cycle's value and the next's
	unsigned	seed;
	int			sent;			// The last value sent, -1 for none
	unsigned	sent_as;		// ... and what as (the destination and CC number)
	unsigned	chan;
} ccmotion_state;

static void ccmotion_reset(void* state)
{
	ccmotion_state* st = (ccmotion_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	st->sent = -1;
	st->cycle = -0x7FFFFFFF;
}

static void ccmotion_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "CC Motion 1.0.0");
	ccmotion_reset(state);
}

// sin(2 pi x) for x in 0..1, near enough for a controller
static float sine1(float x)
{
	float y = 2.0f * x - 1.0f;
	y = 4.0f * y * (1.0f - ((y < 0.0f) ? -y : y));
	return -(0.225f * (y * ((y < 0.0f) ? -y : y) - y) + y);
}

static void ccmotion_process(void* state, mp_note_block* blk)
{
	ccmotion_state* st = (ccmotion_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		tgm_pass(blk, evt);
		if (evt->type == MP_NOTE_ON)
		{
			st->chan = evt->channel;
			if (tgm_on(p[kRetrig]))
				st->origin = tr->beat_pos + (double)tgm_offset(blk, evt) * tr->beats_per_sample;
		}
	}

	// Where in its cycle, at the start of this block
	double turns = (tr->beat_pos - (tgm_on(p[kRetrig]) ? st->origin : 0.0)) / (double)k_rate_beats[tgm_choice(p[kRate], 7u)];
	int cycle = mp_floor_int(turns);
	float x = (float)(turns - (double)cycle);
	if (cycle != st->cycle)
	{
		// A new cycle: Drift moves on to the next value, S&H jumps to it
		st->held = (cycle == st->cycle + 1) ? st->next : 2.0f * tgm_rnd(&st->seed) - 1.0f;
		st->next = 2.0f * tgm_rnd(&st->seed) - 1.0f;
		st->cycle = cycle;
	}

	float y;
	switch (tgm_choice(p[kShape], 6u))
	{
		case shape_sine:	y = sine1(x); break;
		case shape_tri:		y = (x < 0.5f) ? 4.0f * x - 1.0f : 3.0f - 4.0f * x; break;
		case shape_ramp:	y = 2.0f * x - 1.0f; break;
		case shape_saw:		y = 1.0f - 2.0f * x; break;
		case shape_square:	y = (x < 0.5f) ? 1.0f : -1.0f; break;
		case shape_sh:		y = st->held; break;
		default:			y = st->held + (st->next - st->held) * x * x * (3.0f - 2.0f * x); break;
	}
	float level = tgm_clampf(p[kCenter] + 0.5f * p[kDepth] * y, 0.0f, 1.0f);

	unsigned dest = tgm_choice(p[kDest], 2u), cc = tgm_choice(p[kCC], 127u);
	int value = (int)(level * ((dest == dest_bend) ? 16383.0f : 127.0f) + 0.5f);
	unsigned as = (dest << 8) | ((dest == dest_cc) ? cc : 0u) | (st->chan << 16);
	if (value == st->sent  &&  as == st->sent_as)
		return;
	unsigned ok = (dest == dest_cc) ? mp_cc_out(blk, 0, st->chan, cc, (unsigned)value)
				: mp_midi_out(blk, 0, st->chan, (dest == dest_bend) ? MP_MIDI_PITCH_BEND : MP_MIDI_CHANNEL_PRESSURE, 0, (unsigned)value);
	if (ok)
	{
		st->sent = value;
		st->sent_as = as;
	}
}

const mp_note_desc mp_ccmotion_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.ccmotion", "CC Motion", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(ccmotion_state),
	ccmotion_init, ccmotion_reset, ccmotion_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_MODULATION,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_ccmotion_desc);
