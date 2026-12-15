//
//  petalecho.c
//  Petal Echo: a tempo-synced stereo delay with drive, ping-pong width,
//  wow, left/right skew and a tilt filter that darkens or thins each repeat.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The echoes are stored at half the sample rate, which fits 680 ms in a
//  track insert's 64 KB; the tilt filter and drive suit that slightly soft
//  top end. A time too long for the tempo halves until it fits. Changing Time
//  glides the delay like a tape machine. As a Live FX the echoes ring out
//  after you let go of the pad (with feedback capped so they always fade).
//
//  1.2: Age wears the loop: each pass is cut to fewer bits (16 down to 5)
//  and held for up to 6 ticks (24 kHz down to 4 kHz), so later repeats
//  crumble more than early ones. Duck dips the echoes while you play and
//  brings them up in the gaps. Freeze loops what's there (no new input, no
//  loss) while engaged. With no input and no echoes, the loop sleeps.
//

#include "../tg_dsp.h"

#define kHalfFrames		16384u						// Per channel: 341 ms of half-rate samples
#define kMaxDelay		(2.0f * (float)kHalfFrames - 64.0f)

enum { kFeedback, kTime, kDrive, kFilter, kWidth, kMod, kAge, kDuck, kFreeze, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kSkew, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "fdbk",  "Fdbk",   0.0f,  1.0f,  0.45f, mp_unit_percent, mp_curve_linear },
	{ "time",  "Time",   0.0f,  12.0f, 8.0f,  mp_unit_choice,  mp_curve_linear },	// 1/8d
	{ "drv",   "Drive",  0.0f,  1.0f,  0.1f,  mp_unit_percent, mp_curve_linear },
	{ "filt",  "Filter", -1.0f, 1.0f,  -0.2f, mp_unit_percent, mp_curve_linear },	// - darker, + thinner
	{ "width", "Width",  0.0f,  1.0f,  0.6f,  mp_unit_percent, mp_curve_linear },	// 100% = ping-pong
	{ "mod",   "Mod",    0.0f,  1.0f,  0.15f, mp_unit_percent, mp_curve_linear },
	{ "age",   "Age",    0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "duck",  "Duck",   0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "freeze", "Freeze", 0.0f, 1.0f,  0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "mix",   "Mix",    0.0f,  1.0f,  0.35f, mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(9),
	{ "skew",  "Skew",   -1.0f, 1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
};

// The mod LFO's destinations (Dest 1, 2, ...): Fdbk, Filter, Drive, Mod, Skew, Width, Age, Duck, Mix
static const unsigned char k_mod_to[] = { kFeedback, kFilter, kDrive, kMod, kSkew, kWidth, kAge, kDuck, kMix };
static const char* const k_mod_names[] = { "Off", "Fdbk", "Filter", "Drive", "Mod", "Skew", "Width", "Age", "Duck", "Mix" };

static const char* const k_off_on[] = { "Off", "On" };
static const char* const* const k_choices[kParamCount] = { 0, k_tg_div_names, 0, 0, 0, 0, 0, 0, k_off_on, 0, TG_MOD_CHOICES(k_mod_names), 0 };

typedef struct
{
	tg_hstereo		ring;			// Half-rate, interleaved stereo
	float			sample_rate;
	float			delay[2];		// Gliding delay times, frames
	float			lp[2], hp[2];
	float			lfo;
	float			tail_peak;
	unsigned		odd;			// A pair half done
	float			pend_l, pend_r;	// Its first frame's input
	float			cur_l, cur_r, prev_l, prev_r;	// The echo, at half rate
	tg_ramp			mix, drive;
	unsigned		primed;
	float			env;			// Input level, for Duck
	float			held_l, held_r;	// Age's sample hold
	unsigned		hold_count;
	unsigned		quiet, hold;
	tg_mod		mod;			// The mod LFO
} petalecho_state;


static void petalecho_reset(void* state)
{
	petalecho_state* st = (petalecho_state*)state;
	short* data = st->ring.data;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	tg_hs_init(&st->ring, data, kHalfFrames);
	st->sample_rate = sr;
	st->hold = hold;
}

static void petalecho_init(void* state, const mp_init_info* info)
{
	petalecho_state* st = (petalecho_state*)state;
	st->ring.data = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.75f, info->sample_rate);	// The longest echo time
	petalecho_reset(state);
}

// Channel ch, dh half-rate frames before the next write (dh >= 1), or
// silence where nothing's written yet
static inline float read_half(const short* data, unsigned pos, unsigned filled, float dh, unsigned ch)
{
	unsigned i = (unsigned)dh;
	float frac = dh - (float)i;
	if (filled <= i + 1u)
		return 0.0f;
	float a = (float)data[2u * ((pos - i) & (kHalfFrames - 1u)) + ch];
	float b = (float)data[2u * ((pos - i - 1u) & (kHalfFrames - 1u)) + ch];
	return (a + (b - a) * frac) * (1.0f / 32767.0f);
}

static void petalecho_process(void* state, const mp_fx_block* blk)
{
	petalecho_state* st = (petalecho_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;

	unsigned div = tg_choice(p[kTime]);
	if (TG_DIV_COUNT <= div)
		div = TG_DIV_COUNT - 1u;
	float base = tg_fit_time(k_tg_div_steps[div], tg_step_frames(blk->transport, st->sample_rate), kMaxDelay * 0.97f);

	// Skew shortens one side
	float sk = p[kSkew];
	float target[2] = { base * (1.0f - 0.5f * (0.0f < sk ? sk : 0.0f)), base * (1.0f + 0.5f * (sk < 0.0f ? sk : 0.0f)) };
	if (!st->primed)
	{
		st->delay[0] = target[0];
		st->delay[1] = target[1];
	}
	float glide = 1.0f - expf(-1.0f / (0.08f * st->sample_rate));		// 80 ms tape glide

	// Asleep: no input and no echoes for longer than the longest echo
	unsigned freeze = blk->engaged  &&  tg_choice(p[kFreeze]);
	if (tg_idle(&st->quiet, st->hold, freeze ? 1.0f : st->tail_peak, blk))
	{
		float g = st->primed ? tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) : 1.0f;
		for (unsigned i = 0; i < frames; i++)
		{
			blk->out_l[i] = blk->in_l[i] * g;
			blk->out_r[i] = blk->in_r[i] * g;
		}
		st->mix.value = p[kMix];
		st->cur_l = st->cur_r = st->prev_l = st->prev_r = 0.0f;
		return;
	}

	// Feedback; when the pad is released, capped so the echoes fade out.
	// Freeze: everything goes round again and nothing new comes in.
	float fb = freeze ? 1.0f : p[kFeedback];
	if (!blk->engaged  &&  0.85f < fb)
		fb = 0.85f;
	float feed_in = (blk->engaged  &&  !freeze) ? 1.0f : 0.0f;

	// Tilt: below zero a low-pass closing from 20 kHz to 800 Hz, above zero a
	// high-pass up to 2 kHz. The echo loop runs at half rate (24 kHz), like
	// its memory, so the filters are set for that rate.
	float half_rate = 0.5f * st->sample_rate;
	float tilt = p[kFilter];
	float lp_coef = tg_onepole_coef(fminf((tilt < 0.0f) ? 20000.0f * tg_exp2(4.6f * tilt) : 20000.0f, 0.45f * half_rate), half_rate);
	float hp_coef = tg_onepole_coef((0.0f < tilt) ? 20.0f * tg_exp2(6.6f * tilt) : 5.0f, half_rate);
	if (freeze)
	{
		lp_coef = 1.0f;					// No filtering: the loop holds as it is
		hp_coef = 0.0f;
		st->hp[0] = st->hp[1] = 0.0f;
	}

	// Age: bits (a step of 2^-(15 - 10 age)) and a hold of 1..6 ticks
	float age = p[kAge];
	unsigned aged = (0.0f < age);
	float q_up = tg_pow2(15.0f - 10.0f * age), q_down = 1.0f / q_up;
	unsigned hold_ticks = 1u + (unsigned)(5.0f * age + 0.5f);
	float held_l = st->held_l, held_r = st->held_r;
	unsigned hold_count = st->hold_count;

	// Duck: an input follower (fast up, 250 ms down) at half rate; the echoes
	// drop by up to 18 dB under it
	float env = st->env;
	float env_up = tg_onepole_coef(400.0f, half_rate), env_down = tg_onepole_coef(0.64f, half_rate);
	float duck = 8.0f * p[kDuck] * p[kDuck];
	float duck_g = 1.0f;
	float glide2 = 2.0f * glide;				// Per pair

	float w = p[kWidth];
	float drive_gain = 1.0f + 8.0f * p[kDrive];
	float drive_norm = 0.5f * feed_in / tg_sat(drive_gain);	// Driving doesn't change the level; 0.5 averages the pair
	float wob_depth = p[kMod] * 0.006f;			// Up to 0.6% of the time
	float lfo_inc = 0.6f / st->sample_rate;

	// Mix: dry stays full up to 50%, the echoes reach full at 50%; ramped
	float mix0 = st->primed ? st->mix.value : p[kMix];
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (tg_clamp(2.0f * p[kMix], 0.0f, 1.0f) - wet) / (float)frames;
	st->mix.value = p[kMix];
	st->primed = 1;

	// The wow is slow (0.6 Hz): once a block is plenty
	float wob = freeze ? 0.0f : wob_depth * tg_sin1(st->lfo);		// A frozen loop doesn't keep warping
	st->lfo = tg_wrap(st->lfo + lfo_inc * (float)frames);

	// Locals, so they stay in registers
	short* const data = st->ring.data;
	unsigned pos = st->ring.pos, filled = st->ring.filled;
	float dl = st->delay[0], dr = st->delay[1];
	float tl = target[0], tr = target[1];
	float lp_l = st->lp[0], lp_r = st->lp[1], hp_l = st->hp[0], hp_r = st->hp[1];
	float cur_l = st->cur_l, cur_r = st->cur_r, prev_l = st->prev_l, prev_r = st->prev_r;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	float peak = 0.0f;
	unsigned i = 0;

	// One tick of the echo loop at half rate, for a pair whose summed (driven) input is (xl, xr)
#define TICK(xl, xr) do { \
		dl += (tl - dl) * glide2; \
		dr += (tr - dr) * glide2; \
		float yl_ = read_half(data, pos, filled, 0.5f * dl * (1.0f + wob), 0u); \
		float yr_ = read_half(data, pos, filled, 0.5f * dr * (1.0f - wob), 1u); \
		lp_l += (yl_ - lp_l) * lp_coef; \
		lp_r += (yr_ - lp_r) * lp_coef; \
		hp_l += (lp_l - hp_l) * hp_coef; \
		hp_r += (lp_r - hp_r) * hp_coef; \
		yl_ = lp_l - hp_l; \
		yr_ = lp_r - hp_r; \
		float mono_ = 0.5f * ((xl) + (xr)); \
		float to_l_ = (xl) + (mono_ - (xl)) * w + fb * (yl_ + (yr_ - yl_) * w); \
		float to_r_ = (xr) * (1.0f - w) + fb * (yr_ + (yl_ - yr_) * w); \
		to_l_ = tg_sat(to_l_); \
		to_r_ = tg_sat(to_r_); \
		if (aged) \
		{ \
			if (++hold_count < hold_ticks) \
			{ \
				to_l_ = held_l; \
				to_r_ = held_r; \
			} \
			else \
			{ \
				hold_count = 0; \
				to_l_ = held_l = (float)tg_round_int(to_l_ * q_up) * q_down; \
				to_r_ = held_r = (float)tg_round_int(to_r_ * q_up) * q_down; \
			} \
		} \
		short* wp_ = data + 2u * (pos & (kHalfFrames - 1u)); \
		wp_[0] = tg_to_short(to_l_); \
		wp_[1] = tg_to_short(to_r_); \
		float lev_ = fabsf(mono_); \
		env += (lev_ - env) * ((env < lev_) ? env_up : env_down); \
		duck_g = 1.0f / (1.0f + duck * env); \
		pos++; \
		filled += (filled < kHalfFrames); \
		prev_l = cur_l; prev_r = cur_r; \
		cur_l = yl_; cur_r = yr_; \
		peak = fmaxf(peak, fmaxf(fabsf(yl_), fabsf(yr_))); \
	} while (0)
#define DRV(x) (tg_sat((x) * drive_gain) * drive_norm)
#define OUT(n, yl, yr) do { \
		out_l[n] = tg_safe(in_l[n] * dry + (yl) * wet * duck_g); \
		out_r[n] = tg_safe(in_r[n] * dry + (yr) * wet * duck_g); \
		dry += dry_step; \
		wet += wet_step; \
	} while (0)

	if (st->odd  &&  i < frames)
	{
		TICK(st->pend_l + DRV(in_l[0]), st->pend_r + DRV(in_r[0]));
		OUT(0, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r));
		st->odd = 0;
		i = 1;
	}
	for (; i + 1u < frames; i += 2u)
	{
		float ol = cur_l, or_ = cur_r;
		TICK(DRV(in_l[i]) + DRV(in_l[i + 1u]), DRV(in_r[i]) + DRV(in_r[i + 1u]));
		OUT(i, ol, or_);
		OUT(i + 1u, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r));
	}
	if (i < frames)
	{
		st->pend_l = DRV(in_l[i]);
		st->pend_r = DRV(in_r[i]);
		OUT(i, cur_l, cur_r);
		st->odd = 1;
	}
#undef TICK
#undef DRV
#undef OUT

	st->tail_peak = peak;
	st->env = tg_flush(env);
	st->held_l = held_l;
	st->held_r = held_r;
	st->hold_count = hold_count;
	st->ring.pos = pos;
	st->ring.filled = filled;
	st->delay[0] = dl;
	st->delay[1] = dr;
	st->cur_l = cur_l; st->cur_r = cur_r; st->prev_l = prev_l; st->prev_r = prev_r;
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
}

static unsigned petalecho_tail(void* state)
{
	return 0.0003f < ((petalecho_state*)state)->tail_peak;
}

const mp_fx_desc mp_petalecho_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.petalecho", "Petal Echo", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFeedback, kTime,
	sizeof(petalecho_state), 2u * kHalfFrames * sizeof(short),
	petalecho_init, petalecho_reset, petalecho_process, petalecho_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_petalecho_desc);
