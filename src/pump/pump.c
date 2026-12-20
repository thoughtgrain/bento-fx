//
//  pump.c
//  Pump: the level ducks in time with the song and swells back, the sound
//  of a kick pushing everything else down, without needing the kick.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Every Rate the level drops by Depth and comes back up. Curve is how it
//  comes back: left is a quick dip and a fast recovery that's back at full
//  long before the next one (a tight pump), right a slow climb that only
//  just gets there (a long, breathing one). Offset moves the dip off the
//  beat, for when the thing it's making room for isn't on it.
//
//  Trig is what starts each dip: Grid, the song's clock (with the song
//  stopped it keeps its own time at the tempo); Notes, each note
//  the track plays (as an insert); or Touch, each press of the pad.
//
//  Lows, a latching button, ducks only what's below Split and leaves the
//  top alone, which makes room for a kick without the whole sound pumping.
//  Open, held, stops the ducking; Shut, held, holds it at the bottom.
//
//  The level moves smoothly (it takes 3 ms to drop), so it doesn't click.
//

#include "../tg_dsp.h"

enum { kDepth, kCurve, kRate, kOffset, kTrig, kSplit, kMix, kLows, kOpen, kShut, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth",  "Depth",  0.0f,  1.0f,   0.7f,   mp_unit_percent, mp_curve_linear },
	{ "curve",  "Curve",  0.0f,  1.0f,   0.5f,   mp_unit_percent, mp_curve_linear },
	{ "rate",   "Rate",   0.0f,  4.0f,   2.0f,   mp_unit_choice,  mp_curve_linear },	// 1/4
	{ "offset", "Offset", -0.5f, 0.5f,   0.0f,   mp_unit_percent, mp_curve_linear },
	{ "trig",   "Trig",   0.0f,  2.0f,   0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "split",  "Split",  60.0f, 1000.0f, 200.0f, mp_unit_hz,     mp_curve_exp },
	{ "mix",    "Mix",    0.0f,  1.0f,   1.0f,   mp_unit_percent, mp_curve_linear },
	TG_TOGGLE("lows", "Lows", 0.0f),
	TG_BUTTON("open", "Open"),
	TG_BUTTON("shut", "Shut"),
};

static const char* const k_rate_names[] = { "1 bar", "1/2", "1/4", "1/8", "1/16" };
static const float k_rate_beats[] = { 4.0f, 2.0f, 1.0f, 0.5f, 0.25f };
static const char* const k_trig_names[] = { "Grid", "Notes", "Touch" };
static const char* const* const k_choices[kParamCount] = { 0, 0, k_rate_names, 0, k_trig_names, 0, 0, 0, 0, 0 };
enum { trig_grid, trig_notes, trig_touch };

typedef struct
{
	float		sample_rate;
	float		phase;			// Notes and Touch: how far through the cycle, 0..1 (1: done, waiting)
	float		free;			// Grid, with the song stopped: its own cycle
	float		gain;			// The level now
	float		low[2];			// Lows: the part below Split
	float		mix;
	unsigned	engaged, primed;
} pump_state;

static void pump_reset(void* state)
{
	pump_state* st = (pump_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->phase = 1.0f;
	st->gain = 1.0f;
}

static void pump_init(void* state, const mp_init_info* info)
{
	((pump_state*)state)->sample_rate = info->sample_rate;
	pump_reset(state);
}

// How far down the level is, 0..1, at phase x of a cycle that recovers
// over the first `back` of it
static inline float pump_dip(float x, float back)
{
	float left = 1.0f - x / back;
	return (left <= 0.0f) ? 0.0f : left * left;
}

static void pump_process(void* state, const mp_fx_block* blk)
{
	pump_state* st = (pump_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	float depth = tg_clamp(p[kDepth], 0.0f, 1.0f);
	float back = 0.15f + 0.85f * tg_clamp(p[kCurve], 0.0f, 1.0f);
	float beats = k_rate_beats[tg_choice(p[kRate]) < 5u ? tg_choice(p[kRate]) : 4u];
	unsigned trig = tg_choice(p[kTrig]);
	if (trig_touch < trig)
		trig = trig_touch;
	unsigned open = tg_on(p[kOpen]), shut = tg_on(p[kShut]), lows = tg_on(p[kLows]);

	// The cycle: the song's (Grid), or one that a note or a press starts
	double bps = (0.0 < tr->beats_per_sample) ? tr->beats_per_sample : 120.0 / (60.0 * (double)sr);
	float step = (float)(bps / (double)beats);
	float phase = st->phase;
	if (trig == trig_grid  &&  tr->playing)
	{
		double turns = tr->beat_pos / (double)beats - (double)tg_clamp(p[kOffset], -0.5f, 0.5f);
		phase = (float)(turns - floor(turns));
	}
	else if (trig == trig_grid)
		phase = st->free;			// Stopped: it keeps its own time, at the tempo
	else if ((trig == trig_notes  &&  tg_note_on(blk))  ||  (trig == trig_touch  &&  blk->engaged  &&  !st->engaged))
		phase = 0.0f;
	st->engaged = blk->engaged;

	float split_c = tg_onepole_coef(p[kSplit], sr);
	float move = tg_ms_coef(1.0f, sr);			// The level reaches where it's going in about 3 ms
	float mix_to = tg_clamp(p[kMix], 0.0f, 1.0f);
	if (!st->primed)
		st->mix = mix_to;
	float mix = st->mix, mix_step = (mix_to - mix) / (float)frames;
	st->primed = 1;
	float gain = st->gain, low_l = st->low[0], low_r = st->low[1];

	for (unsigned i = 0; i < frames; i++)
	{
		float want = shut ? 1.0f - depth : open ? 1.0f : 1.0f - depth * pump_dip(phase, back);
		gain += (want - gain) * move;
		phase += step;
		if (1.0f <= phase)
			phase = (trig == trig_grid) ? phase - 1.0f : 1.0f;

		float in_l = blk->in_l[i], in_r = blk->in_r[i];
		low_l += (in_l - low_l) * split_c;
		low_r += (in_r - low_r) * split_c;
		mix += mix_step;
		float g = 1.0f + (gain - 1.0f) * mix;
		// Lows: only what's below Split is turned down
		blk->out_l[i] = lows ? in_l + low_l * (g - 1.0f) : in_l * g;
		blk->out_r[i] = lows ? in_r + low_r * (g - 1.0f) : in_r * g;
	}

	if (trig == trig_grid)
		st->free = phase;
	else
		st->phase = phase;
	st->gain = gain;
	st->low[0] = tg_flush(low_l);
	st->low[1] = tg_flush(low_r);
	st->mix = mix_to;
}

const mp_fx_desc mp_pump_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.pump", "Pump", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kDepth, kCurve,
	sizeof(pump_state), 0,
	pump_init, pump_reset, pump_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_pump_desc);
