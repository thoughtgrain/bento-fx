//
//  spiralflange.c
//  Spiral Flange: a barber-pole flanger. The sweep keeps rising (or
//  falling) without ever turning around.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Three delay taps sweep the same way, a third of a cycle apart. Each one
//  fades in at the start of its sweep and out at the end (a Hann window), so
//  the jump back is never heard; together they sound like one endless sweep.
//  Speed 0 holds the comb still; positive sweeps up, negative down. Tune
//  lowers the whole delay range, from flanging to combs to short echoes.
//

#include "../tg_dsp.h"

#define kLineFrames		4096u		// 85 ms
#define kTaps			3

enum { kSpeed, kDepth, kTune, kFeedback, kLPF, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed", "Speed", -1.0f,  1.0f,     0.25f,   mp_unit_percent, mp_curve_linear },
	{ "depth", "Depth", 0.0f,   1.0f,     0.7f,    mp_unit_percent, mp_curve_linear },
	{ "tune",  "Tune",  0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "fdbk",  "Fdbk",  -0.9f,  0.9f,     0.5f,    mp_unit_percent, mp_curve_linear },
	{ "lpf",   "LPF",   500.0f, 20000.0f, 8000.0f, mp_unit_hz,      mp_curve_exp },
};

typedef struct
{
	tg_line		line[2];
	float		sample_rate;
	unsigned	pos, filled;
	float		phase;			// 0..1, the sweep
	float		fb[2];			// Last wet sample, fed back
	float		lp[2];
	tg_ramp		depth;
	unsigned	primed;
} spiralflange_state;


static void spiralflange_reset(void* state)
{
	spiralflange_state* st = (spiralflange_state*)state;
	st->pos = st->filled = 0;
	st->phase = 0.0f;
	st->fb[0] = st->fb[1] = st->lp[0] = st->lp[1] = 0.0f;
	st->depth.value = st->depth.step = 0.0f;
	st->primed = 0;
}

static void spiralflange_init(void* state, const mp_init_info* info)
{
	spiralflange_state* st = (spiralflange_state*)state;
	short* at = tg_line_init(&st->line[0], (short*)info->buffer, kLineFrames);
	tg_line_init(&st->line[1], at, kLineFrames);
	st->sample_rate = info->sample_rate;
	spiralflange_reset(state);
}

static void spiralflange_process(void* state, const mp_fx_block* blk)
{
	spiralflange_state* st = (spiralflange_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Sweep rate: a curve, so small Speed values are slow and fine
	float s = p[kSpeed];
	float rate = s * fabsf(s) * 0.5f;			// Sweeps per second, +-0.5
	float inc = -rate / st->sample_rate;		// Delay falls as pitch "rises"

	// Delay range: one octave of comb movement, lowered by Tune
	float base = 0.0004f * st->sample_rate * tg_exp2(6.0f * p[kTune]);	// 0.4 ms .. 26 ms
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);
	float fbk = p[kFeedback];
	tg_ramp_begin(&st->depth, p[kDepth], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float depth = tg_ramp_next(&st->depth);

		float wet[2] = { 0.0f, 0.0f };
		for (unsigned t = 0; t < kTaps; t++)
		{
			float ph = tg_wrap(st->phase + (float)t / (float)kTaps);
			float d = base * tg_exp2(ph);					// base .. 2 x base
			float w = tg_sin1(0.5f * ph);					// sin(pi ph): 0 at both ends
			w = w * w * (2.0f / (float)kTaps);				// Hann, three of them sum to 1
			for (unsigned c = 0; c < 2; c++)
				wet[c] += w * tg_line_read(&st->line[c], st->pos, d, st->filled);
		}

		float out[2];
		for (unsigned c = 0; c < 2; c++)
		{
			float back = tg_lp1(&st->lp[c], wet[c], lp_coef);
			tg_line_write(&st->line[c], st->pos, tg_sat(in[c] + fbk * back));
			out[c] = tg_safe(in[c] + depth * wet[c]) * (1.0f / (1.0f + 0.5f * depth));
		}
		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];

		st->phase = tg_wrap(st->phase + inc);
		st->pos++;
		if (st->filled < kLineFrames)
			st->filled++;
	}
	tg_ramp_end(&st->depth, p[kDepth]);
	st->lp[0] = tg_flush(st->lp[0]);
	st->lp[1] = tg_flush(st->lp[1]);
}

const mp_fx_desc mp_spiralflange_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.spiralflange", "Spiral Flange", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kSpeed, kFeedback,
	sizeof(spiralflange_state), 2u * kLineFrames * sizeof(short),
	spiralflange_init, spiralflange_reset, spiralflange_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_spiralflange_desc);
