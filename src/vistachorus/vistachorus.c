//
//  vistachorus.c
//  Vista Chorus: a wide stereo chorus for subtle movement or a big
//  stereo image.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The input (high-passed first, so the low end stays centered and tight)
//  feeds one delay line. Three taps per side, 7 to 25 ms long, drift on
//  slow LFOs; the right side's LFOs run opposite to the left's. Width scales
//  the difference between the sides.
//

#include "../tg_dsp.h"

#define kLineFrames	2048u		// 42 ms
#define kVoices		3

enum { kDepth, kSpeed, kHPF, kWidth, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth", "Depth", 0.0f,  1.0f,    0.5f,  mp_unit_percent, mp_curve_linear },
	{ "speed", "Speed", 0.05f, 8.0f,    0.6f,  mp_unit_hz,      mp_curve_exp },
	{ "hpf",   "HPF",   20.0f, 2000.0f, 150.0f, mp_unit_hz,     mp_curve_exp },
	{ "width", "Width", 0.0f,  1.0f,    0.8f,  mp_unit_percent, mp_curve_linear },
	{ "mix",   "Mix",   0.0f,  1.0f,    0.5f,  mp_unit_percent, mp_curve_linear },
};

static const float k_centers[kVoices] = { 9.0f, 13.0f, 17.5f };		// ms
static const float k_rates[kVoices] = { 1.0f, 0.83f, 1.21f };		// Relative LFO speeds

typedef struct
{
	tg_line		line;
	float		sample_rate;
	unsigned	pos, filled;
	float		phase[kVoices];
	float		hp;
	tg_ramp		depth, width, mix;
	unsigned	primed;
} vistachorus_state;


static void vistachorus_reset(void* state)
{
	vistachorus_state* st = (vistachorus_state*)state;
	st->pos = st->filled = 0;
	for (unsigned v = 0; v < kVoices; v++)
		st->phase[v] = (float)v / (float)kVoices;
	st->hp = 0.0f;
	st->primed = 0;
}

static void vistachorus_init(void* state, const mp_init_info* info)
{
	vistachorus_state* st = (vistachorus_state*)state;
	tg_line_init(&st->line, (short*)info->buffer, kLineFrames);
	st->sample_rate = info->sample_rate;
	vistachorus_reset(state);
}

static void vistachorus_process(void* state, const mp_fx_block* blk)
{
	vistachorus_state* st = (vistachorus_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float ms = 0.001f * st->sample_rate;
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float inc = p[kSpeed] / st->sample_rate;

	tg_ramp_begin(&st->depth, p[kDepth], frames, st->primed);
	tg_ramp_begin(&st->width, p[kWidth], frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];
		float depth = tg_ramp_next(&st->depth);
		float width = tg_ramp_next(&st->width);
		float mix = tg_ramp_next(&st->mix);

		// The lows bypass the chorus
		float mono = 0.5f * (in_l + in_r);
		float low = mono - tg_hp1(&st->hp, mono, hp_coef);
		tg_line_write(&st->line, st->pos, mono - low);

		float wl = 0.0f, wr = 0.0f;
		for (unsigned v = 0; v < kVoices; v++)
		{
			float lfo = tg_sin1(st->phase[v]);
			float swing = depth * 6.0f * ms;		// Up to +-6 ms
			wl += tg_line_read(&st->line, st->pos, k_centers[v] * ms + swing * lfo, st->filled);
			wr += tg_line_read(&st->line, st->pos, k_centers[v] * ms - swing * lfo, st->filled);
			st->phase[v] = tg_wrap(st->phase[v] + inc * k_rates[v]);
		}
		// The voices drift apart, so they add in power, not in step
		wl *= 0.57735f;
		wr *= 0.57735f;

		// Width: from both sides the same (0) to fully separate (1)
		float mid = 0.5f * (wl + wr);
		float side = 0.5f * (wl - wr) * width;
		float out_l = low + mid + side;
		float out_r = low + mid - side;

		blk->out_l[i] = in_l + (out_l - in_l) * mix;
		blk->out_r[i] = in_r + (out_r - in_r) * mix;

		st->pos++;
		if (st->filled < kLineFrames)
			st->filled++;
	}

	tg_ramp_end(&st->depth, p[kDepth]);
	tg_ramp_end(&st->width, p[kWidth]);
	tg_ramp_end(&st->mix, p[kMix]);
	st->hp = tg_flush(st->hp);
}

const mp_fx_desc mp_vistachorus_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.vistachorus", "Vista Chorus", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kDepth, kSpeed,
	sizeof(vistachorus_state), kLineFrames * sizeof(short),
	vistachorus_init, vistachorus_reset, vistachorus_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_vistachorus_desc);
