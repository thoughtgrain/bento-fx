//
//  cloudverb.c
//  Cloud Verb and Cloud Lite: a lush, slowly shifting reverb for long,
//  smeared tails, the huge ambient kind. One engine, two plugins:
//
//      Cloud Verb (Live FX): 150 KB of memory (of a Live FX's 256), lines up
//          to 680 ms. As a Live FX only X and Y move, so it has just two
//          controls, Space and Bloom, each moving several of the engine's.
//      Cloud Lite (track insert): the same reverb in 60 KB (an insert's
//          limit is 64),
//          lines up to 170 ms and a 150 ms pre-delay. Same controls, same
//          Bloom, same sound at small sizes; it just can't get as big.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The engine runs at 12 kHz, a quarter of the sample rate, as Abyss Verb
//  does (a tail above about 5 kHz is mostly absorbed in a real room anyway,
//  and it's what fits eight moving lines under 30%). Lines are 16-bit, in
//  units of 32767, as in Abyss Verb.
//
//  Input: mono, low-passed (4.5 kHz, so nothing folds down at 12 kHz),
//  averaged four frames to a tick, high-passed (HPF), then Pre.
//
//  Bloom: three long allpass filters in a row (123, 224 and 341 ms). An allpass passes every frequency at
//  the same level but smears it in time, so through three of them a hit
//  arrives as a swell spread over most of a second. Bloom blends from the
//  input straight in (a clear attack) to all smear (the cloud builds up
//  from nothing).
//
//  The tail: an 8-line feedback delay network. Each line's output goes
//  through a high shelf (Tone: how much treble survives each pass) and its
//  decay gain, then all eight are mixed by a Hadamard matrix (every line
//  feeds every other, without adding or losing energy) and written back.
//  The lengths are spread over a ratio of about 2.6 with no simple ratios
//  between them, so their echoes never line up; Size scales them all.
//
//  What makes it a cloud: every line is read at a slowly moving fraction of
//  its length, each on its own sine at a different rate around Speed. That
//  keeps detuning the network's resonances by a few cents, so the long
//  tail shimmers and never settles into a metallic ring. (Abyss Verb moves
//  two of its eight lines.) Mod sets how far (up to 1.5 ms either way).
//
//  Freeze holds the tail: no loss, no shelf, no new input. As a Live FX it
//  rings out after release, shortened to 4 s at most.
//
//  1.3: In Cloud Lite, Freeze is a latching button, and Wet, a button, takes the mix all
//  wet while it's held, for a wash out of a part.
//
//  Speed: the network ticks once every four frames; the lines' moving reads
//  step in straight lines across a block (the sines are worked out once a
//  block); reads are checked against what's been written only until every
//  ring has been filled once.
//

#include "../tg_dsp.h"

#define kLines		8
#define kModMax		18.0f		// Mod depth at 100%, ticks either way (1.5 ms)

enum { kDecay, kBloom, kSize, kPre, kMod, kSpeed, kTone, kHPF, kDuck, kMix, kWidth, kFreeze, kWet, kParamCount };

#define CLOUD_PARAMS(pre_max) \
	{ "dec",   "Decay",  0.3f,   60.0f,   6.0f,   mp_unit_none,    mp_curve_exp }, \
	{ "bloom", "Bloom",  0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear }, \
	{ "size",  "Size",   0.0f,   1.0f,    0.6f,   mp_unit_percent, mp_curve_linear }, \
	{ "pre",   "Pre",    0.0f,   pre_max, 20.0f,  mp_unit_ms,      mp_curve_linear }, \
	{ "mod",   "Mod",    0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear }, \
	{ "speed", "Speed",  0.05f,  3.0f,    0.5f,   mp_unit_hz,      mp_curve_exp }, \
	{ "tone",  "Tone",   0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear }, \
	{ "hpf",   "HPF",    20.0f,  1000.0f, 120.0f, mp_unit_hz,      mp_curve_exp }, \
	{ "duck",  "Duck",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear }, \
	{ "mix",   "Mix",    0.0f,   1.0f,    0.35f,  mp_unit_percent, mp_curve_linear }, \
	{ "width", "Width",  0.0f,   1.0f,    1.0f,   mp_unit_percent, mp_curve_linear }, \
	TG_TOGGLE("freeze", "Freeze", 0.0f), \
	TG_BUTTON("wet", "Wet")				/* Held: all wet, the dry out (a wash) */

static const mp_param_desc k_params_lite[kParamCount] = { CLOUD_PARAMS(150.0f) };

// Cloud Verb is Live FX only, where only X and Y ever move, so it has just
// the two, and each moves several of the engine's controls at once:
//   Space (X): Size 30 to 100% (the far right uses all 680 ms), Decay 1.5 to
//     40 s, Pre 10 to 60 ms, and Tone a little darker as it grows.
//   Bloom (Y): Bloom 0 to 100%, Mod 30 to 80% with it, and Mix 30 to 55%,
//     so the cloud swells into the mix as you push up.
enum { kSpace, kBloomXY, kLiveCount };
static const mp_param_desc k_params_live[kLiveCount] =
{
	{ "space", "Space", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
	{ "bloom", "Bloom", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
};


static const char* const* const k_choices[kParamCount] =
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

// Each line's length as a share of the longest (no simple ratios between them)
static const float k_rel[kLines] = { 0.381f, 0.447f, 0.519f, 0.601f, 0.683f, 0.771f, 0.879f, 1.0f };
// Each line's mod rate as a multiple of Speed, and where its sine starts
static const float k_rate[kLines] = { 1.0f, 1.13f, 0.87f, 1.29f, 0.71f, 1.41f, 0.93f, 1.19f };
// The Bloom allpasses' gains
#define kBloomG		0.62f
#define kOutGain	0.48f

// The two plugins' memory (16-bit shorts; every ring a power of two)
typedef struct
{
	unsigned	line_ring;			// Each line's ring
	unsigned	pre_ring;
	unsigned	diff_ring[3];
	unsigned	diff_len[3];		// The Bloom allpasses' delays, ticks at 12 kHz
	unsigned	shorts;				// The whole buffer
} cloud_cfg;

static const cloud_cfg k_cfg_live =
{
	8192u, 1024u, { 2048u, 4096u, 4096u }, { 1471u, 2693u, 4091u },
	8u * 8192u + 1024u + 2048u + 4096u + 4096u				// 76800 shorts: 150 KB
};
static const cloud_cfg k_cfg_lite =
{
	2048u, 4096u, { 2048u, 4096u, 4096u }, { 1471u, 2693u, 4091u },
	8u * 2048u + 4096u + 2048u + 4096u + 4096u				// 30720 shorts: 60 KB
};

typedef struct
{
	const cloud_cfg* cfg;
	short*		buf;
	unsigned	ring_max;			// The largest ring: once filled this far, reads need no check
	float		sample_rate, core_rate;
	unsigned	pos, filled;
	unsigned	phase;				// 0..3: where we are in the four frames of a tick
	float		pending;
	float		md[kLines];			// The lines' delays now, ticks
	float		shelf[kLines];
	float		lfo[kLines];		// The lines' sine phases
	float		gain[kLines];		// Decay gains, for the last decay and lengths
	float		decay, longest, tone;	// What the gains were worked out for
	float		cur_l, cur_r, dw_l, dw_r, w_l, w_r;
	float		in_hp, in_lp;
	float		mix;
	unsigned	primed;
	float		tail_peak;
	unsigned	quiet, hold;
	tg_duck		duck;
	float		in_peak;		// Last block's input peak (L + R), for Duck
} cloud_state;

// Per-block settings for the network
typedef struct
{
	float		md_step[kLines];	// How far each moving read steps per tick
	float		lo[kLines], hi[kLines];	// Shelf (with the decay gain and the matrix's scale)
	float		sc;					// The shelf's low-pass coefficient
	unsigned	pre;
	float		bloom, direct;			// The Bloom blend
	float		feed;
	float		width;
	float		out;				// Output gain (from short units)
} core_set;

static inline __attribute__((always_inline)) void hadamard8(float* x)
{
	float a0 = x[0] + x[1], a1 = x[0] - x[1], a2 = x[2] + x[3], a3 = x[2] - x[3];
	float a4 = x[4] + x[5], a5 = x[4] - x[5], a6 = x[6] + x[7], a7 = x[6] - x[7];
	float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
	float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
	// (Unscaled: the 1/sqrt(8) that keeps it lossless is in the line gains)
	x[0] = b0 + b4; x[1] = b1 + b5; x[2] = b2 + b6; x[3] = b3 + b7;
	x[4] = b0 - b4; x[5] = b1 - b5; x[6] = b2 - b6; x[7] = b3 - b7;
}

// The longest line's length for Size, ticks
static float longest_for(const cloud_state* st, float size)
{
	float top = (float)st->cfg->line_ring - kModMax - 8.0f;
	float bottom = 0.025f * st->core_rate;							// 25 ms
	return bottom + (top - bottom) * tg_clamp(size, 0.0f, 1.0f);
}

static void cloud_reset(void* state)
{
	cloud_state* st = (cloud_state*)state;
	const cloud_cfg* cfg = st->cfg;
	short* buf = st->buf;
	float sr = st->sample_rate, cr = st->core_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->cfg = cfg;
	st->buf = buf;
	st->sample_rate = sr;
	st->core_rate = cr;
	st->hold = hold;
	st->ring_max = cfg->line_ring;
	if (st->ring_max < cfg->pre_ring)
		st->ring_max = cfg->pre_ring;
	for (unsigned j = 0; j < 3u; j++)
		if (st->ring_max < cfg->diff_ring[j])
			st->ring_max = cfg->diff_ring[j];
	// The lines start at their lengths for the default Size, resting
	float longest = longest_for(st, 0.6f);
	for (unsigned i = 0; i < kLines; i++)
	{
		st->md[i] = k_rel[i] * longest;
		st->lfo[i] = 0.125f * (float)i;
	}
}

static void cloud_init_cfg(void* state, const mp_init_info* info, const cloud_cfg* cfg)
{
	cloud_state* st = (cloud_state*)state;
	st->cfg = cfg;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = info->sample_rate * 0.25f;
	// Asleep only once nothing can still be in flight: pre-delay, Bloom and
	// the longest line
	st->hold = tg_hold_blocks(1.5f, info->sample_rate);
	cloud_reset(state);
}

static void cloud_init_live(void* state, const mp_init_info* info) { TG_HELLO(info, "Cloud Verb 1.2.0"); cloud_init_cfg(state, info, &k_cfg_live); }
static void cloud_init_lite(void* state, const mp_init_info* info) { TG_HELLO(info, "Cloud Lite 1.2.0"); cloud_init_cfg(state, info, &k_cfg_lite); }

// Read ring (off, mask) d ticks back (silence where nothing's written yet,
// while checked), or write now. Runs in short units (x 32767).
#define RD(off, mask, d)	((checked && filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))])
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_short_raw(v))

// One tick of the reverb at 12 kHz. cfg is one of the two constant layouts,
// so every ring's size and place folds into the code
static inline __attribute__((always_inline)) void core_tick(cloud_state* st, float x, const core_set* cs, unsigned checked, const cloud_cfg* cfg)
{
	short* const buf = st->buf;
	unsigned pos = st->pos;
	const unsigned off_pre = kLines * cfg->line_ring;
	const unsigned off_diff[3] =
	{
		off_pre + cfg->pre_ring,
		off_pre + cfg->pre_ring + cfg->diff_ring[0],
		off_pre + cfg->pre_ring + cfg->diff_ring[0] + cfg->diff_ring[1],
	};
	unsigned filled = st->filled + 1u;		// This tick's writes count
	unsigned lmask = cfg->line_ring - 1u;

	// Pre
	x *= 32767.0f;
	WR(off_pre, cfg->pre_ring - 1u, x);
	if (cs->pre != 0u)
		x = RD(off_pre, cfg->pre_ring - 1u, cs->pre);

	// Bloom: three allpasses, then the blend
	float s = x;
#pragma GCC unroll 3
	for (unsigned j = 0; j < 3u; j++)
	{
		unsigned m = cfg->diff_ring[j] - 1u;
		float d = RD(off_diff[j], m, cfg->diff_len[j]);
		float v = s + kBloomG * d;
		WR(off_diff[j], m, v);
		s = d - kBloomG * v;
	}
	x = x * cs->direct + s * cs->bloom;		// Equal power: the two are unrelated

	// The lines, each read at its moving delay
	float o[kLines];
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
	{
		float d = st->md[i];
		unsigned di = (unsigned)d;
		float fr = d - (float)di;
		float a = RD(i * cfg->line_ring, lmask, di);
		float b = RD(i * cfg->line_ring, lmask, di + 1u);
		o[i] = a + (b - a) * fr;
		st->md[i] = d + cs->md_step[i];
	}

	// Tone: a high shelf with the decay gain folded in (lo * low + hi * o)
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

	// Back in, with the input spread over the lines (half of them inverted)
	float xin = cs->feed * x;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
		WR(i * cfg->line_ring, lmask, m[i] + ((0x96u >> i) & 1u ? -xin : xin));

	// Out: two different mixes of the lines for left and right
	float yl = (o[0] - o[1] + o[2] + o[3] - o[4] + o[5] + o[6] - o[7]) * cs->out;
	float yr = (o[0] + o[1] - o[2] + o[3] + o[4] - o[5] + o[6] + o[7]) * cs->out;
	// Width: the tail's side, from none (mono) to all of it
	float mid = 0.5f * (yl + yr), side = 0.5f * (yl - yr) * cs->width;
	yl = mid + side;
	yr = mid - side;
	st->dw_l = (yl - st->cur_l) * 0.25f;
	st->dw_r = (yr - st->cur_r) * 0.25f;
	st->cur_l = yl;
	st->cur_r = yr;
	st->pos = pos + 1u;
	if (filled <= st->ring_max)
		st->filled = filled;
}
#undef RD
#undef WR

// Four copies: checked (until every ring is filled once) or fast, for each
// layout
static __attribute__((noinline)) void tick_checked_live(cloud_state* st, float x, const core_set* cs) { core_tick(st, x, cs, 1u, &k_cfg_live); }
static __attribute__((noinline)) void tick_fast_live(cloud_state* st, float x, const core_set* cs) { core_tick(st, x, cs, 0u, &k_cfg_live); }
static __attribute__((noinline)) void tick_checked_lite(cloud_state* st, float x, const core_set* cs) { core_tick(st, x, cs, 1u, &k_cfg_lite); }
static __attribute__((noinline)) void tick_fast_lite(cloud_state* st, float x, const core_set* cs) { core_tick(st, x, cs, 0u, &k_cfg_lite); }
typedef void (*tick_fn)(cloud_state* st, float x, const core_set* cs);

// p: all the engine's controls (kParamCount), already resolved
static void cloud_process_p(void* state, const mp_fx_block* blk, const float* p, tick_fn tick_checked, tick_fn tick_fast)
{
	cloud_state* st = (cloud_state*)state;
	unsigned frames = blk->frames;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	float cr = st->core_rate;

	unsigned freeze = blk->engaged  &&  tg_choice(p[kFreeze]);
	float decay = freeze ? 1.0e6f : tg_clamp(p[kDecay], 0.3f, 60.0f);
	if (!blk->engaged  &&  4.0f < decay)
		decay = 4.0f;
	float longest = longest_for(st, p[kSize]);
	float tone = tg_clamp(p[kTone], 0.0f, 1.0f);
	if (decay != st->decay  ||  longest != st->longest  ||  tone != st->tone)
	{
		// The shelf takes treble out on every pass too, which shortens the
		// decay you hear (more so when it's dark); the lines' own decay is
		// lengthened to make up for it, measured on an impulse
		float d = decay * (1.0f + (0.08f + 0.22f * (1.0f - tone) * (1.0f - tone)) * fminf(decay * 0.25f, 1.0f));
		for (unsigned i = 0; i < kLines; i++)
			st->gain[i] = (1.0e5f < decay) ? 1.0f : tg_pow2(-9.9657843f * k_rel[i] * longest / (d * cr));	// -60 dB over d
		st->decay = decay;
		st->longest = longest;
		st->tone = tone;
	}

	// Mix (dry full up to 50%, wet full from 50%) and Width, ramped
	float mix1 = tg_clamp(p[kMix], 0.0f, 1.0f), mix0 = st->primed ? st->mix : mix1;
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dry_step = (tg_clamp(2.0f - 2.0f * mix1, 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (tg_clamp(2.0f * mix1, 0.0f, 1.0f) - wet) / (float)frames;
	st->mix = mix1;
	// Duck: the wet dips while the input plays (folded into the wet's ramp)
	if (0.0f < p[kDuck]  ||  st->duck.gain < 1.0f)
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
	float ms = 0.001f * cr;
	float pre_max = (float)(st->cfg->pre_ring - 2u);
	cs.pre = (unsigned)fminf(p[kPre] * ms + 0.5f, pre_max);
	float bloom = tg_clamp(p[kBloom], 0.0f, 1.0f);
	cs.bloom = sqrtf(bloom);
	cs.direct = sqrtf(1.0f - bloom);
	cs.feed = (blk->engaged  &&  !freeze) ? 0.3f : 0.0f;
	cs.width = tg_clamp(p[kWidth], 0.0f, 1.0f);
	// A network's level falls as its lines get longer (each pass adds the
	// input once, and there are fewer passes a second): by about the cube
	// root of the length, measured; the output makes up for it, so Size
	// doesn't change the level. kOutGain matches Abyss Verb on pink noise
	cs.out = kOutGain * tg_pow2(0.33f * tg_log2(longest * (1.0f / 1500.0f))) * (1.0f / 32767.0f);

	// Tone: the shelf's corner (1 to 4.5 kHz) and how much treble each pass
	// keeps (35 to 95%) move together; Freeze keeps it all
	cs.sc = tg_onepole_coef(1000.0f * tg_pow2(2.17f * tone), cr);
	float sg = freeze ? 1.0f : 0.35f + 0.6f * tone;
	for (unsigned i = 0; i < kLines; i++)
	{
		cs.hi[i] = sg * st->gain[i] * 0.35355339f;
		cs.lo[i] = (1.0f - sg) * st->gain[i] * 0.35355339f;
	}

	// Mod: each line's sine, at its own multiple of Speed; the delays move in
	// a straight line across the block toward where the sines will be
	float speed = tg_clamp(p[kSpeed], 0.05f, 3.0f) * (float)frames / st->sample_rate;
	float depth = kModMax * tg_clamp(p[kMod], 0.0f, 1.0f);
	float ticks = (float)(frames + st->phase) * 0.25f;
	if (ticks < 0.25f)
		ticks = 0.25f;
	for (unsigned i = 0; i < kLines; i++)
	{
		float ph = tg_wrap(st->lfo[i] + speed * k_rate[i]);
		st->lfo[i] = ph;
		float target = k_rel[i] * longest + depth * tg_sin1(ph);
		cs.md_step[i] = (target - st->md[i]) / ticks;
	}

	// Input: mono, high-passed (HPF) and low-passed (4.5 kHz), each four
	// frames averaged into one tick
	float hp_coef = tg_onepole_coef(tg_clamp(p[kHPF], 20.0f, 1000.0f), cr);		// At the tick
	float lp_coef = tg_onepole_coef(4500.0f, st->sample_rate);
	float in_hp = st->in_hp, in_lp = st->in_lp, acc = st->pending;
	float wl = st->w_l, wr = st->w_r, dwl = st->dw_l, dwr = st->dw_r;
	unsigned phase = st->phase;
	unsigned checked = (st->filled < st->ring_max);
	float in_pk = 0.0f;

	// The frame loop, twice: with Mix ramping, and (most of the time) without
#define FRAME_LOOP(RAMP) \
	for (unsigned i = 0; i < frames; i++) \
	{ \
		float xl = in_l[i], xr = in_r[i]; \
		in_pk = fmaxf(in_pk, fabsf(xl + xr)); \
		in_lp += (0.5f * (xl + xr) - in_lp) * lp_coef; \
		acc += in_lp; \
		wl += dwl; \
		wr += dwr; \
		if (++phase == 4u) \
		{ \
			wl = st->cur_l;		/* Exactly where the steps were heading */ \
			wr = st->cur_r; \
			float x = 0.25f * acc; \
			in_hp += (x - in_hp) * hp_coef; \
			x -= in_hp; \
			if (checked) \
			{ \
				tick_checked(st, x, &cs); \
				checked = (st->filled < st->ring_max); \
			} \
			else \
				tick_fast(st, x, &cs); \
			dwl = st->dw_l; \
			dwr = st->dw_r; \
			acc = 0.0f; \
			phase = 0; \
		} \
		out_l[i] = tg_clamp(xl * dry + wl * wet, -1.5f, 1.5f); \
		out_r[i] = tg_clamp(xr * dry + wr * wet, -1.5f, 1.5f); \
		RAMP \
	} \

	if (dry_step != 0.0f  ||  wet_step != 0.0f)
		FRAME_LOOP(dry += dry_step; wet += wet_step;)
	else
		FRAME_LOOP()
#undef FRAME_LOOP
	st->phase = phase;
	st->pending = acc;
	st->w_l = wl;
	st->w_r = wr;
	// The tail's level, once a block (the sleep check needs 1.5 s of quiet
	// in a row, so a block's last value is enough)
	st->tail_peak = fabsf(st->cur_l) + fabsf(st->cur_r) + fabsf(wl) + fabsf(wr);
	st->in_hp = tg_flush(in_hp);
	st->in_lp = tg_flush(in_lp);
	st->in_peak = in_pk;
	for (unsigned k = 0; k < kLines; k++)
		st->shelf[k] = tg_flush(st->shelf[k]);
}

static void cloud_process_live(void* state, const mp_fx_block* blk)
{
	// The two pad controls, spread over the engine's
	float x = tg_clamp(blk->params[kSpace], 0.0f, 1.0f);
	float y = tg_clamp(blk->params[kBloomXY], 0.0f, 1.0f);
	float p[kParamCount];
	for (unsigned i = 0; i < kParamCount; i++)
		p[i] = k_params_lite[i].def;
	p[kSize] = 0.3f + 0.7f * x;
	p[kDecay] = 1.5f * tg_pow2(4.737f * x);			// 1.5 to 40 s
	p[kPre] = 10.0f + 50.0f * x;
	p[kTone] = 0.6f - 0.2f * x;
	p[kBloom] = y;
	p[kMod] = 0.3f + 0.5f * y;
	p[kMix] = 0.3f + 0.25f * y;
	cloud_process_p(state, blk, p, tick_checked_live, tick_fast_live);
}

static void cloud_process_lite(void* state, const mp_fx_block* blk)
{
	const float* p = blk->params;
	float wet_copy[kParamCount];
	if (tg_on(p[kWet]))
		p = tg_override(p, wet_copy, kParamCount, kMix, 1.0f);
	cloud_process_p(state, blk, p, tick_checked_lite, tick_fast_lite);
}

static unsigned cloud_tail(void* state)
{
	return 0.0002f < ((cloud_state*)state)->tail_peak;
}

const mp_fx_desc mp_cloudverb_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.cloudverb", "Cloud Verb", MP_VERSION(1, 2, 0),
	kLiveCount, k_params_live,
	kSpace, kBloomXY,
	sizeof(cloud_state), 76800u * sizeof(short),
	cloud_init_live, cloud_reset, cloud_process_live, cloud_tail,
	MP_FX_CONTEXT_LIVE,
	0, "Thoughtgrain", MP_CATEGORY_REVERB,
};

const mp_fx_desc mp_cloudlite_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.cloudlite", "Cloud Lite", MP_VERSION(1, 2, 0),
	kParamCount, k_params_lite,
	kDecay, kBloom,
	sizeof(cloud_state), 30720u * sizeof(short),
	cloud_init_lite, cloud_reset, cloud_process_lite, cloud_tail,
	MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_LIST(&mp_cloudverb_desc, &mp_cloudlite_desc);
