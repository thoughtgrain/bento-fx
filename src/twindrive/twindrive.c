//
//  twindrive.c
//  Twin Drive: two different drives, an overdrive and a fuzz, combined in
//  four ways.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A is a smooth overdrive: up to 26 dB of gain into a soft clipper, then
//  its own tone (a low-pass). B is a fuzz: the lows trimmed first (below
//  about 150 Hz, so it stays tight), up to 38 dB of gain into the same
//  clipper pushed off-center (that's the sputtery, uneven edge), then its
//  own tone. Both clippers are anti-aliased (first-order antiderivative), so
//  high gain doesn't fizz.
//
//  Mode: A > B runs the overdrive into the fuzz, B > A the other way round
//  (they sound quite different: whichever comes second shapes the first).
//  Parallel runs them side by side. Ring multiplies the two, so they
//  intermodulate: a ring-mod snarl that follows your playing. Blend is the
//  balance: in series, how much of the second stage you hear (0 is the
//  first drive alone); in Parallel, A against B; in Ring, the plain sum
//  against the product.
//
//  Each drive is level-matched by a measured trim, so turning one up
//  changes the tone more than the loudness; Level trims the result.
//

#include "../tg_dsp.h"

enum { kDriveA, kDriveB, kToneA, kToneB, kMode, kBlend, kLevel, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "drva",  "A Drive", 0.0f,    1.0f,     0.5f,    mp_unit_percent, mp_curve_linear },
	{ "drvb",  "B Fuzz",  0.0f,    1.0f,     0.35f,   mp_unit_percent, mp_curve_linear },
	{ "tonea", "A Tone",  800.0f,  16000.0f, 5000.0f, mp_unit_hz,      mp_curve_exp },
	{ "toneb", "B Tone",  800.0f,  16000.0f, 3500.0f, mp_unit_hz,      mp_curve_exp },
	{ "mode",  "Mode",    0.0f,    3.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "blend", "Blend",   0.0f,    1.0f,     0.7f,    mp_unit_percent, mp_curve_linear },
	{ "level", "Level",   -12.0f,  12.0f,    0.0f,    mp_unit_db,      mp_curve_linear },
	{ "mix",   "Mix",     0.0f,    1.0f,     1.0f,    mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(7),
};

// The mod LFO's destinations (Dest 1, 2, ...)
static const unsigned char k_mod_to[] = { kDriveA, kToneA, kDriveB, kToneB, kBlend, kLevel, kMix };
static const char* const k_mod_names[] = { "Off", "A Drive", "A Tone", "B Fuzz", "B Tone", "Blend", "Level", "Mix" };
static const char* const k_mode_names[] = { "A > B", "B > A", "Parallel", "Ring" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, k_mode_names, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

// Level trims (dB at 0, 10%, ... 100% of each drive), measured on pink
// noise at -18 and -12 dBFS and a drum mix, averaged
static const float k_trim_a[11] = { 0.6f, -0.9f, -4.0f, -7.2f, -9.6f, -11.4f, -12.5f, -13.2f, -13.7f, -14.0f, -14.2f };
static const float k_trim_b[11] = { 5.9f, 0.9f, -5.8f, -9.9f, -12.0f, -12.9f, -13.4f, -13.7f, -13.9f, -14.0f, -14.1f };

static float trim(const float* t, float amt)
{
	float x = tg_clamp(amt, 0.0f, 1.0f) * 10.0f;
	unsigned i = (unsigned)x;
	if (9u < i)
		i = 9u;
	return tg_db(t[i] + (t[i + 1u] - t[i]) * (x - (float)i));
}

typedef struct
{
	float		sample_rate;
	float		aa_a[2][2], aa_b[2][2];	// The clippers' anti-aliasing memory, per channel
	float		lp_a[2], lp_b[2], hp_b[2];
	float		dc[2];					// The wet's DC blocker, per channel
	tg_ramp		ga, gb, wa, wb, mix;	// Drive gains and output weights, ramped
	unsigned	primed;
	unsigned	quiet, hold;
	tg_mod		mod;					// The mod LFO
} twindrive_state;


static void twindrive_reset(void* state)
{
	twindrive_state* st = (twindrive_state*)state;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->hold = hold;
}

static void twindrive_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Twin Drive 1.2.0");
	twindrive_state* st = (twindrive_state*)state;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.05f, info->sample_rate);
	twindrive_reset(state);
}

#define kBiasB		0.35f		// The fuzz's offset into its clipper

// The anti-aliased clipper with its memory in plain variables (x0: last
// input, f0: its antiderivative), so they stay in registers in the loop
static inline float adaa(float x, float* x0, float* f0)
{
	float f = tg_sat_int(x);
	float dx = x - *x0;
	float y;
	if (__builtin_expect(1e-3f <= fabsf(dx), 1))		// A real branch: the fallback is rare
		y = (f - *f0) / dx;
	else
		y = tg_sat(0.5f * (x + *x0));
	*x0 = x;
	*f0 = f;
	return y;
}

static void twindrive_process(void* state, const mp_fx_block* blk)
{
	twindrive_state* st = (twindrive_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// Asleep: no input, nothing left in the filters
	if (tg_idle(&st->quiet, st->hold, fabsf(st->lp_a[0]) + fabsf(st->lp_b[0]), blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->primed = 0;
		return;
	}

	unsigned mode = tg_choice(p[kMode]);
	if (3u < mode)
		mode = 3u;
	float a = p[kDriveA], b = p[kDriveB];
	float blend = tg_clamp(p[kBlend], 0.0f, 1.0f);
	float level = tg_db(p[kLevel]);

	// Gains into the clippers: A up to 26 dB, B up to 38 dB
	float gain_a = 1.0f + 19.0f * a * a, gain_b = 1.0f + 80.0f * b * b;
	float trim_a = trim(k_trim_a, a), trim_b = trim(k_trim_b, b);

	// What each stage's output is weighted by. In series the second stage
	// is fed the first stage's output (at the first stage's trim) and Blend
	// crossfades from the first alone to both; in Parallel and Ring the two
	// are weighted by Blend; Ring adds the product (weight wa) to the sum.
	float wa, wb;
	if (mode <= 1u)
	{
		wa = 1.0f - blend;					// The first stage alone ...
		wb = blend;							// ... and through the second
	}
	else if (mode == 2u)
	{
		wa = 1.0f - blend;					// (The two are mostly in phase, so a straight crossfade keeps the level)
		wb = blend;
	}
	else
	{
		wa = 2.0f * blend;					// The product (it comes out quieter than either)
		wb = 1.0f - blend;					// The plain sum
	}
	wa *= level;
	wb *= level;

	tg_ramp_begin(&st->ga, gain_a, frames, st->primed);
	tg_ramp_begin(&st->gb, gain_b, frames, st->primed);
	tg_ramp_begin(&st->wa, wa, frames, st->primed);
	tg_ramp_begin(&st->wb, wb, frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	float ca = tg_onepole_coef(p[kToneA], sr), cb = tg_onepole_coef(p[kToneB], sr);
	float chp = tg_onepole_coef(150.0f, sr);
	float cdc = tg_onepole_coef(10.0f, sr);	// The fuzz clips off-center on purpose, which leaves DC: a 10 Hz high-pass takes it out
	float unbias = tg_sat(kBiasB);

	for (unsigned c = 0; c < 2u; c++)
	{
		const float* in = c ? blk->in_r : blk->in_l;
		float* out = c ? blk->out_r : blk->out_l;
		float ax = st->aa_a[c][0], af = st->aa_a[c][1], bx = st->aa_b[c][0], bf = st->aa_b[c][1];
		float lpa = st->lp_a[c], lpb = st->lp_b[c], hpb = st->hp_b[c], dcw = st->dc[c];
		float ga = st->ga.value, gb = st->gb.value, w1 = st->wa.value, w2 = st->wb.value, mix = st->mix.value;
		float ga_s = st->ga.step, gb_s = st->gb.step, w1_s = st->wa.step, w2_s = st->wb.step, mix_s = st->mix.step;

// The two drives, as statements on x (the result in the named variable)
#define DRIVE_A(x, y) \
	{ \
		float s_ = adaa((x) * ga, &ax, &af); \
		lpa += (s_ - lpa) * ca; \
		y = lpa * trim_a; \
	}
#define DRIVE_B(x, y) \
	{ \
		hpb += ((x) - hpb) * chp; \
		float s_ = adaa(((x) - hpb) * gb + kBiasB, &bx, &bf) - unbias; \
		lpb += (s_ - lpb) * cb; \
		y = lpb * trim_b; \
	}

		// One loop per mode, so the mode isn't tested every sample
		// The ramps step every 16 frames (a third of a millisecond), not
		// every frame. The output is clamped at +-1.5 for safety: the
		// clippers already bound it, only Level and the trims can lift it.
#define LOOP(BODY) \
		for (unsigned i0 = 0; i0 < frames; i0 += 16u) \
		{ \
			unsigned n = (frames - i0 < 16u) ? frames - i0 : 16u; \
			float fn = (float)n; \
			for (unsigned i = i0; i < i0 + n; i++) \
			{ \
				float x = in[i]; \
				float ya, yb, wet; \
				BODY \
				dcw += (wet - dcw) * cdc; \
				wet -= dcw; \
				out[i] = tg_clamp(x + (wet - x) * mix, -1.5f, 1.5f); \
			} \
			ga += ga_s * fn; \
			gb += gb_s * fn; \
			w1 += w1_s * fn; \
			w2 += w2_s * fn; \
			mix += mix_s * fn; \
		}
		if (mode == 0u)
		{
			LOOP(DRIVE_A(x, ya) DRIVE_B(ya, yb) wet = ya * w1 + yb * w2;)
		}
		else if (mode == 1u)
		{
			LOOP(DRIVE_B(x, yb) DRIVE_A(yb, ya) wet = yb * w1 + ya * w2;)
		}
		else if (mode == 2u)
		{
			LOOP(DRIVE_A(x, ya) DRIVE_B(x, yb) wet = ya * w2 + yb * w1;)	/* (Blend 0 is all A) */
		}
		else
		{
			LOOP(DRIVE_A(x, ya) DRIVE_B(x, yb) wet = tg_sat(4.0f * ya * yb) * w1 + 0.5f * (ya + yb) * w2;)
		}
#undef LOOP
#undef DRIVE_A
#undef DRIVE_B
		st->aa_a[c][0] = ax;
		st->aa_a[c][1] = af;
		st->aa_b[c][0] = bx;
		st->aa_b[c][1] = bf;
		st->lp_a[c] = tg_flush(lpa);
		st->lp_b[c] = tg_flush(lpb);
		st->hp_b[c] = tg_flush(hpb);
		st->dc[c] = tg_flush(dcw);
	}

	tg_ramp_end(&st->ga, gain_a);
	tg_ramp_end(&st->gb, gain_b);
	tg_ramp_end(&st->wa, wa);
	tg_ramp_end(&st->wb, wb);
	tg_ramp_end(&st->mix, p[kMix]);
}

const mp_fx_desc mp_twindrive_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.twindrive", "Twin Drive", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDriveA, kDriveB,
	sizeof(twindrive_state), 0,
	twindrive_init, twindrive_reset, twindrive_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_AMP_CABINET,
};

MP_FX_ENTRY(mp_twindrive_desc);
