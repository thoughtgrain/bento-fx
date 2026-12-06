//
//  tapewow.c
//  Tape Wow: an old tape machine. Pitch wobble, a narrowed frequency band
//  and hiss.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Wobble: a short delay whose length drifts, which bends the pitch. Speed 0
//  makes the drift wander at random; otherwise it's a steady wobble in Hz,
//  with a little slower drift mixed in. Stereo lets the two channels wobble
//  differently. The tone is a band from Base up by Width octaves. Noise is
//  added after Mix, so hiss stays even with Mix down.
//

#include "../tg_dsp.h"

#define kLineFrames	2048u		// 42 ms

enum { kSpeed, kDepth, kBase, kWidth, kNoise, kNoiseHPF, kStereo, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed",  "Speed",  0.0f,  10.0f,   1.2f,   mp_unit_hz,      mp_curve_linear },	// 0 = random
	{ "depth",  "Depth",  0.0f,  1.0f,    0.35f,  mp_unit_percent, mp_curve_linear },
	{ "base",   "Base",   20.0f, 1000.0f, 60.0f,  mp_unit_hz,      mp_curve_exp },
	{ "width",  "Width",  0.5f,  9.0f,    7.5f,   mp_unit_none,    mp_curve_linear },	// Octaves above Base
	{ "noise",  "Noise",  0.0f,  1.0f,    0.15f,  mp_unit_percent, mp_curve_linear },
	{ "nhpf",   "N.HPF",  50.0f, 8000.0f, 2000.0f, mp_unit_hz,     mp_curve_exp },
	{ "stereo", "Stereo", 0.0f,  1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	{ "mix",    "Mix",    0.0f,  1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
};

typedef struct
{
	tg_line		line[2];
	float		sample_rate;
	unsigned	pos, filled;
	unsigned	seed;
	float		phase[2];
	float		drift[2];		// Slow random drift, -1..1
	float		target[2];
	float		drift_left;		// Frames until a new drift target
	float		hp[2], lp[2], nhp[2];
	tg_ramp		mix, noise;
	unsigned	primed;
} tapewow_state;


static void tapewow_reset(void* state)
{
	tapewow_state* st = (tapewow_state*)state;
	tg_line l0 = st->line[0], l1 = st->line[1];
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->line[0] = l0;
	st->line[1] = l1;
	st->sample_rate = sr;
	st->seed = 0x13579BDFu;
	st->phase[1] = 0.25f;
}

static void tapewow_init(void* state, const mp_init_info* info)
{
	tapewow_state* st = (tapewow_state*)state;
	short* at = tg_line_init(&st->line[0], (short*)info->buffer, kLineFrames);
	tg_line_init(&st->line[1], at, kLineFrames);
	st->sample_rate = info->sample_rate;
	tapewow_reset(state);
}

static void tapewow_process(void* state, const mp_fx_block* blk)
{
	tapewow_state* st = (tapewow_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float ms = 0.001f * st->sample_rate;

	// Random drift: new targets every so often; faster when Speed is 0
	unsigned random = (p[kSpeed] < 0.05f);
	st->drift_left -= (float)frames;
	if (st->drift_left <= 0.0f)
	{
		for (unsigned c = 0; c < 2; c++)
			st->target[c] = tg_noise(&st->seed);
		st->drift_left = (random ? 0.15f : 0.6f) * st->sample_rate * (0.5f + 0.5f * (tg_noise(&st->seed) + 1.0f));
	}
	float drift_coef = (float)frames / ((random ? 0.12f : 0.5f) * st->sample_rate);

	float hp_coef = tg_onepole_coef(p[kBase], st->sample_rate);
	float lp_coef = tg_onepole_coef(p[kBase] * tg_exp2(p[kWidth]), st->sample_rate);
	float nhp_coef = tg_onepole_coef(p[kNoiseHPF], st->sample_rate);
	float inc = p[kSpeed] / st->sample_rate;

	// Delay swing: Depth up to 4 ms, about +-1.5% pitch at 1 Hz
	float swing = p[kDepth] * 4.0f * ms;
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	tg_ramp_begin(&st->noise, p[kNoise], frames, st->primed);
	st->primed = 1;

	float drift_step[2];
	for (unsigned c = 0; c < 2; c++)
	{
		// The right channel follows the left unless Stereo pulls it away
		float tgt = (c == 0) ? st->target[0] : st->target[0] + (st->target[1] - st->target[0]) * p[kStereo];
		drift_step[c] = (tgt - st->drift[c]) * tg_clamp(drift_coef, 0.0f, 1.0f) / (float)frames;
	}

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float out[2];
		float mix = tg_ramp_next(&st->mix);
		float nlev = tg_ramp_next(&st->noise);
		float n = tg_noise(&st->seed);

		for (unsigned c = 0; c < 2; c++)
		{
			tg_line_write(&st->line[c], st->pos, in[c]);
			st->drift[c] += drift_step[c];

			float wob = random ? st->drift[c] : 0.8f * tg_sin1(st->phase[c]) + 0.2f * st->drift[c];
			float d = 1.0f + swing * (1.0f + wob);
			float y = tg_line_read(&st->line[c], st->pos, d, st->filled);

			// The band: high-pass at Base, low-pass at the top
			y = tg_hp1(&st->hp[c], y, hp_coef);
			y = tg_lp1(&st->lp[c], y, lp_coef);

			float hiss = tg_hp1(&st->nhp[c], (c ? -n : n), nhp_coef) * nlev * 0.05f;
			out[c] = in[c] + (y - in[c]) * mix + hiss;
		}
		// Stereo also offsets the right wobble's phase
		st->phase[0] = tg_wrap(st->phase[0] + inc);
		st->phase[1] = tg_wrap(st->phase[0] + 0.25f * p[kStereo]);

		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];
		st->pos++;
		if (st->filled < kLineFrames)
			st->filled++;
	}

	tg_ramp_end(&st->mix, p[kMix]);
	tg_ramp_end(&st->noise, p[kNoise]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->hp[c] = tg_flush(st->hp[c]);
		st->lp[c] = tg_flush(st->lp[c]);
		st->nhp[c] = tg_flush(st->nhp[c]);
	}
}

const mp_fx_desc mp_tapewow_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.tapewow", "Tape Wow", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kDepth, kSpeed,
	sizeof(tapewow_state), 2u * kLineFrames * sizeof(short),
	tapewow_init, tapewow_reset, tapewow_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_tapewow_desc);
