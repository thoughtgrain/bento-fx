//
//  abyssverb.c
//  Abyss Verb: one reverb from small rooms to vast halls. Decay sets both
//  how long it rings and how big the space is.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  An 8-line feedback delay network at 12 kHz, a quarter of the sample rate
//  (16-bit lines, to fit an insert's 64 KB and keep the work down; a tail
//  above about 5 kHz is mostly absorbed in a real room anyway). Short decays
//  shrink the line lengths too, so small settings sound like a room rather
//  than a short hall. Early (from Great Hall, which this replaced) taps six
//  panned reflections off the pre-delay line, spread with the space's size;
//  below 0.5 s of Decay they come in by themselves, to give a small room its
//  walls. Width scales the wet's side: 0 is mono, 150% is wider than the
//  network on its own (tail correlation 0.41 at 100%, about 0 at 150%). In the loop, a high shelf (Freq, Gain) sets how fast the
//  treble dies: Gain at 100% keeps it, lower values darken the tail. HPF and
//  LPF shape what goes in. As a Live FX it rings out after release,
//  shortened to at most 3 s.
//
//  1.2: Mod reads the two longest lines at slowly moving fractional delays,
//  which smooths the ringing of long tails. Freeze holds the tail (lossless,
//  no shelf, no new input) while engaged. The network sleeps when the input
//  and the tail are both below -80 dB.
//
//  1.3: Freeze is a latching button, and Wet, a button, takes the mix all
//  wet while it's held, for a wash out of a part.
//
//  Speed: every ring sits in the buffer at a fixed offset; the network ticks
//  once every four frames; the input is filtered once, in mono; each line's
//  gain is folded into its shelf; the output steps toward each tick's value
//  by a fixed amount per frame.
//

#include "../tg_dsp.h"

#define kLines		8
#define kPreSize	2048u		// 170 ms at 12 kHz
#define kModMax		9.0f		// Mod depth at 100%, ticks (0.75 ms)

enum { kDecay, kMix, kPre, kEarly, kFreq, kGain, kHPF, kLPF, kMod, kWidth, kDuck, kFreeze, kWet, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "dec",  "Decay", 0.2f,   30.0f,    2.5f,     mp_unit_none,    mp_curve_exp },	// Seconds
	{ "mix",  "Mix",   0.0f,   1.0f,     0.4f,     mp_unit_percent, mp_curve_linear },
	{ "pre",  "Pre",   0.0f,   150.0f,   15.0f,    mp_unit_ms,      mp_curve_linear },
	{ "early", "Early", 0.0f,  1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
	{ "freq", "Freq",  500.0f, 16000.0f, 4000.0f,  mp_unit_hz,      mp_curve_exp },
	{ "gain", "Gain",  0.0f,   1.0f,     0.5f,     mp_unit_percent, mp_curve_linear },
	{ "hpf",  "HPF",   20.0f,  2000.0f,  60.0f,    mp_unit_hz,      mp_curve_exp },
	{ "lpf",  "LPF",   500.0f, 20000.0f, 12000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mod",  "Mod",   0.0f,   1.0f,     0.25f,    mp_unit_percent, mp_curve_linear },
	{ "width", "Width", 0.0f,  1.5f,     1.0f,     mp_unit_percent, mp_curve_linear },
	{ "duck",  "Duck",  0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	TG_TOGGLE("freeze", "Freeze", 0.0f),
	TG_BUTTON("wet", "Wet"),			// Held: all wet, the dry out (a wash)
};


static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

// Full line lengths at 12 kHz, and where their rings sit (2048 shorts each)
static const unsigned k_len[kLines] = { 599, 727, 853, 967, 1103, 1249, 1361, 1499 };
static const unsigned k_off[kLines] = { 0, 2048, 4096, 6144, 8192, 10240, 12288, 14336 };
#define kRingMask	2047u
#define kPreOff		16384u
#define kDiff0Off	(kPreOff + kPreSize)
#define kDiff1Off	(kDiff0Off + 128u)
#define kBufShorts	(kDiff1Off + 256u)

// Early reflections at full size: times (ms after the pre-delay), gains,
// and where each sits (-1 left, 1 right). They scale with the space.
#define kTaps		6u
static const float k_er_ms[kTaps] = { 7.0f, 13.0f, 19.0f, 27.0f, 37.0f, 49.0f };
static const float k_er_gain[kTaps] = { 0.6f, 0.5f, 0.45f, 0.38f, 0.3f, 0.24f };
static const float k_er_side[kTaps] = { -1.0f, 1.0f, -0.6f, 0.7f, -0.3f, 0.4f };

typedef struct
{
	short*		buf;			// Every ring, at the offsets above
	float		sample_rate, core_rate;
	unsigned	pos, filled, phase;
	float		pending;		// Input summed so far toward the next tick
	float		shelf[kLines];
	float		scale;			// Line length scale for the decay
	float		gain[kLines];
	float		decay;
	float		cur_l, cur_r;	// The network's latest output
	float		dw_l, dw_r;		// Per-frame steps toward it
	float		w_l, w_r;		// The output now
	float		md[2];			// The modulated lines' delays now, ticks
	float		lfo;
	float		in_hp, in_lp;	// Mono input filters
	float		tail_peak;
	unsigned	quiet, hold;
	float		mix;
	float		wet_mk;			// The full-wet makeup (dB) last block ended on
	tg_duck		duck;
	float		in_peak;		// Last block's input peak (L + R), for Duck
	unsigned	primed;
} abyssverb_state;

// Per-block settings for the network
typedef struct
{
	unsigned	len[kLines - 2];	// The six fixed lines' lengths, ticks
	float		lo[kLines];		// Shelf: the line's output is lo * low + hi * t
	float		hi[kLines];
	float		sc;				// Shelf low-pass coefficient
	float		md_step[2];
	unsigned	pre;			// Pre-delay, ticks
	unsigned	er[kTaps];		// Early reflection taps, ticks
	float		er_l[kTaps], er_r[kTaps];	// Their gains into each side
	unsigned	early;			// Whether they're on
	float		width;			// The wet's side gain
} core_set;


static inline __attribute__((always_inline)) void hadamard8(float* x)
{
	float a0 = x[0] + x[1], a1 = x[0] - x[1], a2 = x[2] + x[3], a3 = x[2] - x[3];
	float a4 = x[4] + x[5], a5 = x[4] - x[5], a6 = x[6] + x[7], a7 = x[6] - x[7];
	float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
	float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
	// (Unscaled: the 1/sqrt(8) that makes it lossless is folded into the
	// line gains, so it costs nothing here)
	x[0] = b0 + b4; x[1] = b1 + b5; x[2] = b2 + b6; x[3] = b3 + b7;
	x[4] = b0 - b4; x[5] = b1 - b5; x[6] = b2 - b6; x[7] = b3 - b7;
}

static void abyssverb_reset(void* state)
{
	abyssverb_state* st = (abyssverb_state*)state;
	short* buf = st->buf;
	float sr = st->sample_rate, cr = st->core_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->buf = buf;
	st->sample_rate = sr;
	st->core_rate = cr;
	st->hold = hold;
	st->scale = 1.0f;
	st->md[0] = (float)k_len[6];
	st->md[1] = (float)k_len[7];
}

static void abyssverb_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Abyss Verb 1.2.0");
	abyssverb_state* st = (abyssverb_state*)state;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = info->sample_rate * 0.25f;
	st->hold = tg_hold_blocks(0.4f, info->sample_rate);	// Pre-delay and the longest line
	abyssverb_reset(state);
}

// Line length scale and gains for a decay time
static void set_decay(abyssverb_state* st, float decay)
{
	// 0.2 s: 45% of full length (a small room); 3 s and up: full length
	float scale = tg_clamp(0.45f + 0.55f * logf(decay / 0.2f) / logf(15.0f), 0.45f, 1.0f);
	for (unsigned i = 0; i < kLines; i++)
	{
		float len = tg_floor((float)k_len[i] * scale);
		st->gain[i] = expf(-6.9077553f * len / (decay * st->core_rate));
	}
	st->scale = scale;
	st->decay = decay;
}

// Read a ring d ticks back (silence where nothing's written yet, while checked), or write now.
// The network runs in short units (x 32767), so reads and writes need no scaling.
#define RD(off, mask, d)	((checked && filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))])
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_short_raw(v))

// One tick of the network at 12 kHz
static inline __attribute__((always_inline)) void core_tick(abyssverb_state* st, float x, const core_set* cs, unsigned checked)
{
	short* const buf = st->buf;
	unsigned pos = st->pos;
	unsigned filled = st->filled;
	x *= 32767.0f;

	WR(kPreOff, kPreSize - 1u, x);
	filled++;
	float er_l = 0.0f, er_r = 0.0f;
	if (cs->early)
	{
#pragma GCC unroll 6
		for (unsigned i = 0; i < kTaps; i++)
		{
			float t = RD(kPreOff, kPreSize - 1u, cs->er[i]);
			er_l += t * cs->er_l[i];
			er_r += t * cs->er_r[i];
		}
	}
	if (cs->pre != 0u)
		x = RD(kPreOff, kPreSize - 1u, cs->pre);
	filled--;

	float d0 = RD(kDiff0Off, 127u, 73u);
	float v0 = x + 0.65f * d0;
	WR(kDiff0Off, 127u, v0);
	x = d0 - 0.65f * v0;
	float d1 = RD(kDiff1Off, 255u, 188u);
	float v1 = x + 0.6f * d1;
	WR(kDiff1Off, 255u, v1);
	x = d1 - 0.6f * v1;

	float o[kLines];
#pragma GCC unroll 6
	for (unsigned i = 0; i < kLines - 2u; i++)
		o[i] = RD(k_off[i], kRingMask, cs->len[i]);
#pragma GCC unroll 2
	for (unsigned j = 0; j < 2u; j++)
	{
		float d = st->md[j];
		unsigned di = (unsigned)d;
		float fr = d - (float)di;
		float a = RD(k_off[6 + j], kRingMask, di);
		float b = RD(k_off[6 + j], kRingMask, di + 1u);
		o[6 + j] = a + (b - a) * fr;
		st->md[j] = d + cs->md_step[j];
	}

	// High shelf with the line's decay gain folded in: lo * low + hi * t
	float m[kLines];
	float sc = cs->sc;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
	{
		float low = st->shelf[i] + (o[i] - st->shelf[i]) * sc;
		st->shelf[i] = low;
		m[i] = cs->lo[i] * low + cs->hi[i] * o[i];
	}
	hadamard8(m);
	float xin = 0.35f * x;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
		WR(k_off[i], kRingMask, m[i] + ((i & 2u) ? -xin : xin));

	const float out_scale = 0.5f / 32767.0f;
	float yl = (o[0] + o[2] - o[4] + o[6] + 0.5f * o[1] + er_l) * out_scale;
	float yr = (o[1] + o[3] - o[5] + o[7] + 0.5f * o[2] + er_r) * out_scale;
	float mid = 0.5f * (yl + yr), side = 0.5f * (yl - yr) * cs->width;
	yl = mid + side;
	yr = mid - side;
	st->dw_l = (yl - st->cur_l) * 0.25f;
	st->dw_r = (yr - st->cur_r) * 0.25f;
	st->cur_l = yl;
	st->cur_r = yr;
	st->pos = pos + 1u;
	if (filled < kPreSize)
		st->filled = filled + 1u;
}

#undef RD
#undef WR

static __attribute__((noinline)) void tick_checked(abyssverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 1u);
}

static __attribute__((noinline)) void tick_fast(abyssverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 0u);
}

// The full-wet makeup, by Decay (dB at 0.2, 0.4, 0.8, 1.5, 2.5, 5, 10 and
// 20 s), measured on a drum mix: a short tail carries less energy than the
// dry it replaces, so at 100% Mix short settings came out 6-9 dB down.
static const float k_wet_db[8] = { 5.2f, 7.3f, 8.3f, 6.2f, 6.9f, 2.9f, 1.2f, 0.0f };
static const float k_wet_s[8] = { 0.2f, 0.4f, 0.8f, 1.5f, 2.5f, 5.0f, 10.0f, 20.0f };

static float full_wet_makeup(float decay)
{
	if (decay <= k_wet_s[0])
		return k_wet_db[0];
	for (unsigned i = 1; i < 8u; i++)
		if (decay < k_wet_s[i])
			return k_wet_db[i - 1u] + (k_wet_db[i] - k_wet_db[i - 1u]) * (decay - k_wet_s[i - 1u]) / (k_wet_s[i] - k_wet_s[i - 1u]);
	return 0.0f;
}

// The wet's gain: full by 50% Mix (the dry stays full up to there), and past
// 50%, as the dry fades out, the makeup comes in, all of it at 100%
static float wet_gain(float mix, float mk_db)
{
	float over = tg_clamp(2.0f * mix - 1.0f, 0.0f, 1.0f);
	return tg_clamp(2.0f * mix, 0.0f, 1.0f) * tg_db(mk_db * over);
}

static void abyssverb_process(void* state, const mp_fx_block* blk)
{
	abyssverb_state* st = (abyssverb_state*)state;
	const float* p = blk->params;
	float wet_copy[kParamCount];
	if (tg_on(p[kWet]))
		p = tg_override(p, wet_copy, kParamCount, kMix, 1.0f);
	unsigned frames = blk->frames;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;

	unsigned freeze = blk->engaged  &&  tg_choice(p[kFreeze]);
	float decay = freeze ? 600.0f : p[kDecay];
	if (!blk->engaged  &&  3.0f < decay)
		decay = 3.0f;
	if (decay != st->decay)
	{
		float scale = st->scale;
		set_decay(st, decay);
		if (freeze)
			st->scale = scale;			// Freeze keeps the room's size
	}

	// Mix: dry full up to 50%, wet full from 50%; ramped
	float mix0 = st->primed ? st->mix : p[kMix];
	float mk1 = full_wet_makeup(p[kDecay]);
	float mk0 = st->primed ? st->wet_mk : mk1;
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = wet_gain(mix0, mk0);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (wet_gain(p[kMix], mk1) - wet) / (float)frames;
	st->mix = p[kMix];
	st->wet_mk = mk1;
	// Duck: the wet dips while the input plays (folded into the wet's ramp)
	{
		float dk_step, dk0 = tg_duck_run(&st->duck, 0.5f * st->in_peak, p[kDuck], frames, st->sample_rate, &dk_step);
		float wet1 = (wet + wet_step * (float)frames) * (dk0 + dk_step * (float)frames);
		wet *= dk0;
		wet_step = (wet1 - wet) / (float)frames;
	}
	st->primed = 1;

	// Asleep: input and tail below -80 dB long enough that nothing's in flight
	if (tg_idle(&st->quiet, st->hold, freeze ? 1.0f : st->tail_peak, blk))
	{
		for (unsigned i = 0; i < frames; i++)
		{
			out_l[i] = in_l[i] * dry;
			out_r[i] = in_r[i] * dry;
			dry += dry_step;
		}
		st->w_l = st->w_r = st->dw_l = st->dw_r = st->cur_l = st->cur_r = 0.0f;
		return;
	}

	core_set cs;
	float scale = st->scale;
	for (unsigned i = 0; i < kLines - 2u; i++)
		cs.len[i] = (unsigned)((float)k_len[i] * scale);
	float ms = 0.001f * st->core_rate;
	cs.pre = (unsigned)(p[kPre] * ms + 0.5f);
	// Early: the control, or below 0.5 s of Decay at least enough to give a
	// small room its walls (all of it at 0.2 s)
	float early = fmaxf(p[kEarly], tg_clamp((0.5f - p[kDecay]) * (1.0f / 0.3f), 0.0f, 1.0f));
	cs.early = (0.0f < early);
	for (unsigned i = 0; i < kTaps; i++)
	{
		unsigned t = cs.pre + (unsigned)(k_er_ms[i] * scale * ms + 0.5f);
		cs.er[i] = (t < kPreSize - 1u) ? t : kPreSize - 1u;
		float g = 1.2f * early * k_er_gain[i];
		cs.er_l[i] = g * (0.5f - 0.5f * k_er_side[i]);
		cs.er_r[i] = g * (0.5f + 0.5f * k_er_side[i]);
	}
	cs.width = tg_clamp(p[kWidth], 0.0f, 1.5f);
	cs.sc = tg_onepole_coef(fminf(p[kFreq], 0.4f * st->core_rate), st->core_rate);
	float sg = freeze ? 1.0f : 0.3f + 0.7f * p[kGain];	// Never fully dark: the tail stays a reverb
	for (unsigned i = 0; i < kLines; i++)
	{
		cs.hi[i] = sg * st->gain[i] * 0.35355339f;			// With the matrix's 1/sqrt(8)
		cs.lo[i] = (1.0f - sg) * st->gain[i] * 0.35355339f;
	}

	// Mod: one slow LFO (0.4 Hz), the second line a quarter cycle behind;
	// the delays move linearly across the block
	float lfo = st->lfo + 0.4f * (float)frames / st->sample_rate;
	if (1.0f <= lfo)
		lfo -= 1.0f;
	st->lfo = lfo;
	float depth = 0.5f * kModMax * p[kMod];
	float ticks = (float)frames * 0.25f;
	for (unsigned j = 0; j < 2u; j++)
	{
		float target = tg_floor((float)k_len[6 + j] * scale) + depth * (1.0f + tg_sin1(tg_wrap(lfo + 0.25f * (float)j)));
		cs.md_step[j] = (target - st->md[j]) / ticks;
	}

	// Input: mono, high-passed, then low-passed (at LPF, or 4.5 kHz at most so
	// the quarter-rate network doesn't alias)
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float lp_coef = tg_onepole_coef(fminf(p[kLPF], 4500.0f), st->sample_rate);
	float feed = (blk->engaged  &&  !freeze) ? (0.5f * 0.25f) : 0.0f;	// Mono, averaged over four frames

	float in_hp = st->in_hp, in_lp = st->in_lp, acc = st->pending;
	float wl = st->w_l, wr = st->w_r, dwl = st->dw_l, dwr = st->dw_r;
	unsigned phase = st->phase;				// 0..3: where we are in the four frames of a tick
	unsigned checked = (st->filled < kPreSize);
	float peak = 0.0f;

	// The network ticks once every four frames; the output steps in a
	// straight line between ticks, four frames behind
	float in_pk = 0.0f;
	for (unsigned i = 0; i < frames; i++)
	{
		float xl = in_l[i], xr = in_r[i];
		float x = xl + xr;
		in_pk = fmaxf(in_pk, fabsf(x));
		in_hp += (x - in_hp) * hp_coef;
		in_lp += ((x - in_hp) - in_lp) * lp_coef;
		acc += in_lp;

		wl += dwl;
		wr += dwr;
		if (++phase == 4u)
		{
			wl = st->cur_l;					// Exactly where the steps were heading
			wr = st->cur_r;
			if (checked)
			{
				tick_checked(st, acc * feed, &cs);
				checked = (st->filled < kPreSize);
			}
			else
				tick_fast(st, acc * feed, &cs);
			peak = fmaxf(peak, fmaxf(fabsf(st->cur_l), fabsf(st->cur_r)));
			dwl = st->dw_l;
			dwr = st->dw_r;
			acc = 0.0f;
			phase = 0;
		}

		out_l[i] = tg_safe(xl * dry + wl * wet);
		out_r[i] = tg_safe(xr * dry + wr * wet);
		dry += dry_step;
		wet += wet_step;
	}
	st->phase = phase;
	st->pending = acc;
	st->in_peak = in_pk;
	st->w_l = wl;
	st->w_r = wr;

	st->tail_peak = peak;
	st->in_hp = tg_flush(in_hp);
	st->in_lp = tg_flush(in_lp);
	for (unsigned k = 0; k < kLines; k++)
		st->shelf[k] = tg_flush(st->shelf[k]);
}

static unsigned abyssverb_tail(void* state)
{
	return 0.0002f < ((abyssverb_state*)state)->tail_peak;
}

const mp_fx_desc mp_abyssverb_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.abyssverb", "Abyss Verb", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDecay, kMix,
	sizeof(abyssverb_state), kBufShorts * sizeof(short),
	abyssverb_init, abyssverb_reset, abyssverb_process, abyssverb_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_abyssverb_desc);
