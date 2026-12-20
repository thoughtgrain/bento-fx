//
//  overtop.c
//  Over Top: "over the top" three-band upward and downward compression,
//  played from the X/Y pad. Loud parts get pushed down, quiet parts get
//  pulled up, in each band on its own: tails, breaths and room sound come
//  forward, and everything ends up dense, bright and in your face.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Live FX only: the pad moves the only two controls there are.
//
//  The reference: there's no public source for the well-known freeware
//  plugin of this style, so I modeled it on the open one most people treat
//  as its stand-in, the multiband compressor in the Vital synth (GPLv3, by
//  Matt Tytel). I read how it works and took its numbers; the code here is
//  my own. What matches it:
//
//    - Bands split at 120 Hz and 2.5 kHz with Linkwitz-Riley crossovers.
//    - A mean-square level per band (not a peak), with its attack and
//      release per band: 2.8 / 1.4 / 0.7 ms and 40 / 28 / 15 ms. The highs
//      move fastest, which is a big part of the fizz.
//    - Two thresholds per band. Above the upper one the band is pushed down
//      (lows 10:1, mids 7:1, highs as hard as it goes); below the lower one
//      it's pulled up, at 0.8 dB per dB, by at most 30 dB. Between the two
//      it's left alone.
//          upper: -28 / -25 / -30 dB    lower: -35 / -36 / -35 dB
//    - Makeup per band: +16.3 / +11.7 / +16.3 dB.
//    - The amount is a blend from dry to fully squashed.
//
//  What's different, and why:
//
//    - 12 dB/octave crossovers rather than steeper ones, for CPU. Their low
//      and high outputs stay in phase at every frequency, so lifting one band
//      a lot adds to its neighbor instead of cancelling it.
//    - Sound under about -70 dB isn't lifted (it fades in over 15 dB above
//      that). Without it, silence would get 30 dB of lift and the bento's
//      noise floor would hiss whenever you held the pad.
//    - Both sides share one level per band, so the stereo image holds.
//    - The amount blends each band's gain toward 1, not the output toward
//      the input. The crossovers shift phase (the highs come out flipped),
//      so blending with the untouched input would comb.
//
//  The pad: each axis moves several things at once, so every spot on it is
//  a different character, not just more or less of one.
//
//    X, Depth: how hard. Left is dry; going right blends in the squash and,
//      past halfway, drives into it too (up to +8 dB into the detectors, the
//      way you'd turn up the input on the original). Far right is smashed.
//    Y, Shape: which kind. The middle is the classic setting: both
//      directions at full, normal speed. Down from there the upward lift
//      fades out and everything slows (up to 4x): a punchy, pumping
//      multiband squash with a bit more low end. Up from there the downward
//      half eases off and everything speeds up (to 4x faster): tails and
//      noise explode, the highs fizz, and the top gets brighter.
//
//  A measured trim (by X and Y) keeps the level roughly where the dry was.
//
//  One more difference from the reference: a band reacts to a sudden jump
//  in level within the 16 frames it lands in. With up to 30 dB of lift
//  sitting on a quiet band, the reference's 1-3 ms attack let hits through
//  as spikes that went straight into the output limiter.
//
//  The gains are worked out every 16 frames (from those frames' mean
//  square) and glide across them; the filters and the mixing run every
//  frame.
//

#include "../tg_dsp.h"

enum { kDepth, kShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth", "Depth", 0.0f, 1.0f, 0.6f, mp_unit_percent, mp_curve_linear },
	{ "shape", "Shape", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
};

#define kBands		3u
#define kChunk		16u

// Per band (low, mid, high)
static const float k_upper_db[kBands] = { -28.0f, -25.0f, -30.0f };
static const float k_lower_db[kBands] = { -35.0f, -36.0f, -35.0f };
static const float k_down_slope[kBands] = { 0.9f, 0.857f, 1.0f };		// 10:1, 7:1, all the way
static const float k_up_slope = 0.8f;
static const float k_makeup_db[kBands] = { 16.3f, 11.7f, 16.3f };
static const float k_attack_ms[kBands] = { 2.8f, 1.4f, 0.7f };
static const float k_release_ms[kBands] = { 40.0f, 28.0f, 15.0f };
#define kMaxLiftDb	30.0f

// The level trim (dB), by Depth (rows: 0, 25, 50, 75, 100%) and Shape
// (columns: 0, 25, 50, 75, 100%). Measured on a drum-and-pad mix at -18 and
// at -30 dBFS, it centers the two (then 1 dB up, so the -18 mix stays
// within 3 dB of dry), so the pad doesn't jump in level
static const float k_trim_db[5][5] =
{
	{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
	{ -5.9f, -5.6f, -5.9f, -7.1f, -8.4f },
	{ -9.5f, -9.2f, -9.6f, -11.2f, -12.7f },
	{ -7.1f, -7.0f, -7.3f, -9.2f, -11.3f },
	{ -3.9f, -3.9f, -4.0f, -6.8f, -9.7f },
};

typedef struct
{
	float		sample_rate;
	tg_svf		lo[2], hi[2];		// Crossover filters, per side
	float		ms[kBands];			// Mean-square level per band
	float		eff[kBands];		// The gains as heard (linear)
	unsigned	quiet;				// Sleep
} overtop_state;


static void overtop_reset(void* state)
{
	overtop_state* st = (overtop_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	for (unsigned b = 0; b < kBands; b++)
		st->eff[b] = 1.0f;
}

static void overtop_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Over Top 1.2.0");
	((overtop_state*)state)->sample_rate = info->sample_rate;
	overtop_reset(state);
}

// The trim table, read between its points
static float trim_db(float x, float y)
{
	float fx = tg_clamp(x, 0.0f, 1.0f) * 4.0f, fy = tg_clamp(y, 0.0f, 1.0f) * 4.0f;
	unsigned i = (unsigned)fx, j = (unsigned)fy;
	if (3u < i)
		i = 3u;
	if (3u < j)
		j = 3u;
	fx -= (float)i;
	fy -= (float)j;
	float a = k_trim_db[i][j] + (k_trim_db[i][j + 1u] - k_trim_db[i][j]) * fy;
	float b = k_trim_db[i + 1u][j] + (k_trim_db[i + 1u][j + 1u] - k_trim_db[i + 1u][j]) * fy;
	return a + (b - a) * fx;
}

static void overtop_process(void* state, const mp_fx_block* blk)
{
	overtop_state* st = (overtop_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// Silence in, silence out: skip the work (after the levels settle)
	if (tg_idle(&st->quiet, tg_hold_blocks(0.3f, sr), st->ms[0] + st->ms[1] + st->ms[2], blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		return;
	}

	// The pad
	float x = tg_clamp(p[kDepth], 0.0f, 1.0f);
	float y = tg_clamp(p[kShape], 0.0f, 1.0f);
	float depth = fminf(2.0f * x, 1.0f);					// Blend: full by halfway
	float drive_db = 8.0f * fmaxf(2.0f * x - 1.0f, 0.0f);	// Then drive into it
	float s = 2.0f * y - 1.0f;								// Shape, -1..1
	float up_w = fminf(1.0f + s, 1.0f);						// Lift fades out below the middle
	float down_w = 1.0f - 0.6f * fmaxf(s, 0.0f);			// Push eases off above it
	float time = tg_pow2(-2.0f * s);						// 4x slower .. 4x faster
	float tilt_lo = 3.0f * fmaxf(-s, 0.0f);				// A bit more low end below
	float tilt_hi = 4.0f * fmaxf(s, 0.0f);					// Brighter above
	float trim = trim_db(x, y);

	float atk[kBands], rel[kBands], out_g[kBands];
	for (unsigned b = 0; b < kBands; b++)
	{
		atk[b] = 1.0f - expf(-(float)kChunk / (k_attack_ms[b] * 0.001f * time * sr));
		rel[b] = 1.0f - expf(-(float)kChunk / (k_release_ms[b] * 0.001f * time * sr));
		float tilt = (b == 0u) ? tilt_lo : (b == 2u) ? tilt_hi : 0.0f;
		out_g[b] = k_makeup_db[b] + tilt + trim;
	}

	// Crossovers: Linkwitz-Riley, 12 dB/octave (Q 0.5)
	tg_svf_coef c_lo = tg_svf_make(tg_svf_g(120.0f, sr), 2.0f);
	tg_svf_coef c_hi = tg_svf_make(tg_svf_g(2500.0f, sr), 2.0f);

	// Locals, so they stay in registers
	tg_svf lo_l = st->lo[0], lo_r = st->lo[1], hi_l = st->hi[0], hi_r = st->hi[1];

	float bl[2][kChunk], bm[2][kChunk], bh[2][kChunk];		// A chunk's bands
	for (unsigned i0 = 0; i0 < frames; i0 += kChunk)
	{
		unsigned n = (frames - i0 < kChunk) ? frames - i0 : kChunk;
		const float* in_l = blk->in_l + i0;
		const float* in_r = blk->in_r + i0;

		// Pass 1: split, and each band's energy (both sides)
		float e_lo = 0.0f, e_mid = 0.0f, e_hi = 0.0f;
		for (unsigned i = 0; i < n; i++)
		{
			// Low = low-pass; the rest = minus the high-pass (in phase with
			// the low-pass at every frequency), split again the same way
			tg_svf_out a = tg_svf_tick(&lo_l, in_l[i], &c_lo);
			tg_svf_out b = tg_svf_tick(&lo_r, in_r[i], &c_lo);
			tg_svf_out c = tg_svf_tick(&hi_l, -a.hp, &c_hi);
			tg_svf_out d = tg_svf_tick(&hi_r, -b.hp, &c_hi);
			bl[0][i] = a.lp;
			bl[1][i] = b.lp;
			bm[0][i] = c.lp;
			bm[1][i] = d.lp;
			bh[0][i] = -c.hp;
			bh[1][i] = -d.hp;
			e_lo += a.lp * a.lp + b.lp * b.lp;
			e_mid += c.lp * c.lp + d.lp * d.lp;
			e_hi += c.hp * c.hp + d.hp * d.hp;
		}

		// The gains: follow each band's mean square, then ask what it wants
		float norm = 0.5f / (float)n;
		float e[kBands] = { e_lo * norm, e_mid * norm, e_hi * norm };
		float g0[kBands], gs[kBands];
		for (unsigned b = 0; b < kBands; b++)
		{
			float m = st->ms[b];
			m += (e[b] - m) * ((m < e[b]) ? atk[b] : rel[b]);
			st->ms[b] = m;

			// Level in dB (10 log10 of the mean square), driven by X. A hit
			// counts straight away (the chunk's own energy, 3 dB down), so a
			// band that was lifted in a quiet moment doesn't spike on it
			float lvl = 3.01029996f * tg_log2(fmaxf(fmaxf(m, 0.5f * e[b]), 1e-12f)) + drive_db;
			float g = out_g[b];
			float over = lvl - k_upper_db[b];
			float under = k_lower_db[b] - lvl;
			if (0.0f < over)
				g -= down_w * k_down_slope[b] * over;
			else if (0.0f < under)
			{
				// Lifted, but not the noise floor: fades in from -85 to -70 dB
				float floor_w = tg_clamp((lvl - drive_db + 85.0f) * (1.0f / 15.0f), 0.0f, 1.0f);
				g += up_w * floor_w * fminf(k_up_slope * under, kMaxLiftDb);
			}

			// Depth: from no change (1) to the full gain
			float heard = 1.0f + (tg_db_fast(g) - 1.0f) * depth;
			// Going down, the new gain starts at the chunk's start (the hit
			// is in this chunk; what's before it is quiet, so no click).
			// Going up, it glides across the chunk
			g0[b] = (heard < st->eff[b]) ? heard : st->eff[b];
			gs[b] = (heard - g0[b]) / (float)n;
			st->eff[b] = heard;
		}

		// Pass 2: put the bands back together with their gains
		float* out_l = blk->out_l + i0;
		float* out_r = blk->out_r + i0;
		float ga = g0[0], gb = g0[1], gc = g0[2];
		for (unsigned i = 0; i < n; i++)
		{
			ga += gs[0];
			gb += gs[1];
			gc += gs[2];
			out_l[i] = tg_safe(bl[0][i] * ga + bm[0][i] * gb + bh[0][i] * gc);
			out_r[i] = tg_safe(bl[1][i] * ga + bm[1][i] * gb + bh[1][i] * gc);
		}
	}

	tg_svf_flush(&lo_l);
	tg_svf_flush(&lo_r);
	tg_svf_flush(&hi_l);
	tg_svf_flush(&hi_r);
	st->lo[0] = lo_l;
	st->lo[1] = lo_r;
	st->hi[0] = hi_l;
	st->hi[1] = hi_r;
	for (unsigned b = 0; b < kBands; b++)
		st->ms[b] = tg_flush(st->ms[b]);
}

const mp_fx_desc mp_overtop_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.overtop", "Over Top", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDepth, kShape,
	sizeof(overtop_state), 0,
	overtop_init, overtop_reset, overtop_process, 0,
	MP_FX_CONTEXT_LIVE,
	0, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_overtop_desc);
