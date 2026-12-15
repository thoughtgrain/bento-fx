//
//  hotecho.c
//  Hot Echo: a warm, saturated tempo-synced delay. Push the feedback past
//  100% and the repeats swell into the saturator instead of fading.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Ping Pong Off: a single echo placed in the stereo field by Width (left to
//  right). On: the echoes bounce between the sides, and Width sets how far.
//  The saturator sits in the feedback loop, with high- and low-pass filters,
//  so each repeat gets grittier and narrower. Stored at half rate (up to
//  680 ms in an insert's 64 KB). As a Live FX the echoes ring out after you
//  let go, with feedback capped so they fade.
//
//  1.2: Warm biases the saturator (and takes the bias back out), so it
//  bends one side of the wave more than the other: even harmonics, like a
//  driven tube stage, building with each repeat. Duck dips the echoes
//  while you play. With no input and no echoes, the loop sleeps.
//

#include "../tg_dsp.h"

#define kHalfFrames		16384u
#define kMaxDelay		(2.0f * (float)kHalfFrames - 64.0f)

enum { kFeedback, kTime, kPingPong, kWidth, kWarm, kDuck, kHPF, kLPF, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "fdbk",  "Fdbk",  0.0f,   1.2f,     0.5f,    mp_unit_percent, mp_curve_linear },
	{ "time",  "Time",  0.0f,   12.0f,    6.0f,    mp_unit_choice,  mp_curve_linear },	// 1/8
	{ "pp",    "Ping",  0.0f,   1.0f,     1.0f,    mp_unit_choice,  mp_curve_linear },
	{ "width", "Width", -1.0f,  1.0f,     0.7f,    mp_unit_percent, mp_curve_linear },
	{ "warm",  "Warm",  0.0f,   1.0f,     0.25f,   mp_unit_percent, mp_curve_linear },
	{ "duck",  "Duck",  0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "hpf",   "HPF",   20.0f,  2000.0f,  120.0f,  mp_unit_hz,      mp_curve_exp },
	{ "lpf",   "LPF",   500.0f, 20000.0f, 6000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",   0.0f,   1.0f,     0.4f,   mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(7),
};

// The mod LFO's destinations (Dest 1, 2, ...): Fdbk, LPF, HPF, Width, Warm, Duck, Mix
static const unsigned char k_mod_to[] = { kFeedback, kLPF, kHPF, kWidth, kWarm, kDuck, kMix };
static const char* const k_mod_names[] = { "Off", "Fdbk", "LPF", "HPF", "Width", "Warm", "Duck", "Mix" };

static const char* const k_onoff[] = { "Off", "On" };
static const char* const* const k_choices[kParamCount] = { 0, k_tg_div_names, k_onoff, 0, 0, 0, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

typedef struct
{
	short*			data;			// Half-rate, interleaved stereo
	unsigned		pos, filled;
	float			sample_rate;
	float			delay;
	float			lp[2], hp[2];
	float			tail_peak;
	unsigned		odd;			// A pair half done
	float			pend;			// Its first frame's input
	float			cur_l, cur_r, prev_l, prev_r;	// The echo, at half rate
	float			mix, width;
	unsigned		primed;
	float			env;			// Input level, for Duck
	unsigned		quiet, hold;
	tg_mod		mod;			// The mod LFO
} hotecho_state;


static void hotecho_reset(void* state)
{
	hotecho_state* st = (hotecho_state*)state;
	short* data = st->data;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->data = data;
	st->sample_rate = sr;
	st->hold = hold;
}

static void hotecho_init(void* state, const mp_init_info* info)
{
	hotecho_state* st = (hotecho_state*)state;
	st->data = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.75f, info->sample_rate);	// The longest echo time
	hotecho_reset(state);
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

static void hotecho_process(void* state, const mp_fx_block* blk)
{
	hotecho_state* st = (hotecho_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;

	unsigned div = tg_choice(p[kTime]);
	if (TG_DIV_COUNT <= div)
		div = TG_DIV_COUNT - 1u;
	float target = tg_fit_time(k_tg_div_steps[div], tg_step_frames(blk->transport, st->sample_rate), kMaxDelay * 0.97f);
	if (!st->primed)
		st->delay = target;
	float glide2 = 2.0f * (1.0f - expf(-1.0f / (0.05f * st->sample_rate)));	// Per pair

	// Asleep: no input and no echoes for longer than the longest echo
	if (tg_idle(&st->quiet, st->hold, st->tail_peak, blk))
	{
		float g = st->primed ? tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) : 1.0f;
		for (unsigned i = 0; i < frames; i++)
		{
			blk->out_l[i] = blk->in_l[i] * g;
			blk->out_r[i] = blk->in_r[i] * g;
		}
		st->mix = p[kMix];
		st->cur_l = st->cur_r = st->prev_l = st->prev_r = 0.0f;
		return;
	}

	unsigned ping = tg_choice(p[kPingPong]);
	float fb = p[kFeedback];
	if (!blk->engaged  &&  0.85f < fb)
		fb = 0.85f;

	// The echo loop runs at half rate (24 kHz), like its memory
	float half_rate = 0.5f * st->sample_rate;
	float lp_coef = tg_onepole_coef(fminf(p[kLPF], 0.45f * half_rate), half_rate);
	float hp_coef = tg_onepole_coef(p[kHPF], half_rate);
	float feed = blk->engaged ? 0.25f : 0.0f;		// Mono, and the pair's average

	// Warm: a bias of up to 0.35 into the saturator, and its own output taken
	// back off, so silence stays silence
	float bias = 0.35f * p[kWarm];
	float unbias = tg_sat(bias);

	// Duck: an input follower (fast up, 250 ms down); the echoes drop by up
	// to 18 dB under it
	float env = st->env;
	float env_up = tg_onepole_coef(400.0f, half_rate), env_down = tg_onepole_coef(0.64f, half_rate);
	float duck = 8.0f * p[kDuck] * p[kDuck];
	float duck_g = 1.0f / (1.0f + duck * env);

	float mix0 = st->primed ? st->mix : p[kMix];
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (tg_clamp(2.0f * p[kMix], 0.0f, 1.0f) - wet) / (float)frames;
	float width = st->primed ? st->width : p[kWidth];
	float width_step = (p[kWidth] - width) / (float)frames;
	st->mix = p[kMix];
	st->width = p[kWidth];
	st->primed = 1;

	short* const data = st->data;
	unsigned pos = st->pos, filled = st->filled;
	float d = st->delay;
	float lp_l = st->lp[0], lp_r = st->lp[1], hp_l = st->hp[0], hp_r = st->hp[1];
	float cur_l = st->cur_l, cur_r = st->cur_r, prev_l = st->prev_l, prev_r = st->prev_r;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	float peak = 0.0f;
	unsigned i = 0;

	// One tick at half rate, for a pair whose mono input is x. The saturator
	// is in the loop, so each repeat gets grittier.
#define TICK(x) do { \
		d += (target - d) * glide2; \
		float dh_ = tg_clamp(d, 4.0f, kMaxDelay) * 0.5f; \
		float yl_ = read_half(data, pos, filled, dh_, 0u); \
		float yr_ = ping ? read_half(data, pos, filled, dh_, 1u) : 0.0f; \
		lp_l += (yl_ - lp_l) * lp_coef; \
		hp_l += (lp_l - hp_l) * hp_coef; \
		yl_ = lp_l - hp_l; \
		if (ping) \
		{ \
			lp_r += (yr_ - lp_r) * lp_coef; \
			hp_r += (lp_r - hp_r) * hp_coef; \
			yr_ = lp_r - hp_r; \
		} \
		short* wp_ = data + 2u * (pos & (kHalfFrames - 1u)); \
		/* Ping pong: the input enters left, each repeat crosses over. Off: one line */ \
		wp_[0] = tg_to_short((tg_sat(1.2f * ((x) + fb * (ping ? yr_ : yl_)) + bias) - unbias) * 0.8333f); \
		wp_[1] = ping ? tg_to_short((tg_sat(1.2f * fb * yl_ + bias) - unbias) * 0.8333f) : 0; \
		float lev_ = 2.0f * fabsf(x); \
		env += (lev_ - env) * ((env < lev_) ? env_up : env_down); \
		duck_g = 1.0f / (1.0f + duck * env); \
		pos++; \
		filled += (filled < kHalfFrames); \
		prev_l = cur_l; prev_r = cur_r; \
		cur_l = yl_; cur_r = yr_; \
		peak = fmaxf(peak, fmaxf(fabsf(yl_), fabsf(yr_))); \
	} while (0)
	// One output frame from the echo (yl, yr): spread or panned by Width, mixed
#define OUT(n, yl, yr) do { \
		float ol_, or_; \
		if (ping) \
		{ \
			float mid_ = 0.5f * ((yl) + (yr)), side_ = 0.5f * ((yl) - (yr)) * width; \
			ol_ = mid_ + side_; or_ = mid_ - side_; \
		} \
		else \
		{ \
			ol_ = (yl) * tg_clamp(1.0f - width, 0.0f, 1.0f); \
			or_ = (yl) * tg_clamp(1.0f + width, 0.0f, 1.0f); \
		} \
		out_l[n] = tg_safe(in_l[n] * dry + ol_ * wet * duck_g); \
		out_r[n] = tg_safe(in_r[n] * dry + or_ * wet * duck_g); \
		dry += dry_step; \
		wet += wet_step; \
		width += width_step; \
	} while (0)

	if (st->odd  &&  i < frames)
	{
		TICK(st->pend + (in_l[0] + in_r[0]) * feed);
		OUT(0, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r));
		st->odd = 0;
		i = 1;
	}
	for (; i + 1u < frames; i += 2u)
	{
		float ol = cur_l, or0 = cur_r;
		TICK((in_l[i] + in_r[i] + in_l[i + 1u] + in_r[i + 1u]) * feed);
		OUT(i, ol, or0);
		OUT(i + 1u, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r));
	}
	if (i < frames)
	{
		st->pend = (in_l[i] + in_r[i]) * feed;
		OUT(i, cur_l, cur_r);
		st->odd = 1;
	}
#undef TICK
#undef OUT

	st->tail_peak = peak;
	st->env = tg_flush(env);
	st->pos = pos;
	st->filled = filled;
	st->delay = d;
	st->cur_l = cur_l; st->cur_r = cur_r; st->prev_l = prev_l; st->prev_r = prev_r;
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
}

static unsigned hotecho_tail(void* state)
{
	return 0.0003f < ((hotecho_state*)state)->tail_peak;
}

const mp_fx_desc mp_hotecho_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.hotecho", "Hot Echo", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFeedback, kTime,
	sizeof(hotecho_state), 2u * kHalfFrames * sizeof(short),
	hotecho_init, hotecho_reset, hotecho_process, hotecho_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_hotecho_desc);
