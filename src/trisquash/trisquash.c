//
//  trisquash.c
//  Tri Squash: three-band upward and downward compression, all of it on the
//  X/Y pad. Loud parts get pushed down, quiet parts get pulled up, in each
//  band on its own: tails, breaths and room sound come forward, and
//  everything ends up dense, bright and in your face.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Live FX only: the pad moves the only two controls there are.
//
//  The split: Linkwitz-Riley crossovers (12 dB/octave) at 120 Hz and
//  2.5 kHz. Their low and high outputs stay in phase with each other at
//  every frequency, so lifting one band a lot (a quiet band, upward) adds to
//  its neighbor instead of cancelling it. Put back together with no gain
//  change, the three come out flat, only phase-shifted (the highs flip
//  polarity, which you can't hear on its own). Because of that, Depth
//  doesn't blend with the untouched input (that would comb against the
//  shifted copy); it blends each band's gain toward 1 instead.
//
//  Each band has a target level. Above it, the band is turned down (8:1);
//  below it, turned up (3:1, by at most 24 dB). Very quiet sound (under
//  about -70 dB) isn't lifted, so silence and noise floors stay put. The
//  level is a peak follower on both sides at once (so the stereo image
//  holds): fast to rise (3 ms), slower to fall (120 ms). That fall is what
//  makes upward compression breathe: after a hit, the boost swells back up.
//
//  Up/Down (Y) picks which half: at 0 only the downward squash, at 100% only
//  the upward lift, and in the middle both at full. Depth (X) is how much of
//  it you hear (parallel compression), and a measured trim keeps the level
//  roughly even as it goes up.
//
//  The gains are worked out every 16 frames (from those frames' peaks, in
//  dB) and glide across them; the filters and the mixing run every frame.
//

#include "../tg_dsp.h"

enum { kDepth, kUpDown, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth", "Depth",   0.0f, 1.0f, 0.6f, mp_unit_percent, mp_curve_linear },
	{ "updn",  "Up/Down", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
};

#define kBands		3u
#define kChunk		16u

// Per band (low, mid, high): the target level (dB), and a fixed output
// tilt (dB) that puts back the top and bottom the squash tends to even out
static const float k_target_db[kBands] = { -24.0f, -26.0f, -30.0f };
static const float k_band_db[kBands] = { 1.5f, 0.0f, 1.5f };

// The level trim against Depth (dB, at 0%, 10% ... 100%). A squash makes
// loud mixes quieter and quiet ones louder; measured on a drum-and-pad mix
// at -18 and at -30 dBFS, this centers the two (both within 3 dB of dry)
static const float k_trim_db[11] = { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f, 1.2f, 1.4f, 1.6f, 1.8f, 2.0f };

typedef struct
{
	float		sample_rate;
	tg_svf		lo[2], hi[2];		// Crossover filters, per side
	float		env[kBands];		// Peak followers (linear)
	float		gain[kBands];		// The gains they last reached (linear)
	float		eff[kBands];		// The gains as heard, after Depth (linear)
	unsigned	quiet;				// Sleep
} trisquash_state;


static void trisquash_reset(void* state)
{
	trisquash_state* st = (trisquash_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	for (unsigned b = 0; b < kBands; b++)
		st->gain[b] = st->eff[b] = 1.0f;
}

static void trisquash_init(void* state, const mp_init_info* info)
{
	((trisquash_state*)state)->sample_rate = info->sample_rate;
	trisquash_reset(state);
}

static float depth_trim(float depth)
{
	float x = tg_clamp(depth, 0.0f, 1.0f) * 10.0f;
	unsigned i = (unsigned)x;
	if (9u < i)
		i = 9u;
	float f = x - (float)i;
	return tg_db(k_trim_db[i] + (k_trim_db[i + 1u] - k_trim_db[i]) * f);
}

// The gain change (dB) a band at level_db wants
static inline float band_db(float level_db, float target, float down_w, float up_w)
{
	float over = level_db - target;
	if (0.0f < over)
		return -down_w * over * (1.0f - 1.0f / 8.0f);
	// Below the target: lifted at 3:1, by at most 24 dB, and not at all
	// for sound under about -70 dB (it fades in over the 15 dB above that)
	float lift = fminf(-over * (1.0f - 1.0f / 3.0f), 24.0f);
	float floor_w = tg_clamp((level_db + 85.0f) * (1.0f / 15.0f), 0.0f, 1.0f);
	return up_w * lift * floor_w;
}

static void trisquash_process(void* state, const mp_fx_block* blk)
{
	trisquash_state* st = (trisquash_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// Silence in, silence out: skip the work (after the followers settle)
	if (tg_idle(&st->quiet, tg_hold_blocks(0.3f, sr), st->env[0] + st->env[1] + st->env[2], blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		return;
	}

	float depth = tg_clamp(p[kDepth], 0.0f, 1.0f);
	float ud = tg_clamp(p[kUpDown], 0.0f, 1.0f);
	float down_w = fminf(2.0f - 2.0f * ud, 1.0f);
	float up_w = fminf(2.0f * ud, 1.0f);

	// Crossovers: Linkwitz-Riley, 12 dB/octave (Q 0.5)
	tg_svf_coef c_lo = tg_svf_make(tg_svf_g(120.0f, sr), 2.0f);
	tg_svf_coef c_hi = tg_svf_make(tg_svf_g(2500.0f, sr), 2.0f);

	// The followers, per chunk of 16 frames
	float atk = 1.0f - expf(-(float)kChunk / (0.003f * sr));
	float rel = 1.0f - expf(-(float)kChunk / (0.120f * sr));
	float trim = depth_trim(depth);
	float band_g[kBands];
	for (unsigned b = 0; b < kBands; b++)
		band_g[b] = tg_db(k_band_db[b]) * trim;

	// Locals, so they stay in registers
	tg_svf lo_l = st->lo[0], lo_r = st->lo[1], hi_l = st->hi[0], hi_r = st->hi[1];

	float bl[2][kChunk], bm[2][kChunk], bh[2][kChunk];		// A chunk's bands
	for (unsigned i0 = 0; i0 < frames; i0 += kChunk)
	{
		unsigned n = (frames - i0 < kChunk) ? frames - i0 : kChunk;
		const float* in_l = blk->in_l + i0;
		const float* in_r = blk->in_r + i0;

		// Pass 1: split, and each band's peak (both sides)
		float pk_lo = 0.0f, pk_mid = 0.0f, pk_hi = 0.0f;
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
			pk_lo = fmaxf(pk_lo, fmaxf(fabsf(a.lp), fabsf(b.lp)));
			pk_mid = fmaxf(pk_mid, fmaxf(fabsf(c.lp), fabsf(d.lp)));
			pk_hi = fmaxf(pk_hi, fmaxf(fabsf(c.hp), fabsf(d.hp)));
		}

		// The gains: follow each band's peak, then ask what it wants
		float pk[kBands] = { pk_lo, pk_mid, pk_hi };
		float g0[kBands], gs[kBands];
		for (unsigned b = 0; b < kBands; b++)
		{
			float e = st->env[b];
			e += (pk[b] - e) * ((e < pk[b]) ? atk : rel);
			st->env[b] = e;
			float want = band_db(tg_gain_db(fmaxf(e, 1e-6f)), k_target_db[b], down_w, up_w);
			float target = tg_db_fast(want) * band_g[b];
			st->gain[b] = target;
			// Depth: from no change (1) to the full gain
			float heard = 1.0f + (target - 1.0f) * depth;
			g0[b] = st->eff[b];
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
		st->env[b] = tg_flush(st->env[b]);
}

const mp_fx_desc mp_trisquash_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.trisquash", "Tri Squash", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDepth, kUpDown,
	sizeof(trisquash_state), 0,
	trisquash_init, trisquash_reset, trisquash_process, 0,
	MP_FX_CONTEXT_LIVE,
	0, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_trisquash_desc);
