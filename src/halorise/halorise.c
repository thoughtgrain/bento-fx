//
//  halorise.c
//  Halo Rise: a shimmer reverb. Each pass round the tail can come back an
//  octave (or a fifth) higher, so held notes turn into a rising halo.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Structure: the input (mono) goes through a pre-delay and two allpass
//  diffusers into a four-line feedback delay network (a Hadamard matrix
//  mixes the lines; each line has a damping low-pass). Decay sets the line
//  gains for the time to fall 60 dB; Size scales the lengths. Two of the
//  lines are read at slowly moving fractional delays (Mod) so long tails
//  don't ring.
//
//  The halo: a pitch shifter (two crossfading read heads on their own line,
//  62 ms apart, at least 1.4 ms back) shifts by Interval and feeds back into the network, scaled
//  by Shimmer. Rise sets what goes into the shifter: at 0 it's the input,
//  so you get one shifted layer under the tail; at 100% it's the tail
//  itself, so every pass climbs again. The shifter's input is low-passed
//  first (so what it shifts stays below the core's Nyquist) and high-passed
//  (so it doesn't climb out of mud), and its output goes through a soft
//  clip, so a long climb can't run away.
//
//  Freeze holds the network (no new input, no damping, full feedback, no
//  halo) while it's on. The network runs at a quarter of the sample rate
//  (12 kHz, so its own tail stops at about 5 kHz, like the other reverbs
//  here), in 16-bit lines, to fit an insert's 64 KB and keep the work down.
//  The halo runs at 24 kHz and also goes straight to the output, so the
//  shimmer keeps its sparkle up to 10 kHz. It sleeps when the input and the
//  tail are below -80 dB. As a Live FX it rings out after release, with no
//  new input, Freeze let go, and the decay capped at 3 s.
//
//  1.3: Width is back (it went when plugins were capped at 16 controls).
//  Freeze is a latching button, and Wet, held, takes the mix all wet, for a
//  wash out of a part.
//

#include "../tg_dsp.h"

// The buffer, in shorts: four network lines, the shifter, the pre-delay and
// the diffusers. Sizes are powers of two (rings).
#define kNetSize	2048u		// At 12 kHz
#define kShiftSize	4096u		// At 24 kHz
#define kPreSize	2048u		// 170 ms at 12 kHz
#define kDiffSize	128u
#define O_NET		0u
#define O_SHIFT		(4u * kNetSize)
#define O_PRE		(O_SHIFT + kShiftSize)
#define O_DIFF		(O_PRE + kPreSize)
#define kBufShorts	(O_DIFF + 2u * kDiffSize)

#define kWindow		1500.0f		// The shifter's head spacing, ticks (62 ms)
#define kModMax		6.0f		// Mod depth at 100%, ticks

enum { kShimmer, kDecay, kRise, kInterval, kSize, kTone, kLowCut, kPre, kDetune, kDuck, kMix, kMod, kWidth, kFreeze, kWet, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "shim",   "Shimmer",  0.0f,  1.0f,    0.5f,   mp_unit_percent, mp_curve_linear },
	{ "decay",  "Decay",    0.5f,  20.0f,   5.0f,   mp_unit_none,    mp_curve_exp },	// Seconds
	{ "rise",   "Rise",     0.0f,  1.0f,    0.6f,   mp_unit_percent, mp_curve_linear },
	{ "intv",   "Interval", 0.0f,  3.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "size",   "Size",     0.4f,  1.0f,    0.85f,  mp_unit_percent, mp_curve_linear },
	{ "tone",   "Tone",     1000.0f, 11000.0f, 6000.0f, mp_unit_hz,  mp_curve_exp },
	{ "lowc",   "Low Cut",  20.0f, 1000.0f, 150.0f, mp_unit_hz,      mp_curve_exp },
	{ "pre",    "Pre",      0.0f,  150.0f,  20.0f,  mp_unit_ms,      mp_curve_linear },
	{ "detune", "Detune",   0.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "duck",   "Duck",     0.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "mix",    "Mix",      0.0f,  1.0f,    0.35f,  mp_unit_percent, mp_curve_linear },
	{ "mod",    "Mod",      0.0f,  1.0f,    0.4f,   mp_unit_percent, mp_curve_linear },
	{ "width",  "Width",    0.0f,  1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
	TG_TOGGLE("freeze", "Freeze", 0.0f),
	TG_BUTTON("wet", "Wet"),			// Held: all wet, the dry out (a wash)
};

static const char* const k_interval_names[] = { "Octave", "Fifth", "Oct+Fifth", "Down Oct" };
static const float k_ratios[4] = { 2.0f, 1.4983071f, 2.9966142f, 0.5f };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_interval_names, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

// The network's lengths at Size 100% (ticks at 12 kHz, 80 to 121 ms), and
// the diffusers'
static const float k_len[4] = { 965.0f, 1106.0f, 1278.0f, 1451.0f };
static const unsigned k_diff_len[2] = { 71u, 53u };

typedef struct
{
	short*		buf;
	float		sample_rate, core_rate;
	unsigned	pos;			// Network ticks (12 kHz) since reset: its write index
	unsigned	filled;			// ... capped at its biggest ring
	unsigned	spos, sfilled;	// The same for the shifter (24 kHz)
	float		damp[4];		// The lines' damping states
	float		lfo;			// Mod's phase
	float		sh_phase;		// The shifter's head phase, 0..1
	float		sh_lp1, sh_lp2, sh_hp;	// Its input band
	float		in_lp, in_hp;	// The input's anti-alias low-pass and low cut
	float		acc, acc12;		// The input pair being averaged, and the 24 kHz pair
	float		nprev[2], ncur[2];	// The network's last two outputs
	float		tprev, tcur;	// ... and its tail, for the shifter
	unsigned	ph2;			// 1 on the second 24 kHz tick of a pair
	float		prev[2], cur[2];	// The wet sound's last two values at 24 kHz (for the frames between)
	unsigned	ph;				// 1 on the second frame of a pair
	float		tail_peak;
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
	tg_duck		duck;
	float		in_peak;		// Last block's input peak (pair sums), for Duck
	float		det_phase;		// Detune's slow drift
} halorise_state;


static void halorise_reset(void* state)
{
	halorise_state* st = (halorise_state*)state;
	short* buf = st->buf;
	float sr = st->sample_rate, cr = st->core_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->buf = buf;
	st->sample_rate = sr;
	st->core_rate = cr;
	st->hold = hold;
	st->sh_phase = 0.0f;
}

static void halorise_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Halo Rise 1.2.0");
	halorise_state* st = (halorise_state*)state;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = 0.25f * info->sample_rate;
	st->hold = tg_hold_blocks(0.5f, info->sample_rate);		// Pre-delay and a trip round the network
	halorise_reset(state);
}

// Ring reads (0 until written) and writes, in -1..1 units
#define RD(off, mask, d)	((filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))] * (1.0f / 32767.0f))
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_to_short(v))

// The network's writes truncate toward zero instead of rounding: rounding
// lets a feedback loop this close to 1 settle into a limit cycle a few steps
// big and never fall silent; truncating shaves those last steps off
static inline short to_short_trunc(float x)
{
#if defined(__ARM_FEATURE_SAT)
	return (short)__ssat((int)(x * 32767.0f), 16);
#else
	return (short)(int)tg_clamp(x * 32767.0f, -32767.0f, 32767.0f);
#endif
}
#define WRT(off, mask, v)	(buf[(off) + (pos & (mask))] = to_short_trunc(v))
#define kNetMask	(kNetSize - 1u)

// A value in raw 16-bit units to a short, truncated (see above)
static inline short trunc_raw(float x)
{
#if defined(__ARM_FEATURE_SAT)
	return (short)__ssat((int)x, 16);
#else
	return (short)(int)tg_clamp(x, -32767.0f, 32767.0f);
#endif
}

// A fractional read (linear), d >= 1
static inline float rd_frac(const short* buf, unsigned off, unsigned mask, unsigned pos, unsigned filled, float d)
{
	unsigned i = (unsigned)d;
	float f = d - (float)i;
	if (filled <= i + 1u)
		return 0.0f;
	float a = (float)buf[off + ((pos - i) & mask)];
	float b = (float)buf[off + ((pos - i - 1u) & mask)];
	return (a + (b - a) * f) * (1.0f / 32767.0f);
}

// The same once the line is full: no check
static inline float rd_fracu(const short* buf, unsigned off, unsigned mask, unsigned pos, float d)
{
	unsigned i = (unsigned)d;
	float f = d - (float)i;
	float a = (float)buf[off + ((pos - i) & mask)];
	float b = (float)buf[off + ((pos - i - 1u) & mask)];
	return (a + (b - a) * f) * (1.0f / 32767.0f);
}

static void halorise_process(void* state, const mp_fx_block* blk)
{
	halorise_state* st = (halorise_state*)state;
	const float* p = blk->params;
	float wet_copy[kParamCount];
	if (tg_on(p[kWet]))
		p = tg_override(p, wet_copy, kParamCount, kMix, 1.0f);
	unsigned frames = blk->frames;
	float sr = st->sample_rate, cr = st->core_rate;
	unsigned freeze = blk->engaged  &&  tg_choice(p[kFreeze]);

	// Asleep: input and tail below -80 dB (never while frozen)
	if (tg_idle(&st->quiet, st->hold, freeze ? 1.0f : st->tail_peak, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		st->filled = 0;
		return;
	}

	// The network: lengths, feedback for Decay (60 dB), damping
	float size = tg_clamp(p[kSize], 0.4f, 1.0f);
	// Ringing out as a Live FX: no new input, and at most 3 s of decay, so
	// the tail always ends
	float decay = (!blk->engaged  &&  3.0f < p[kDecay]) ? 3.0f : p[kDecay];
	float len[4], g[4];
	for (unsigned k = 0; k < 4; k++)
	{
		len[k] = k_len[k] * size;
		// Each line's gain for 60 dB over Decay, with the Hadamard's 1/2 folded in
		g[k] = freeze ? 0.5f : 0.5f * tg_pow2(-9.9657843f * len[k] / (decay * cr));
	}
	float damp_c = freeze ? 1.0f : tg_onepole_coef(fminf(p[kTone], 0.45f * cr), cr);
	float in_gain = (freeze  ||  !blk->engaged) ? 0.0f : 1.0f;

	// Mod: a slow LFO (0.6 Hz) moves lines 0 and 2, a quarter cycle apart
	st->lfo = tg_wrap(st->lfo + 0.6f * (float)frames / sr);
	float mdep = freeze ? 0.0f : p[kMod] * kModMax;			// (Frozen: whole-tick reads, which lose nothing)
	float m0 = len[0] - kModMax - 1.0f + mdep * tg_sin1(st->lfo);
	float m2 = len[2] - kModMax - 1.0f + mdep * tg_sin1(tg_wrap(st->lfo + 0.25f));
	if (freeze)
	{
		m0 = (float)(unsigned)m0;
		m2 = (float)(unsigned)m2;
	}
	unsigned d1 = (unsigned)len[1], d3 = (unsigned)len[3];

	// The halo
	unsigned iv = tg_choice(p[kInterval]);
	if (3u < iv)
		iv = 3u;
	float ratio = k_ratios[iv];
	// Detune: the shifter's pitch drifts up to 30 cents either way at about
	// 0.3 Hz, so each pass comes back a little off and the halo choruses
	// against the tail (one shifter, so it moves rather than splits)
	st->det_phase = tg_wrap(st->det_phase + 0.3f * (float)frames / st->sample_rate);
	ratio *= tg_pow2(p[kDetune] * (30.0f / 1200.0f) * tg_sin1(st->det_phase));
	float sh_inc = (1.0f - ratio) / kWindow;				// Head phase per tick
	float shim = freeze ? 0.0f : 0.55f * p[kShimmer];
	float rise = p[kRise];
	float hr = 2.0f * cr;									// The halo's rate
	float sh_lp_c = tg_onepole_coef(0.42f * hr / fmaxf(ratio, 1.0f), hr);	// Keep the shifted band under Nyquist
	float sh_hp_c = tg_onepole_coef(250.0f, hr);

	float in_lp_c = tg_onepole_coef(5000.0f, 2.0f * cr);		// Anti-alias for the 12 kHz network
	float lowc_c = tg_onepole_coef(p[kLowCut], 2.0f * cr);
	unsigned pre = (unsigned)(p[kPre] * 0.001f * cr + 0.5f);
	if (kPreSize - 2u < pre)
		pre = kPreSize - 2u;

	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;
	float dk_step, dk = tg_duck_run(&st->duck, st->in_peak, p[kDuck], frames, st->sample_rate, &dk_step);
	float in_pk = 0.0f;

	// Locals, so they stay in registers
	short* const buf = st->buf;
	unsigned pos = st->pos, filled = st->filled, spos = st->spos, sfilled = st->sfilled;
	float dp0 = st->damp[0], dp1 = st->damp[1], dp2 = st->damp[2], dp3 = st->damp[3];
	float sh_phase = st->sh_phase, sh_lp1 = st->sh_lp1, sh_lp2 = st->sh_lp2, sh_hp = st->sh_hp;
	float in_lp = st->in_lp, in_hp = st->in_hp, acc = st->acc, acc12 = st->acc12;
	float prev_l = st->prev[0], prev_r = st->prev[1], cur_l = st->cur[0], cur_r = st->cur[1];
	float n_pl = st->nprev[0], n_pr = st->nprev[1], n_cl = st->ncur[0], n_cr = st->ncur[1];
	float tk_p = st->tprev, tk_c = st->tcur;
	unsigned ph = st->ph, ph2 = st->ph2;
	float mix = st->mix.value, mix_step = st->mix.step;
	float peak = 0.0f;
	float g0 = g[0], g1 = g[1], g2 = g[2], g3 = g[3];
	const float s16 = 1.0f / 32767.0f;

	// One network tick (y0..y3 read, in raw units): damp, mix, write back
	unsigned mi0 = (unsigned)m0, mi2 = (unsigned)m2;
	float mf0 = m0 - (float)mi0, mf2 = m2 - (float)mi2;
	const float hs = 32767.0f;
	float ow = 0.5f * p[kWidth] * s16, om = 0.25f * s16;
#define NET_TICK \
				dp0 += (y0 - dp0) * damp_c; \
				dp1 += (y1 - dp1) * damp_c; \
				dp2 += (y2 - dp2) * damp_c; \
				dp3 += (y3 - dp3) * damp_c; \
				float a = dp0 + dp1, b = dp0 - dp1, c = dp2 + dp3, d = dp2 - dp3; \
				float fin = xn[u] * hs; \
				unsigned wp = (pos + u) & kNetMask; \
				buf[O_NET + wp]                 = trunc_raw((a + c) * g0 + fin); \
				buf[O_NET + kNetSize + wp]      = trunc_raw((b + d) * g1 + fin); \
				buf[O_NET + 2u * kNetSize + wp] = trunc_raw((a - c) * g2 - fin); \
				buf[O_NET + 3u * kNetSize + wp] = trunc_raw((b - d) * g3 - fin); \
				tk[u] = 0.5f * s16 * (a + c); \
				nl[u] = om * (a + c) + ow * (b + d); \
				nr[u] = om * (a + c) - ow * (b + d);

	// Chunks of up to 64 frames: 32 halo ticks (24 kHz), 16 network ticks
	// (12 kHz). Each stage runs in a pass of its own, so every loop fits in
	// registers. The halo reads its line at least 34 ticks back, so a whole
	// chunk of it can be worked out before the network runs.
	float xt[32], ht[32], xn[17], tk[17], nl[17], nr[17], ol[32], orr[32];
	unsigned char done[32];			// 1 where a 24 kHz tick completes a 12 kHz one
	for (unsigned i0 = 0; i0 < frames; i0 += 64u)
	{
		unsigned n = (frames - i0 < 64u) ? frames - i0 : 64u;
		const float* in_l = blk->in_l + i0;
		const float* in_r = blk->in_r + i0;

		// Pass 1: the input, a 24 kHz tick for every second frame (the
		// pair's average), low-cut
		unsigned nt = 0, ph0 = ph, j = 0;
		float ig = 0.25f * 0.28f * in_gain;			// Two frames, two channels; and down 11 dB, to match the other reverbs
#define IN_LP(j)	(in_l[j] + in_r[j])
#define IN_TICK(x) \
		{ \
			in_pk = fmaxf(in_pk, fabsf(x)); \
			in_lp += ((x) * ig - in_lp) * in_lp_c; \
			in_hp += (in_lp - in_hp) * lowc_c; \
			xt[nt++] = in_lp - in_hp; \
		}
		if (ph  &&  0u < n)							// The second frame of a pair left over
		{
			IN_TICK(acc + IN_LP(0))
			j = 1;
		}
		for (; j + 1u < n; j += 2u)
		{
			float a0 = IN_LP(j);
			IN_TICK(a0 + IN_LP(j + 1u))
		}
		if (j < n)
		{
			acc = IN_LP(j);
			ph = 1;
		}
		else
			ph = 0;
#undef IN_LP
#undef IN_TICK

		// Pass 2: the halo, from its line (written before this chunk)
		unsigned schecked = (sfilled + nt < kShiftSize);
		float shim_s = shim * s16;
		if (0.0f < shim)
		{
			for (unsigned t = 0; t < nt; t++)
			{
				// |sh_inc| < 1, so one step either way wraps it
				sh_phase += sh_inc;
				sh_phase += (sh_phase < 0.0f) ? 1.0f : 0.0f;
				sh_phase -= (1.0f <= sh_phase) ? 1.0f : 0.0f;
				float ha, hb;
				if (schecked)
				{
					float ph2h = sh_phase + ((sh_phase < 0.5f) ? 0.5f : -0.5f);
					ha = rd_frac(buf, O_SHIFT, kShiftSize - 1u, spos + t, sfilled + t, 34.0f + kWindow * sh_phase) * shim;
					hb = rd_frac(buf, O_SHIFT, kShiftSize - 1u, spos + t, sfilled + t, 34.0f + kWindow * ph2h) * shim;
				}
				else
				{
					// The heads are half a window apart: one index, one fraction
					float da = 34.0f + kWindow * sh_phase;
					unsigned ia = (unsigned)da;
					float f = da - (float)ia;
					unsigned ib = (sh_phase < 0.5f) ? ia + (unsigned)(0.5f * kWindow) : ia - (unsigned)(0.5f * kWindow);
					const short* sb = buf + O_SHIFT;
					unsigned at = spos + t;
					float a0 = (float)sb[(at - ia) & (kShiftSize - 1u)], a1 = (float)sb[(at - ia - 1u) & (kShiftSize - 1u)];
					float b0 = (float)sb[(at - ib) & (kShiftSize - 1u)], b1 = (float)sb[(at - ib - 1u) & (kShiftSize - 1u)];
					ha = (a0 + (a1 - a0) * f) * shim_s;			// (Raw units: shim_s scales them back)
					hb = (b0 + (b1 - b0) * f) * shim_s;
				}
				float wa = 1.0f - fabsf(2.0f * sh_phase - 1.0f);	// Triangles: the two always sum to 1
				ht[t] = tg_clamp(hb + (ha - hb) * wa, -1.0f, 1.0f);
			}
		}
		else
			for (unsigned t = 0; t < nt; t++)
				ht[t] = 0.0f;

		// Pass 3: down to 12 kHz (pairs of input plus halo), then the
		// pre-delay and diffusers
		unsigned nu = 0;
		for (unsigned t = 0; t < nt; t++)
		{
			float v = xt[t] + ht[t];
			done[t] = (unsigned char)ph2;
			if (ph2)
			{
				xn[nu++] = 0.5f * (acc12 + v);
				acc12 = 0.0f;
			}
			else
				acc12 = v;
			ph2 ^= 1u;
		}
		unsigned checked = (filled + nu < kPreSize);
		if (!checked)
		{
			// Full: no checks, lengths known at compile time
			short* pb = buf + O_PRE;
			short* d0 = buf + O_DIFF;
			short* d1b = buf + O_DIFF + kDiffSize;
			for (unsigned u = 0; u < nu; u++)
			{
				unsigned at = pos + u;
				float x = xn[u];
				pb[at & (kPreSize - 1u)] = tg_to_short(x);
				if (pre)
					x = (float)pb[(at - pre) & (kPreSize - 1u)] * s16;
				float dd = (float)d0[(at - 71u) & (kDiffSize - 1u)] * s16;
				float v = x + 0.6f * dd;
				d0[at & (kDiffSize - 1u)] = tg_to_short(v);
				x = dd - 0.6f * v;
				dd = (float)d1b[(at - 53u) & (kDiffSize - 1u)] * s16;
				v = x + 0.6f * dd;
				d1b[at & (kDiffSize - 1u)] = tg_to_short(v);
				xn[u] = dd - 0.6f * v;
			}
		}
		else for (unsigned u = 0; u < nu; u++)
		{
			unsigned at = pos + u;
			float x = xn[u];
			unsigned w = filled + u;
			buf[O_PRE + (at & (kPreSize - 1u))] = tg_to_short(x);
			if (pre)
				x = (checked  &&  w < pre) ? 0.0f : (float)buf[O_PRE + ((at - pre) & (kPreSize - 1u))] * s16;
			for (unsigned k = 0; k < 2; k++)
			{
				unsigned off = O_DIFF + k * kDiffSize;
				float dd = (checked  &&  w < k_diff_len[k]) ? 0.0f : (float)buf[off + ((at - k_diff_len[k]) & (kDiffSize - 1u))] * s16;
				float v = x + 0.6f * dd;
				buf[off + (at & (kDiffSize - 1u))] = tg_to_short(v);
				x = dd - 0.6f * v;
			}
			xn[u] = x;
		}

		// Pass 4: the network, in raw 16-bit units (its input scaled up
		// once, its outputs down once). Lines 0 and 2 read at fractional
		// delays, fixed for the block.
		if (checked)
		{
			// Still filling: zeros where nothing's been written yet
			for (unsigned u = 0; u < nu; u++)
			{
				unsigned w = filled + u;
				const short* r0 = buf + O_NET;
				float y0 = (w <= mi0 + 1u) ? 0.0f : (float)r0[(pos + u - mi0) & kNetMask] + mf0 * (float)(r0[(pos + u - mi0 - 1u) & kNetMask] - r0[(pos + u - mi0) & kNetMask]);
				float y1 = (w <= d1) ? 0.0f : (float)r0[kNetSize + ((pos + u - d1) & kNetMask)];
				float y2 = (w <= mi2 + 1u) ? 0.0f : (float)r0[2u * kNetSize + ((pos + u - mi2) & kNetMask)] + mf2 * (float)(r0[2u * kNetSize + ((pos + u - mi2 - 1u) & kNetMask)] - r0[2u * kNetSize + ((pos + u - mi2) & kNetMask)]);
				float y3 = (w <= d3) ? 0.0f : (float)r0[3u * kNetSize + ((pos + u - d3) & kNetMask)];
				NET_TICK
			}
		}
		else
		{
			for (unsigned u = 0; u < nu; u++)
			{
				const short* r0 = buf + O_NET;
				float a0 = (float)r0[(pos + u - mi0) & kNetMask], b0 = (float)r0[(pos + u - mi0 - 1u) & kNetMask];
				float a2 = (float)r0[2u * kNetSize + ((pos + u - mi2) & kNetMask)], b2 = (float)r0[2u * kNetSize + ((pos + u - mi2 - 1u) & kNetMask)];
				float y0 = a0 + (b0 - a0) * mf0;
				float y1 = (float)r0[kNetSize + ((pos + u - d1) & kNetMask)];
				float y2 = a2 + (b2 - a2) * mf2;
				float y3 = (float)r0[3u * kNetSize + ((pos + u - d3) & kNetMask)];
				NET_TICK
			}
		}
		pos += nu;
		filled = (filled + nu < kPreSize) ? filled + nu : kPreSize;

		// Pass 5: back up to 24 kHz (interpolated): the shifter's input
		// (Rise picks between the input and the tail), and the wet sound
		// (the network plus the halo)
		unsigned u = 0;
		float tks[32];
		for (unsigned t = 0; t < nt; t++)
		{
			float wl, wr;
			if (done[t])
			{
				tk_p = tk_c;
				tk_c = tk[u];
				n_pl = n_cl;
				n_pr = n_cr;
				n_cl = nl[u];
				n_cr = nr[u];
				u++;
				tks[t] = 0.5f * (tk_p + tk_c);
				wl = 0.5f * (n_pl + n_cl);
				wr = 0.5f * (n_pr + n_cr);
			}
			else
			{
				tks[t] = tk_c;
				wl = n_cl;
				wr = n_cr;
			}
			float h = 0.5f * ht[t];
			ol[t] = wl + h;
			orr[t] = wr + h;
		}
		if (0.0f < shim)
		{
			short* sb = buf + O_SHIFT;
			for (unsigned t = 0; t < nt; t++)
			{
				float sx = xt[t] + (tks[t] - xt[t]) * rise;
				sh_lp1 += (sx - sh_lp1) * sh_lp_c;
				sh_lp2 += (sh_lp1 - sh_lp2) * sh_lp_c;
				sh_hp += (sh_lp2 - sh_hp) * sh_hp_c;
				sb[(spos + t) & (kShiftSize - 1u)] = tg_to_short(sh_lp2 - sh_hp);
			}
		}
		spos += nt;
		sfilled = (sfilled + nt < kShiftSize) ? sfilled + nt : kShiftSize;

		// Pass 6: out, the frames between 24 kHz ticks interpolated
		float* out_l = blk->out_l + i0;
		float* out_r = blk->out_r + i0;
		unsigned t = 0;
		j = 0;
#define OUT(j, wl, wr) \
		{ \
			float il = in_l[j], ir = in_r[j]; \
			out_l[j] = il + ((wl) * dk - il) * mix; \
			out_r[j] = ir + ((wr) * dk - ir) * mix; \
			mix += mix_step; \
			dk += dk_step; \
		}
		if (ph0  &&  0u < n)						// This chunk starts on a tick
		{
			prev_l = cur_l;
			prev_r = cur_r;
			cur_l = ol[0];
			cur_r = orr[0];
			t = 1;
			OUT(0, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
			j = 1;
		}
		for (; j + 1u < n; j += 2u)
		{
			OUT(j, cur_l, cur_r)
			prev_l = cur_l;
			prev_r = cur_r;
			cur_l = ol[t];
			cur_r = orr[t];
			t++;
			OUT(j + 1u, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
		}
		if (j < n)
			OUT(j, cur_l, cur_r)
#undef OUT
		for (unsigned k = 0; k < nu; k++)				// (The 12 kHz network's output: enough to judge the tail by)
			peak = fmaxf(peak, fabsf(nl[k]) + fabsf(nr[k]));
	}

#undef NET_TICK
	st->pos = pos;
	st->filled = filled;
	st->spos = spos;
	st->sfilled = sfilled;
	st->acc12 = acc12;
	st->nprev[0] = n_pl;
	st->nprev[1] = n_pr;
	st->ncur[0] = n_cl;
	st->ncur[1] = n_cr;
	st->tprev = tk_p;
	st->tcur = tk_c;
	st->ph2 = ph2;
	st->damp[0] = tg_flush(dp0);
	st->damp[1] = tg_flush(dp1);
	st->damp[2] = tg_flush(dp2);
	st->damp[3] = tg_flush(dp3);
	st->sh_phase = sh_phase;
	st->sh_lp1 = tg_flush(sh_lp1);
	st->sh_lp2 = tg_flush(sh_lp2);
	st->sh_hp = tg_flush(sh_hp);
	st->in_lp = tg_flush(in_lp);
	st->in_hp = tg_flush(in_hp);
	st->acc = acc;
	st->prev[0] = prev_l;
	st->prev[1] = prev_r;
	st->cur[0] = cur_l;
	st->cur[1] = cur_r;
	st->ph = ph;
	st->tail_peak = peak;
	tg_ramp_end(&st->mix, p[kMix]);
	st->in_peak = 0.25f * in_pk;			// (Pairs of frames, both sides)
}

static unsigned halorise_tail(void* state)
{
	return 0.0002f < ((halorise_state*)state)->tail_peak;
}

const mp_fx_desc mp_halorise_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.halorise", "Halo Rise", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kShimmer, kDecay,
	sizeof(halorise_state), kBufShorts * sizeof(short),
	halorise_init, halorise_reset, halorise_process, halorise_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_halorise_desc);
