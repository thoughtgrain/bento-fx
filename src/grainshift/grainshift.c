//
//  grainshift.c
//  Grain Shift: a granular pitch shifter with an LFO on the pitch,
//  feedback for climbing or falling cascades, and filters on the wet sound.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Two read heads move through a delay line at the new speed, half a grain
//  apart. Each one fades in and out over its grain (a Hann window), and the
//  two windows add up to one, so a head always jumps back while it's silent.
//  Window sets the grain length: short is tight and buzzy, long is smooth
//  and smeared. Feedback sends the shifted sound back in, so each pass
//  shifts again.
//

#include "../tg_dsp.h"

#define kLineFrames		16384u		// 341 ms: room for a 200 ms grain at up to two octaves up

enum { kTune, kWindow, kFeedback, kModDepth, kHPF, kLPF, kModSpeed, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "tune",  "Tune",  -24.0f, 24.0f,    7.0f,     mp_unit_int,     mp_curve_linear },	// Semitones
	{ "win",   "Window", 10.0f, 200.0f,   60.0f,    mp_unit_ms,      mp_curve_exp },
	{ "fdbk",  "Fdbk",  0.0f,   0.95f,    0.0f,     mp_unit_percent, mp_curve_linear },
	{ "dep",   "Mod",   0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },	// Up to +-1 semitone
	{ "hpf",   "HPF",   20.0f,  4000.0f,  20.0f,    mp_unit_hz,      mp_curve_exp },
	{ "lpf",   "LPF",   200.0f, 20000.0f, 20000.0f, mp_unit_hz,      mp_curve_exp },
	{ "spd",   "Speed", 0.05f,  10.0f,    0.5f,     mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",   0.0f,   1.0f,     0.5f,     mp_unit_percent, mp_curve_linear },
};

typedef struct
{
	tg_line		line[2];
	float		sample_rate;
	unsigned	pos, filled;
	float		grain;			// Grain phase, 0..1
	float		lfo;
	float		ratio;			// Smoothed playback speed
	float		hp[2], lp[2];
	float		fb[2];
	tg_ramp		mix;
	unsigned	primed;
} grainshift_state;


static void grainshift_reset(void* state)
{
	grainshift_state* st = (grainshift_state*)state;
	st->pos = st->filled = 0;
	st->grain = st->lfo = 0.0f;
	st->ratio = 1.0f;
	st->hp[0] = st->hp[1] = st->lp[0] = st->lp[1] = st->fb[0] = st->fb[1] = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void grainshift_init(void* state, const mp_init_info* info)
{
	grainshift_state* st = (grainshift_state*)state;
	short* at = tg_line_init(&st->line[0], (short*)info->buffer, kLineFrames);
	tg_line_init(&st->line[1], at, kLineFrames);
	st->sample_rate = info->sample_rate;
	grainshift_reset(state);
}

static void grainshift_process(void* state, const mp_fx_block* blk)
{
	grainshift_state* st = (grainshift_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float window = p[kWindow] * 0.001f * st->sample_rate;
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);
	float fbk = p[kFeedback];

	// Pitch for this block: Tune plus the LFO
	st->lfo = tg_wrap(st->lfo + (float)frames * p[kModSpeed] / st->sample_rate);
	float semis = (float)(int)(p[kTune] + (p[kTune] < 0.0f ? -0.5f : 0.5f)) + p[kModDepth] * tg_sin1(st->lfo);
	float ratio = tg_exp2(semis / 12.0f);
	if (!st->primed)
		st->ratio = ratio;
	float ratio_step = (ratio - st->ratio) / (float)frames;
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float mix = tg_ramp_next(&st->mix);

		for (unsigned c = 0; c < 2; c++)
			tg_line_write(&st->line[c], st->pos, tg_sat(in[c] + fbk * st->fb[c]));

		// The delay grows (pitch down) or shrinks (pitch up) across a grain
		float h1 = st->grain;
		float h2 = tg_wrap(st->grain + 0.5f);
		float d1 = (st->ratio <= 1.0f) ? 1.0f + h1 * window : 1.0f + (1.0f - h1) * window;
		float d2 = (st->ratio <= 1.0f) ? 1.0f + h2 * window : 1.0f + (1.0f - h2) * window;
		float w1 = tg_sin1(0.5f * h1);
		float w2 = tg_sin1(0.5f * h2);
		w1 *= w1;
		w2 *= w2;

		float out[2];
		for (unsigned c = 0; c < 2; c++)
		{
			float wet = w1 * tg_line_read(&st->line[c], st->pos, d1, st->filled)
					  + w2 * tg_line_read(&st->line[c], st->pos, d2, st->filled);
			wet = tg_hp1(&st->hp[c], wet, hp_coef);
			wet = tg_lp1(&st->lp[c], wet, lp_coef);
			st->fb[c] = wet;
			out[c] = tg_safe(in[c] + (wet - in[c]) * mix);
		}
		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];

		// The grain phase moves by |1 - ratio| / window per frame
		st->grain = tg_wrap(st->grain + fabsf(1.0f - st->ratio) / window);
		st->ratio += ratio_step;
		st->pos++;
		if (st->filled < kLineFrames)
			st->filled++;
	}

	st->ratio = ratio;
	tg_ramp_end(&st->mix, p[kMix]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->hp[c] = tg_flush(st->hp[c]);
		st->lp[c] = tg_flush(st->lp[c]);
		st->fb[c] = tg_flush(st->fb[c]);
	}
}

const mp_fx_desc mp_grainshift_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.grainshift", "Grain Shift", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kTune, kFeedback,
	sizeof(grainshift_state), 2u * kLineFrames * sizeof(short),
	grainshift_init, grainshift_reset, grainshift_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_grainshift_desc);
