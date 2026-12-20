//
//  bandstack.c
//  Band Stack: eight bands, each with its own level. A low shelf at the
//  bottom, six bells, a high shelf on top. All at 100% is exactly the dry
//  sound; pull bands down to carve, or leave one or two up for telephone,
//  radio and vocoder-ish tones.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The bands are filters in series, each cutting its part of the spectrum
//  by up to 40 dB as its level goes down (a level maps to dB, so 50% is
//  -6 dB). In series, rather than side by side, they can't cancel each
//  other where they overlap, so 100% everywhere is perfectly flat. They sit
//  about 0.9 octave apart (60 Hz .. 5 kHz) and Shift moves them all
//  together, an octave down or up. A band's coefficients are recomputed
//  only when its level or Shift moves; a band at 100% is skipped.
//
//  1.2: Focus sets how narrow the six bells are (Q 0.7 to 2.8; 50% is 1.4,
//  as before): low for broad, smooth tone shaping, high to pick out single
//  bands for vocoder-ish tones. With Mix at 100% the bands run straight in
//  the output, with no dry copy; and since every band only cuts, there's
//  nothing for a safety limiter to catch. With no input, it sleeps.
//  (A parallel bank of state-variable filters was weighed against this:
//  at 9 operations a band against a biquad's 5, it would cost more.)
//

#include "../tg_dsp.h"

#define kBands	8

enum { kB1, kB2, kB3, kB4, kB5, kB6, kB7, kB8, kShift, kMix, kFocus, kPreset, kAmount, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "b1",    "60",    0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b2",    "115",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b3",    "215",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b4",    "400",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b5",    "750",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b6",    "1.4k",  0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b7",    "2.6k",  0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b8",    "5k",    0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "shift", "Shift", -1.0f, 1.0f, 0.0f, mp_unit_none,   mp_curve_linear },	// Octaves
	{ "mix",   "Mix",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "focus", "Focus", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
	{ "preset", "Preset", 0.0f, 7.0f, 1.0f, mp_unit_choice, mp_curve_linear },
	{ "pamt",  "Amount", 0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
};

// Presets: a shape laid on top of the knobs (the bento owns the knobs, so a
// preset can't move them). Each band's level is the knob's times the
// preset's, so pulling a knob down still works on top of it; Amount blends
// from no preset (0) to all of it (100%).
static const char* const k_preset_names[] =
	{ "Off", "Radio", "Phone", "Megaphone", "Bass Cut", "Dark", "Scoop", "Lo-Fi" };
static const float k_presets[][kBands] =
{
	//   60     115    215    400    750    1.4k   2.6k   5k
	{ 1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  1.0f  },	// Off
	{ 0.05f, 0.15f, 0.5f,  0.9f,  1.0f,  1.0f,  0.6f,  0.2f  },	// Radio
	{ 0.0f,  0.0f,  0.1f,  0.7f,  1.0f,  1.0f,  0.4f,  0.05f },	// Phone
	{ 0.0f,  0.0f,  0.05f, 0.4f,  1.0f,  1.0f,  0.8f,  0.1f  },	// Megaphone
	{ 0.1f,  0.3f,  0.7f,  1.0f,  1.0f,  1.0f,  1.0f,  1.0f  },	// Bass Cut
	{ 1.0f,  1.0f,  1.0f,  1.0f,  0.9f,  0.6f,  0.3f,  0.1f  },	// Dark
	{ 1.0f,  1.0f,  0.8f,  0.45f, 0.35f, 0.5f,  0.9f,  1.0f  },	// Scoop
	{ 0.2f,  0.5f,  0.9f,  1.0f,  1.0f,  0.8f,  0.4f,  0.15f },	// Lo-Fi
};
// Each preset's level make-up (dB): about three-quarters of what it takes away
static const float k_makeup[] = { 0.0f, 7.0f, 11.5f, 10.0f, 3.5f, 1.0f, 0.75f, 6.0f };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, k_preset_names, 0 };

// The knobs with the preset applied (into eff)
static void apply_preset(float* eff)
{
	unsigned i = tg_choice(eff[kPreset]);
	if (i == 0u  ||  7u < i)
		return;
	float a = tg_clamp(eff[kAmount], 0.0f, 1.0f);
	for (unsigned b = 0; b < kBands; b++)
		eff[kB1 + b] *= 1.0f + a * (k_presets[i][b] - 1.0f);
}

// Centers in Hz; the first is a low-pass, the last a high-pass
static const float k_centers[kBands] = { 60.0f, 115.0f, 215.0f, 400.0f, 750.0f, 1400.0f, 2600.0f, 5000.0f };

typedef struct
{
	float		sample_rate;
	tg_bq		f[kBands];
	tg_bq_state	s[kBands][2];
	float		level[kBands];		// The levels the filters were set for
	unsigned	on[kBands];
	tg_ramp		mix;
	float		shift, focus;
	unsigned	primed;
	float		peak;			// How much is still in the filters
	unsigned	mk_band;		// The band carrying the preset's make-up gain (kBands: none)
	float		mk_db;			// ... and the gain it carries
	float		knob[kBands + 2u];	// The band knobs, Preset and Amount last block
	float		lv[kBands];		// The band levels with the preset applied
	unsigned	quiet, hold;
} bandstack_state;


static void set_band(bandstack_state* st, unsigned b, float level, float shift, float focus)
{
	float hz = k_centers[b] * tg_exp2(shift);
	float gain_db = 20.0f * log10f(tg_clamp(level, 0.01f, 1.0f));		// 0 dB .. -40 dB
	unsigned type = (b == 0) ? tg_bq_lowshelf : (b == kBands - 1u) ? tg_bq_highshelf : tg_bq_peak;
	float q = (b == 0  ||  b == kBands - 1u) ? 0.6f : 0.7f * tg_exp2(2.0f * focus);	// 0.7 .. 2.8
	tg_bq_set(&st->f[b], type, hz, q, gain_db, st->sample_rate);
	unsigned on = (level < 0.999f);
	if (on  &&  !st->on[b])
		st->s[b][0].z1 = st->s[b][0].z2 = st->s[b][1].z1 = st->s[b][1].z2 = 0.0f;
	st->on[b] = on;
	st->level[b] = level;
}

// Four biquads in series over one channel, in one pass: 20 coefficients
// and 8 states fit the M7's 32 float registers, so each sample is loaded
// and stored once for four bands
static void quad(const tg_bq* f, tg_bq_state* s0, tg_bq_state* s1, tg_bq_state* s2, tg_bq_state* s3, float* x, unsigned n)
{
	const float a0 = f[0].b0, a1 = f[0].b1, a2 = f[0].b2, a3 = f[0].a1, a4 = f[0].a2;
	const float b0 = f[1].b0, b1 = f[1].b1, b2 = f[1].b2, b3 = f[1].a1, b4 = f[1].a2;
	const float c0 = f[2].b0, c1 = f[2].b1, c2 = f[2].b2, c3 = f[2].a1, c4 = f[2].a2;
	const float d0 = f[3].b0, d1 = f[3].b1, d2 = f[3].b2, d3 = f[3].a1, d4 = f[3].a2;
	float p1 = s0->z1, p2 = s0->z2, q1 = s1->z1, q2 = s1->z2, r1 = s2->z1, r2 = s2->z2, t1 = s3->z1, t2 = s3->z2;
	for (unsigned i = 0; i < n; i++)
	{
		float v = x[i];
		float y = a0 * v + p1;
		p1 = a1 * v - a3 * y + p2;
		p2 = a2 * v - a4 * y;
		v = b0 * y + q1;
		q1 = b1 * y - b3 * v + q2;
		q2 = b2 * y - b4 * v;
		y = c0 * v + r1;
		r1 = c1 * v - c3 * y + r2;
		r2 = c2 * v - c4 * y;
		v = d0 * y + t1;
		t1 = d1 * y - d3 * v + t2;
		t2 = d2 * y - d4 * v;
		x[i] = v;
	}
	s0->z1 = tg_flush(p1); s0->z2 = tg_flush(p2); s1->z1 = tg_flush(q1); s1->z2 = tg_flush(q2);
	s2->z1 = tg_flush(r1); s2->z2 = tg_flush(r2); s3->z1 = tg_flush(t1); s3->z2 = tg_flush(t2);
}

static void bandstack_reset(void* state)
{
	bandstack_state* st = (bandstack_state*)state;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->hold = hold;
	st->mk_band = kBands;
}

static void bandstack_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Band Stack 1.2.0");
	((bandstack_state*)state)->sample_rate = info->sample_rate;
	((bandstack_state*)state)->hold = tg_hold_blocks(0.1f, info->sample_rate);
	bandstack_reset(state);
}

// What's still sounding, for sleeping: the output's last samples plus the
// first and last bands' states (only if they're on; an off band's state is
// stale). The bands run in series, so anything ringing earlier in the chain
// reaches the output, and the sleep test waits for that to stay quiet.
static float tail_peak(const bandstack_state* st, const mp_fx_block* blk, unsigned frames)
{
	float pk = fabsf(blk->out_l[frames - 1u]) + fabsf(blk->out_r[frames - 1u]);
	if (st->on[0])
		pk += fabsf(st->s[0][0].z1) + fabsf(st->s[0][1].z1);
	if (st->on[kBands - 1u])
		pk += fabsf(st->s[kBands - 1u][0].z1) + fabsf(st->s[kBands - 1u][1].z1);
	return pk;
}

static void bandstack_process(void* state, const mp_fx_block* blk)
{
	bandstack_state* st = (bandstack_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Asleep: no input, nothing left in the filters
	if (tg_idle(&st->quiet, st->hold, st->peak, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		return;
	}

	// The band levels with the preset applied, worked out only when a
	// band knob, the preset or Amount has moved (usually none has)
	unsigned all = (!st->primed  ||  p[kShift] != st->shift  ||  p[kFocus] != st->focus);
	unsigned redone = 0;					// Bits: bands recomputed this block
	unsigned moved = all  ||  p[kPreset] != st->knob[kBands]  ||  p[kAmount] != st->knob[kBands + 1u];
	for (unsigned b = 0; b < kBands  &&  !moved; b++)
		moved = (p[kB1 + b] != st->knob[b]);
	if (moved)
	{
		float eff[kParamCount];
		memcpy(eff, p, sizeof(eff));
		apply_preset(eff);
		for (unsigned b = 0; b < kBands; b++)
		{
			st->knob[b] = p[kB1 + b];
			st->lv[b] = eff[kB1 + b];
			if (all  ||  st->lv[b] != st->level[b])
			{
				set_band(st, b, st->lv[b], p[kShift], p[kFocus]);
				redone |= 1u << b;
			}
		}
		st->knob[kBands] = p[kPreset];
		st->knob[kBands + 1u] = p[kAmount];
	}

	// The preset's level make-up rides on the first band that's on: its
	// numerator scaled, which is a plain gain on everything, for no extra
	// work per sample. The band that carried it last time is put back
	// first. Only when something changed: a recomputed band, a new level.
	unsigned pi = tg_choice(p[kPreset]);
	float mk_db = (pi <= 7u) ? tg_clamp(p[kAmount], 0.0f, 1.0f) * k_makeup[pi] : 0.0f;
	if (!redone  &&  mk_db == st->mk_db)
		goto bands_set;						// Nothing changed (which band is first only changes with a recompute)
	unsigned first = kBands;
	for (unsigned b = 0; b < kBands; b++)
		if (st->on[b])
		{
			first = b;
			break;
		}
	unsigned want = (first < kBands  &&  mk_db != 0.0f) ? first : kBands;
	if (want == st->mk_band  &&  mk_db == st->mk_db  &&  (want == kBands  ||  !(redone & (1u << want))))
		goto bands_set;
	if (st->mk_band < kBands  &&  !(redone & (1u << st->mk_band)))
		set_band(st, st->mk_band, st->lv[st->mk_band], p[kShift], p[kFocus]);
	st->mk_band = kBands;
	st->mk_db = mk_db;
	if (want < kBands)
	{
		if (!(redone & (1u << first)))
			set_band(st, first, st->lv[first], p[kShift], p[kFocus]);
		float g = tg_db(mk_db);
		st->f[first].b0 *= g;
		st->f[first].b1 *= g;
		st->f[first].b2 *= g;
		st->mk_band = first;
	}
bands_set:
	st->shift = p[kShift];
	st->focus = p[kFocus];
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// Mix at 100% and staying there: the bands run in the output itself
	if (st->mix.step == 0.0f  &&  0.9999f < st->mix.value)
	{
		if (blk->out_l != blk->in_l)
		{
			memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
			memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		}
		// All eight bands on (the heavy case): two four-band passes per
		// channel. Otherwise only the bands that are on, in pairs.
		unsigned on = 0;
		for (unsigned b = 0; b < kBands; b++)
			on += st->on[b];
		if (on == kBands)
			for (unsigned c = 0; c < 2u; c++)
			{
				float* x = c ? blk->out_r : blk->out_l;
				quad(&st->f[0], &st->s[0][c], &st->s[1][c], &st->s[2][c], &st->s[3][c], x, frames);
				quad(&st->f[4], &st->s[4][c], &st->s[5][c], &st->s[6][c], &st->s[7][c], x, frames);
			}
		else
			tg_bq_bands(st->f, st->s, st->on, kBands, blk->out_l, blk->out_r, frames);
		tg_ramp_end(&st->mix, p[kMix]);
		st->peak = tail_peak(st, blk, frames);
		return;
	}

	// In chunks of 32 frames: copy, run each active band over the chunk
	// (coefficients and state in registers), then mix with the dry signal
	float mix = st->mix.value, mix_step = st->mix.step;
	for (unsigned i0 = 0; i0 < frames; i0 += 32u)
	{
		unsigned n = (frames - i0 < 32u) ? frames - i0 : 32u;
		float wl[32], wr[32];
		memcpy(wl, blk->in_l + i0, n * sizeof(float));
		memcpy(wr, blk->in_r + i0, n * sizeof(float));
		tg_bq_bands(st->f, st->s, st->on, kBands, wl, wr, n);
		for (unsigned j = 0; j < n; j++)
		{
			float in_l = blk->in_l[i0 + j], in_r = blk->in_r[i0 + j];
			blk->out_l[i0 + j] = in_l + (wl[j] - in_l) * mix;
			blk->out_r[i0 + j] = in_r + (wr[j] - in_r) * mix;
			mix += mix_step;
		}
	}
	tg_ramp_end(&st->mix, p[kMix]);
	st->peak = tail_peak(st, blk, frames);
}

const mp_fx_desc mp_bandstack_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.bandstack", "Band Stack", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kShift, kMix,
	sizeof(bandstack_state), 0,
	bandstack_init, bandstack_reset, bandstack_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_EQ,
};

MP_FX_ENTRY(mp_bandstack_desc);
