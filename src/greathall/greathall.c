//
//  greathall.c
//  Great Hall: a reverb for big spaces, with early reflections, pre-delay
//  and long, smooth tails.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  How it stays light: the reverb runs at a quarter of the sample rate
//  (12 kHz), in 16-bit lines. The input is low-passed and averaged in
//  fours; the output is interpolated back up. A hall's tail above about
//  5 kHz is mostly absorbed in a real room anyway, so it isn't missed, and
//  the network does a quarter of the work it would at full rate. When the
//  input and the tail are both below -80 dB, the core sleeps.
//
//  The core is an 8-line feedback delay network: eight delay lines whose
//  outputs are mixed together (a Hadamard matrix) and fed back, each through
//  a damping low-pass. Each line's gain is set so the tail falls 60 dB in
//  Size seconds. Early reflections are taps on the pre-delay line. As a Live
//  FX the tail rings out after release (shortened to at most 3 s then).
//
//  1.2: the two longest lines are read at slowly moving fractional delays
//  (Mod), which breaks up the metallic ringing a fixed network gets on long
//  tails. The input's side (L - R) feeds the odd lines, so a wide source
//  stays wide in the tail. Freeze holds the tail: lossless feedback, no
//  damping, no new input. It only holds while engaged; on release it rings
//  out like any other tail.
//

#include "../tg_dsp.h"

#define kLines		8
#define kPreSize	4096u		// 341 ms at 12 kHz

enum { kSize, kMix, kPre, kEarly, kDamp, kHPF, kLPF, kMod, kFreeze, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "size",  "Size",  0.5f,   20.0f,    4.0f,     mp_unit_none,    mp_curve_exp },	// Decay, seconds
	{ "mix",   "Mix",   0.0f,   1.0f,     0.4f,     mp_unit_percent, mp_curve_linear },
	{ "pre",   "Pre",   0.0f,   100.0f,   20.0f,    mp_unit_ms,      mp_curve_linear },
	{ "early", "Early", 0.0f,   1.0f,     0.4f,     mp_unit_percent, mp_curve_linear },
	{ "damp",  "Damp",  0.0f,   1.0f,     0.45f,    mp_unit_percent, mp_curve_linear },
	{ "hpf",   "HPF",   20.0f,  1000.0f,  80.0f,    mp_unit_hz,      mp_curve_exp },
	{ "lpf",   "LPF",   1000.0f, 20000.0f, 9000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mod",   "Mod",   0.0f,   1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
	{ "freeze", "Freeze", 0.0f, 1.0f,     0.0f,     mp_unit_choice,  mp_curve_linear },
	TG_MOD_PARAMS(7),
};

// The mod LFO's destinations (Dest 1, 2, ...): Size, Damp, LPF, HPF, Early, Mod, Mix
static const unsigned char k_mod_to[] = { kSize, kDamp, kLPF, kHPF, kEarly, kMod, kMix };
static const char* const k_mod_names[] = { "Off", "Size", "Damp", "LPF", "HPF", "Early", "Mod", "Mix" };

static const char* const k_off_on[] = { "Off", "On" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, k_off_on, TG_MOD_CHOICES(k_mod_names) };

// Line lengths at 12 kHz, and the power-of-two rings that hold them. All the
// rings sit in the buffer at fixed offsets, so every read and write below
// works with constants.
static const unsigned k_len[kLines] = { 761, 887, 997, 1153, 1307, 1451, 1597, 1753 };	// At 12 kHz
static const unsigned k_ring[kLines] = { 2048, 2048, 2048, 2048, 2048, 2048, 2048, 2048 };
static const unsigned k_off[kLines] = { 0, 2048, 4096, 6144, 8192, 10240, 12288, 14336 };
#define kPreOff		16384u
#define kDiff0Off	(kPreOff + kPreSize)
#define kDiff1Off	(kDiff0Off + 128u)
#define kSideOff	(kDiff1Off + 256u)		// The side signal's pre-delay
#define kBufShorts	(kSideOff + kPreSize)
#define kModMax		9.0f					// Mod depth at 100%, ticks (0.75 ms)

// Early reflections: times (ms after pre-delay), gains, and side (-1 left, 1 right)
static const float k_er_ms[6] = { 7.0f, 13.0f, 19.0f, 27.0f, 37.0f, 49.0f };
static const float k_er_gain[6] = { 0.6f, 0.5f, 0.45f, 0.38f, 0.3f, 0.24f };
static const float k_er_side[6] = { -1.0f, 1.0f, -0.6f, 0.7f, -0.3f, 0.4f };

typedef struct
{
	short*		buf;			// Every ring, at the offsets above
	float		sample_rate;
	float		core_rate;
	unsigned	pos, filled;	// Core-rate counters
	unsigned	odd;
	float		acc_l, acc_r;
	float		damp[kLines];
	float		gain[kLines];
	float		cur_l, cur_r;	// The core's latest output
	float		prev_l, prev_r;	// Per-frame steps toward it
	float		w_l, w_r;		// The interpolated output now
	float		aa_coef;		// Anti-alias low-pass before the core
	tg_bq_state	aa_s[2];
	float		lp[2], hp[2], up[2];
	float		acc_side;
	float		lfo;			// Mod LFO phase, 0..1
	float		md[2];			// The two modulated lines' delays now, ticks
	float		tail_peak;
	unsigned	erk;			// This block's tick count so far, for erb
	unsigned	quiet, hold;	// Silent blocks so far, and how many before sleeping
	float		decay;			// The decay the gains were set for
	tg_ramp		mix;
	unsigned	primed;
	tg_mod		mod;			// The mod LFO
} greathall_state;


static inline __attribute__((always_inline)) void hadamard8(float* x)
{
	// Three butterfly stages, written out
	float a0 = x[0] + x[1], a1 = x[0] - x[1], a2 = x[2] + x[3], a3 = x[2] - x[3];
	float a4 = x[4] + x[5], a5 = x[4] - x[5], a6 = x[6] + x[7], a7 = x[6] - x[7];
	float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
	float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
	// (Unscaled: the 1/sqrt(8) that makes it lossless is folded into the
	// line gains, so it costs nothing here)
	x[0] = b0 + b4; x[1] = b1 + b5; x[2] = b2 + b6; x[3] = b3 + b7;
	x[4] = b0 - b4; x[5] = b1 - b5; x[6] = b2 - b6; x[7] = b3 - b7;
}

static void greathall_reset(void* state)
{
	greathall_state* st = (greathall_state*)state;
	st->pos = st->filled = st->odd = 0;
	st->acc_l = st->acc_r = 0.0f;
	for (unsigned i = 0; i < kLines; i++)
		st->damp[i] = st->gain[i] = 0.0f;
	st->cur_l = st->cur_r = st->prev_l = st->prev_r = st->w_l = st->w_r = 0.0f;
	memset(st->aa_s, 0, sizeof(st->aa_s));
	st->lp[0] = st->lp[1] = st->hp[0] = st->hp[1] = st->up[0] = st->up[1] = 0.0f;
	st->acc_side = 0.0f;
	st->lfo = 0.0f;
	st->md[0] = (float)k_len[6];
	st->md[1] = (float)k_len[7];
	st->tail_peak = 0.0f;
	st->quiet = 0;
	st->decay = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void greathall_init(void* state, const mp_init_info* info)
{
	greathall_state* st = (greathall_state*)state;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = info->sample_rate * 0.25f;
	st->aa_coef = tg_onepole_coef(4500.0f, info->sample_rate);
	st->hold = tg_hold_blocks(0.4f, info->sample_rate);	// Pre-delay, reflections and the longest line
	greathall_reset(state);
}

// The ring at offset off (size mask + 1): read d ticks back, or write now.
// While the rings fill (checked), frames not written yet read as silence.
// The network runs in short units (x 32767), so reads and writes need no scaling
#define RD(off, mask, d)	((checked && filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))])
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_short_raw(v))

// Per-block settings for the core
typedef struct
{
	unsigned	pre;			// Pre-delay, ticks
	unsigned	er[6];			// Early reflection taps, ticks
	float		er_l[6], er_r[6];	// Their gains into each side
	float		keep;			// Damping: z = keep * z + dg[i] * t
	float		dg[kLines];		// (1 - keep) times each line's decay gain
	float		hp;				// Output high-pass coefficient, at the core rate
	float		lp;				// Output low-pass (LPF), at the core rate
	float		md_step[2];		// Per-tick change in the modulated delays
	unsigned	early;			// Whether the early reflections are on
	unsigned	batched;		// They're worked out for the whole block up front (erb)
	const float* erb_l;			// ... one value per tick of the block
	const float* erb_r;
} core_set;

// One tick of the reverb at 12 kHz. Inlined twice: with checked reads while
// the rings fill, and without once they have.
static inline __attribute__((always_inline)) void core_tick(greathall_state* st, float x, float side, const core_set* cs, unsigned checked)
{
	short* const buf = st->buf;
	unsigned pos = st->pos;
	unsigned filled = st->filled;
	x *= 32767.0f;
	side *= 32767.0f;

	WR(kPreOff, kPreSize - 1u, x);
	WR(kSideOff, kPreSize - 1u, side);
	if (cs->pre != 0u)
	{
		filled++;
		x = RD(kPreOff, kPreSize - 1u, cs->pre);
		side = RD(kSideOff, kPreSize - 1u, cs->pre);
		filled--;
	}

	// Diffuse the input a little before it enters the network
	float d0 = RD(kDiff0Off, 127u, 53u);
	float v0 = x + 0.6f * d0;
	WR(kDiff0Off, 127u, v0);
	x = d0 - 0.6f * v0;
	float d1 = RD(kDiff1Off, 255u, 167u);
	float v1 = x + 0.6f * d1;
	WR(kDiff1Off, 255u, v1);
	x = d1 - 0.6f * v1;

	float o[kLines];
	float keep = cs->keep;
	// The two longest lines read at moving fractional delays (linear interpolation)
	float tm[2];
#pragma GCC unroll 2
	for (unsigned j = 0; j < 2u; j++)
	{
		float d = st->md[j];
		unsigned di = (unsigned)d;
		float fr = d - (float)di;
		float a = RD(k_off[6 + j], 2047u, di);
		float b = RD(k_off[6 + j], 2047u, di + 1u);
		tm[j] = a + (b - a) * fr;
		st->md[j] = d + cs->md_step[j];
	}

#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
	{
		float t = (i < 6u) ? RD(k_off[i], k_ring[i] - 1u, k_len[i]) : tm[i - 6u];
		float z = keep * st->damp[i] + cs->dg[i] * t;	// Damped, with the decay gain in
		st->damp[i] = z;
		o[i] = z;
	}
	float y_l = o[0] - o[2] + o[4] - o[6] + 0.5f * (o[1] - o[5]);
	float y_r = o[1] - o[3] + o[5] - o[7] + 0.5f * (o[2] - o[6]);

	float m[kLines];
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
		m[i] = o[i];
	hadamard8(m);
	float xin = 0.35f * x;
	float sin_ = 0.35f * side;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
		WR(k_off[i], k_ring[i] - 1u, m[i] + ((i & 1u) ? sin_ - xin : xin));

	// Early reflections, panned (whole-tick taps; their times needn't be finer)
	float er_l = 0.0f, er_r = 0.0f;
	filled++;
	if (cs->batched)
	{
		er_l = cs->erb_l[st->erk];
		er_r = cs->erb_r[st->erk];
	}
	else if (cs->early)
	{
#pragma GCC unroll 6
		for (unsigned e = 0; e < 6u; e++)
		{
			float v = RD(kPreOff, kPreSize - 1u, cs->er[e]);
			er_l += v * cs->er_l[e];
			er_r += v * cs->er_r[e];
		}
	}

	// The output high-pass runs here, at the core rate
	float wl = (1.4142136f * y_l + er_l) * (1.0f / 32767.0f);	// 0.5 x sqrt(8): the lines run 1/sqrt(8) low
	float wr = (1.4142136f * y_r + er_r) * (1.0f / 32767.0f);	// 0.5 x sqrt(8): the lines run 1/sqrt(8) low
	float ll = st->lp[0], lr = st->lp[1];
	ll += (wl - ll) * cs->lp;
	lr += (wr - lr) * cs->lp;
	st->lp[0] = ll;
	st->lp[1] = lr;
	float hl = st->hp[0], hr = st->hp[1];
	hl += (ll - hl) * cs->hp;
	hr += (lr - hr) * cs->hp;
	st->hp[0] = hl;
	st->hp[1] = hr;
	st->prev_l = (ll - hl - st->cur_l) * 0.25f;	// The step per frame toward the new output
	st->prev_r = (lr - hr - st->cur_r) * 0.25f;
	st->cur_l = ll - hl;
	st->cur_r = lr - hr;

	st->pos = pos + 1u;
	st->erk++;
	if (filled <= kPreSize)
		st->filled = filled;
}

#undef RD
#undef WR

// The two versions, as functions: called once per pair of frames, so the
// call costs little, and the code exists only twice
static __attribute__((noinline)) void tick_checked(greathall_state* st, float x, float side, const core_set* cs)
{
	core_tick(st, x, side, cs, 1u);
}

static __attribute__((noinline)) void tick_fast(greathall_state* st, float x, float side, const core_set* cs)
{
	core_tick(st, x, side, cs, 0u);
}

static void greathall_process(void* state, const mp_fx_block* blk)
{
	greathall_state* st = (greathall_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;

	// Line gains for the decay time; shortened while ringing out as a Live FX.
	// Freeze (while engaged) is a decay long enough to hold, with no damping.
	unsigned freeze = blk->engaged  &&  tg_choice(p[kFreeze]);
	float decay = freeze ? 600.0f : p[kSize];
	if (!blk->engaged  &&  3.0f < decay)
		decay = 3.0f;
	if (decay != st->decay)
	{
		for (unsigned i = 0; i < kLines; i++)
			st->gain[i] = tg_pow2(-9.9657843f * (float)k_len[i] / (decay * st->core_rate));	// 10^(-3 len / (decay rate)), fast: Size can be moved by the LFO
		st->decay = decay;
	}

	core_set cs;
	float ms = 0.001f * st->core_rate;
	cs.pre = (unsigned)(p[kPre] * ms + 0.5f);
	float early = p[kEarly];
	for (unsigned e = 0; e < 6u; e++)
	{
		cs.er[e] = cs.pre + (unsigned)(k_er_ms[e] * ms + 0.5f);
		cs.er_l[e] = early * k_er_gain[e] * (1.0f - k_er_side[e]) * 0.5f;
		cs.er_r[e] = early * k_er_gain[e] * (1.0f + k_er_side[e]) * 0.5f;
	}
	float damp = freeze ? 1.0f : tg_onepole_coef(fminf(18000.0f * tg_exp2(-3.6f * p[kDamp]), 0.45f * st->core_rate), st->core_rate);	// 18 kHz .. 1.5 kHz
	cs.keep = 1.0f - damp;
	for (unsigned i = 0; i < kLines; i++)
		cs.dg[i] = damp * st->gain[i] * 0.35355339f;		// With the matrix's 1/sqrt(8)
	cs.early = (0.0f < early);
	cs.hp = tg_onepole_coef(p[kHPF], st->core_rate);

	// Mod: one slow LFO (0.5 Hz), the second line a quarter cycle behind.
	// The delays move linearly across the block toward where the LFO will be.
	float lfo = st->lfo + 0.5f * (float)frames / st->sample_rate;
	if (1.0f <= lfo)
		lfo -= 1.0f;
	st->lfo = lfo;
	float depth = 0.5f * kModMax * p[kMod];
	float ticks = (float)frames * 0.25f;
	for (unsigned j = 0; j < 2u; j++)
	{
		float target = (float)k_len[6 + j] + depth * (1.0f + tg_sin1(tg_wrap(lfo + 0.25f * (float)j)));
		cs.md_step[j] = (target - st->md[j]) / ticks;
	}

	// The LPF knob, at the core rate (5.4 kHz at most); the linear interpolation
	// back up to 48 kHz smooths the steps
	cs.lp = tg_onepole_coef(fminf(p[kLPF], 0.45f * st->core_rate), st->core_rate);
	float aa_coef = st->aa_coef;
	float feed = (blk->engaged  &&  !freeze) ? (0.5f * 0.25f) : 0.0f;		// Mono (L + R) / 2, averaged over four frames

	// Mix: dry full up to 50%, wet full from 50%; ramped
	float mix0 = st->primed ? st->mix.value : p[kMix];
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (tg_clamp(2.0f * p[kMix], 0.0f, 1.0f) - wet) / (float)frames;
	st->mix.value = p[kMix];
	st->primed = 1;

	float aa = st->aa_s[0].z1, acc = st->acc_l;
	float accs = st->acc_side;
	unsigned phase = st->odd;				// 0..3: where we are in the four frames of a tick
	float wl = st->w_l, wr = st->w_r, dwl = st->prev_l, dwr = st->prev_r;
	unsigned checked = (st->filled < kPreSize);

	// The early reflections for every tick of this block, up front. The
	// shortest is 7 ms (84 ticks) and a block is at most 32 ticks, so all
	// they read was written before the block began; worked out here, in a
	// loop with registers to spare, they cost far less than inside the tick.
	// (While the ring is still filling, the tick works them out itself.)
	float erb_l[40], erb_r[40];
	unsigned n_ticks = (phase + frames) >> 2;
	cs.batched = cs.early  &&  !checked  &&  n_ticks <= 40u;
	st->erk = 0;
	if (cs.batched)
	{
		const short* pre = st->buf + kPreOff;
		const unsigned m = kPreSize - 1u;
		unsigned i0 = st->pos - cs.er[0], i1 = st->pos - cs.er[1], i2 = st->pos - cs.er[2];
		unsigned i3 = st->pos - cs.er[3], i4 = st->pos - cs.er[4], i5 = st->pos - cs.er[5];
		const float l0 = cs.er_l[0], l1 = cs.er_l[1], l2 = cs.er_l[2], l3 = cs.er_l[3], l4 = cs.er_l[4], l5 = cs.er_l[5];
		const float r0 = cs.er_r[0], r1 = cs.er_r[1], r2 = cs.er_r[2], r3 = cs.er_r[3], r4 = cs.er_r[4], r5 = cs.er_r[5];
		for (unsigned k = 0; k < n_ticks; k++)
		{
			float a = (float)pre[i0++ & m], b = (float)pre[i1++ & m], c = (float)pre[i2++ & m];
			float d = (float)pre[i3++ & m], e = (float)pre[i4++ & m], f = (float)pre[i5++ & m];
			erb_l[k] = a * l0 + b * l1 + c * l2 + d * l3 + e * l4 + f * l5;
			erb_r[k] = a * r0 + b * r1 + c * r2 + d * r3 + e * r4 + f * r5;
		}
	}
	cs.erb_l = erb_l;
	cs.erb_r = erb_r;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	float peak = 0.0f;

	// Silence: no input above -80 dB and the tail below it, for long enough
	// that nothing is still in flight. The core sleeps; the output is dry.
	if (tg_idle(&st->quiet, st->hold, freeze ? 1.0f : st->tail_peak, blk))
	{
		for (unsigned i = 0; i < frames; i++)
		{
			out_l[i] = in_l[i] * dry;
			out_r[i] = in_r[i] * dry;
			dry += dry_step;
		}
		st->w_l = st->w_r = st->prev_l = st->prev_r = st->cur_l = st->cur_r = 0.0f;
		return;
	}

	// The core ticks once every four frames (12 kHz). Each frame's output
	// steps from the tick before last toward the last one, so the output is
	// a straight line between ticks, four frames behind.
	for (unsigned i = 0; i < frames; i++)
	{
		float xl = in_l[i], xr = in_r[i];
		aa += ((xl + xr) - aa) * aa_coef;		// Anti-alias: one pole at 4.5 kHz, plus averaging four
		acc += aa;
		accs += xl - xr;						// The side: averaging four is filter enough

		wl += dwl;
		wr += dwr;
		if (++phase == 4u)
		{
			wl = st->cur_l;					// Exactly where the steps were heading
			wr = st->cur_r;
			if (checked)
			{
				tick_checked(st, acc * feed, accs * feed, &cs);
				checked = (st->filled < kPreSize);
			}
			else
				tick_fast(st, acc * feed, accs * feed, &cs);
			peak = fmaxf(peak, fmaxf(fabsf(st->cur_l), fabsf(st->cur_r)));
			dwl = st->prev_l;
			dwr = st->prev_r;
			acc = 0.0f;
			accs = 0.0f;
			phase = 0;
		}

		out_l[i] = tg_safe(xl * dry + wl * wet);
		out_r[i] = tg_safe(xr * dry + wr * wet);
		dry += dry_step;
		wet += wet_step;
	}
	st->odd = phase;
	st->w_l = wl;
	st->w_r = wr;
	st->acc_l = acc;
	st->acc_side = accs;
	st->aa_s[0].z1 = tg_flush(aa);
	st->tail_peak = peak;
	st->lp[0] = tg_flush(st->lp[0]);
	st->lp[1] = tg_flush(st->lp[1]);
	st->hp[0] = tg_flush(st->hp[0]);
	st->hp[1] = tg_flush(st->hp[1]);
	for (unsigned i = 0; i < kLines; i++)
		st->damp[i] = tg_flush(st->damp[i]);
}

static unsigned greathall_tail(void* state)
{
	return 0.0002f < ((greathall_state*)state)->tail_peak;
}

const mp_fx_desc mp_greathall_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.greathall", "Great Hall", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kSize, kMix,
	sizeof(greathall_state), kBufShorts * sizeof(short),
	greathall_init, greathall_reset, greathall_process, greathall_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_greathall_desc);
