//
//  dusklp.c
//  Dusk LP: a resonant 4-pole (24 dB/octave) low-pass with a built-in LFO
//  and stereo spread.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Two zero-delay-feedback state-variable stages in series: the first
//  without resonance, the second with it. The LFO's period is in sequencer
//  steps, so it follows the tempo; Phase "Off" lets it run free, any other
//  value restarts it there on every note (as a track insert). Lag offsets the
//  right channel's LFO; Spread pulls the two cutoffs apart.
//

#include "../tg_dsp.h"

enum { kSpeed, kDepth, kPhase, kLag, kFreq, kReso, kSpread, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed",  "Speed",  0.125f, 64.0f,    4.0f,    mp_unit_none,    mp_curve_exp },	// Steps per LFO cycle
	{ "depth",  "Depth",  -1.0f,  1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "phase",  "Phase",  0.0f,   4.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "lag",    "Lag",    0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "freq",   "Freq",   20.0f,  20000.0f, 1200.0f, mp_unit_hz,      mp_curve_exp },
	{ "reso",   "Reso",   0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "spread", "Spread", -1.0f,  1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
};

static const char* const* const k_choices[kParamCount] = { 0, 0, k_tg_phase_names, 0, 0, 0, 0 };

typedef struct
{
	float		sample_rate;
	float		phase;			// LFO, 0..1
	tg_svf		a[2], b[2];		// Two stages, left and right
	float		g[2];			// Coefficients at the end of the last block
	float		k;
	unsigned	primed;
} dusklp_state;


static void dusklp_reset(void* state)
{
	dusklp_state* st = (dusklp_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void dusklp_init(void* state, const mp_init_info* info)
{
	((dusklp_state*)state)->sample_rate = info->sample_rate;
	dusklp_reset(state);
}

static void dusklp_process(void* state, const mp_fx_block* blk)
{
	dusklp_state* st = (dusklp_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// LFO: advance over the block, restarting on a note if Phase isn't Off
	float start = tg_start_phase(p[kPhase]);
	if (0.0f <= start  &&  tg_note_on(blk))
		st->phase = start;
	float cycle = p[kSpeed] * tg_step_frames(blk->transport, st->sample_rate);
	st->phase = tg_wrap(st->phase + (float)frames / cycle);

	// Cutoff for each channel at the end of this block; the block ramps to it
	float g_end[2];
	for (unsigned c = 0; c < 2; c++)
	{
		float lfo = tg_sin1(tg_wrap(st->phase + (c ? 0.5f * p[kLag] : 0.0f)));
		float spread = (c ? 0.5f : -0.5f) * p[kSpread];
		float hz = p[kFreq] * tg_exp2(4.0f * p[kDepth] * lfo + spread);
		g_end[c] = tg_svf_g(hz, st->sample_rate);
	}
	float k = 2.0f - 1.95f * p[kReso];		// 2 = none, 0.05 = near self-oscillation
	if (!st->primed)
	{
		st->g[0] = g_end[0];
		st->g[1] = g_end[1];
		st->k = k;
		st->primed = 1;
	}
	float dg0 = (g_end[0] - st->g[0]) / (float)frames;
	float dg1 = (g_end[1] - st->g[1]) / (float)frames;
	float dk = (k - st->k) / (float)frames;
	float g0 = st->g[0], g1 = st->g[1], kk = st->k;

	// Coefficients every 8 frames (g ramps across the block; a division per
	// sample isn't needed for that), state in locals
	tg_svf al = st->a[0], ar = st->a[1], bl = st->b[0], br = st->b[1];
	for (unsigned i0 = 0; i0 < frames; i0 += 8u)
	{
		unsigned n = (frames - i0 < 8u) ? frames - i0 : 8u;
		float half = 0.5f * (float)n;
		tg_svf_coef cl1 = tg_svf_make(g0 + dg0 * half, 1.414f), cl2 = tg_svf_make(g0 + dg0 * half, kk + dk * half);
		tg_svf_coef cr1 = tg_svf_make(g1 + dg1 * half, 1.414f), cr2 = tg_svf_make(g1 + dg1 * half, kk + dk * half);
		float comp = 1.0f + 0.5f * (2.0f - (kk + dk * half));		// Resonance drops the passband; give some back
		for (unsigned i = i0; i < i0 + n; i++)
		{
			float l = tg_svf_lp(&bl, tg_svf_lp(&al, blk->in_l[i], &cl1), &cl2);
			float r = tg_svf_lp(&br, tg_svf_lp(&ar, blk->in_r[i], &cr1), &cr2);
			blk->out_l[i] = tg_safe(l * comp);
			blk->out_r[i] = tg_safe(r * comp);
		}
		g0 += dg0 * (float)n;
		g1 += dg1 * (float)n;
		kk += dk * (float)n;
	}
	st->a[0] = al; st->a[1] = ar; st->b[0] = bl; st->b[1] = br;
	st->g[0] = g_end[0];
	st->g[1] = g_end[1];
	st->k = k;
	for (unsigned c = 0; c < 2; c++)
	{
		tg_svf_flush(&st->a[c]);
		tg_svf_flush(&st->b[c]);
	}
}

const mp_fx_desc mp_dusklp_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.dusklp", "Dusk LP", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kFreq, kReso,
	sizeof(dusklp_state), 0,
	dusklp_init, dusklp_reset, dusklp_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_dusklp_desc);
