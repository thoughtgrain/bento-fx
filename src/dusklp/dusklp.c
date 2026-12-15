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
//  1.2: Drive pushes the input into a soft saturator and, more to the
//  point, saturates the resonant stage's band state: the resonance growls
//  and compresses rather than just getting louder, the way analog ladders
//  do. Keytrk moves the cutoff with the notes (C4 plays Freq as set). Shape
//  picks the LFO's wave; S&H holds a new random value each cycle. With no
//  input and nothing ringing, it sleeps.
//

#include "../tg_dsp.h"

enum { kFreq, kReso, kDrive, kKeytrk, kSpeed, kDepth, kShape, kPhase, kLag, kSpread, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "freq",   "Freq",   20.0f,  20000.0f, 1200.0f, mp_unit_hz,      mp_curve_exp },
	{ "reso",   "Reso",   0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "drive",  "Drive",  0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "key",    "Keytrk", 0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "speed",  "Speed",  0.125f, 64.0f,    4.0f,    mp_unit_none,    mp_curve_exp },	// Steps per LFO cycle
	{ "depth",  "Depth",  -1.0f,  1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "shape",  "Shape",  0.0f,   5.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "phase",  "Phase",  0.0f,   4.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "lag",    "Lag",    0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "spread", "Spread", -1.0f,  1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(7),
};

// The mod LFO's destinations (Dest 1, 2, ...): Freq, Reso, Drive, Spread, Depth, Speed, Lag
static const unsigned char k_mod_to[] = { kFreq, kReso, kDrive, kSpread, kDepth, kSpeed, kLag };
static const char* const k_mod_names[] = { "Off", "Freq", "Reso", "Drive", "Spread", "Depth", "Speed", "Lag" };

static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, k_tg_lfo_names, k_tg_phase_names, 0, 0, TG_MOD_CHOICES(k_mod_names) };

typedef struct
{
	float		sample_rate;
	float		phase;			// LFO, 0..1
	tg_svf		a[2], b[2];		// Two stages, left and right
	float		g[2];			// Coefficients at the end of the last block
	float		k;
	unsigned	primed;
	float		note_ratio;		// The last note, relative to C4
	float		held;			// S&H value
	unsigned	seed;
	float		peak;			// How much is still in the filter
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} dusklp_state;


static void dusklp_reset(void* state)
{
	dusklp_state* st = (dusklp_state*)state;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->hold = hold;
	st->note_ratio = 1.0f;
	st->seed = 0x2B992DDFu;
}

static void dusklp_init(void* state, const mp_init_info* info)
{
	((dusklp_state*)state)->sample_rate = info->sample_rate;
	((dusklp_state*)state)->hold = tg_hold_blocks(0.25f, info->sample_rate);	// Resonance ringing out
	dusklp_reset(state);
}

static void dusklp_process(void* state, const mp_fx_block* blk)
{
	dusklp_state* st = (dusklp_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;

	// Asleep: no input, nothing left ringing
	if (tg_idle(&st->quiet, st->hold, st->peak, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		return;
	}

	// LFO: advance over the block, restarting on a note if Phase isn't Off.
	// S&H takes a new value each time the cycle comes round.
	float start = tg_start_phase(p[kPhase]);
	if (0.0f <= start  &&  tg_note_on(blk))
		st->phase = start;
	float cycle = p[kSpeed] * tg_step_frames(blk->transport, st->sample_rate);
	float next = st->phase + (float)frames / cycle;
	if (1.0f <= next)
		st->held = tg_noise(&st->seed);
	st->phase = tg_wrap(next);
	unsigned shape = tg_choice(p[kShape]);
	if (TG_LFO_SH < shape)
		shape = TG_LFO_SH;
	int note = tg_last_note(blk);
	if (0 <= note)
		st->note_ratio = tg_note_ratio((unsigned)note);
	float key = tg_pow2(p[kKeytrk] * tg_log2(st->note_ratio));

	// Cutoff for each channel at the end of this block; the block ramps to it
	float g_end[2];
	for (unsigned c = 0; c < 2; c++)
	{
		float lfo = tg_lfo(tg_wrap(st->phase + (c ? 0.5f * p[kLag] : 0.0f)), shape, st->held);
		float spread = (c ? 0.5f : -0.5f) * p[kSpread];
		float hz = p[kFreq] * key * tg_exp2(4.0f * p[kDepth] * lfo + spread);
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

	// Drive: into the input (soft), and on the resonant stage's band state
	float drive = p[kDrive];
	unsigned driven = (0.0f < drive);
	float in_gain = 1.0f + 3.0f * drive, in_norm = 1.0f / sqrtf(in_gain);
	float res_gain = 0.25f + 1.25f * drive, res_norm = 1.0f / res_gain;
	for (unsigned i0 = 0; i0 < frames; i0 += 8u)
	{
		unsigned n = (frames - i0 < 8u) ? frames - i0 : 8u;
		float half = 0.5f * (float)n;
		tg_svf_coef cl1 = tg_svf_make(g0 + dg0 * half, 1.414f), cl2 = tg_svf_make(g0 + dg0 * half, kk + dk * half);
		tg_svf_coef cr1 = tg_svf_make(g1 + dg1 * half, 1.414f), cr2 = tg_svf_make(g1 + dg1 * half, kk + dk * half);
		float comp = 1.0f + 0.5f * (2.0f - (kk + dk * half));		// Resonance drops the passband; give some back
		if (driven)
		{
			for (unsigned i = i0; i < i0 + n; i++)
			{
				float xl = tg_sat_soft(blk->in_l[i] * in_gain) * in_norm;
				float xr = tg_sat_soft(blk->in_r[i] * in_gain) * in_norm;
				float l = tg_svf_lp(&bl, tg_svf_lp(&al, xl, &cl1), &cl2);
				float r = tg_svf_lp(&br, tg_svf_lp(&ar, xr, &cr1), &cr2);
				bl.ic1 = tg_sat(bl.ic1 * res_gain) * res_norm;
				br.ic1 = tg_sat(br.ic1 * res_gain) * res_norm;
				blk->out_l[i] = tg_safe(l * comp);
				blk->out_r[i] = tg_safe(r * comp);
			}
		}
		else
		{
			for (unsigned i = i0; i < i0 + n; i++)
			{
				float l = tg_svf_lp(&bl, tg_svf_lp(&al, blk->in_l[i], &cl1), &cl2);
				float r = tg_svf_lp(&br, tg_svf_lp(&ar, blk->in_r[i], &cr1), &cr2);
				blk->out_l[i] = tg_safe(l * comp);
				blk->out_r[i] = tg_safe(r * comp);
			}
		}
		g0 += dg0 * (float)n;
		g1 += dg1 * (float)n;
		kk += dk * (float)n;
	}
	st->a[0] = al; st->a[1] = ar; st->b[0] = bl; st->b[1] = br;
	st->peak = fabsf(bl.ic1) + fabsf(bl.ic2) + fabsf(br.ic1) + fabsf(br.ic2) + fabsf(al.ic2) + fabsf(ar.ic2);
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
	MP_ABI_VERSION, "com.thoughtgrain.dusklp", "Dusk LP", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFreq, kReso,
	sizeof(dusklp_state), 0,
	dusklp_init, dusklp_reset, dusklp_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_dusklp_desc);
