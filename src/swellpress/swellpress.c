//
//  swellpress.c
//  Swell Press: a compressor you play. One knob goes from gentle
//  compression through limiting to sag; Physics makes the gain move like a
//  spring or twitch; Swell fades every note in; the EQ moves with the
//  compression.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A peak detector, linked across both channels, measures the level every 4
//  frames. Dynamics sets the slope above Sens: 0 does nothing, 50% is a
//  limiter (infinite ratio), and past that it over-compresses, so the
//  harder you play, the quieter it gets, and the release slows down: sag,
//  like a pedal on a dying battery. The level the compression takes at Sens
//  comes back automatically, plus a measured 8 dB more at full sag, so
//  turning Dynamics up holds the level.
//
//  Physics: in the middle the reduction follows the level the ordinary way
//  (Attack and Release). Left hangs it on a spring that tracks that, tuned
//  to bounce at about 6 Hz, with less damping and more of the spring the
//  further left: after each hit the gain bounces and wobbles before it
//  settles. Right makes it nervous: the reduction jitters at random, and
//  more the harder it works.
//
//  Swell: each new note (a jump in level) drops the gain to nothing and
//  fades it back in, like a volume pedal. On a busy part the gain never
//  gets all the way back, so a makeup (up to +18 dB) follows the energy
//  that gets through against the energy that went in, over about a
//  second: the level holds while the attacks soften. Dyn EQ tilts the tone around EQ
//  Freq by up to 9 dB in proportion to the reduction: up brightens what's
//  being squeezed, down darkens it. Gate closes the sound between notes.
//

#include "../tg_dsp.h"

enum { kDynamics, kSwell, kSens, kAttack, kRelease, kPhysics, kGate, kEQ, kEQFreq, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kOutput, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "dyn",   "Dynamics", 0.0f,   1.0f,    0.5f,  mp_unit_percent, mp_curve_linear },
	{ "swell", "Swell",    0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },	// 0 = off
	{ "sens",  "Sens",     -48.0f, 0.0f,    -24.0f, mp_unit_db,      mp_curve_linear },
	{ "atk",   "Attack",   0.1f,   100.0f,  8.0f,   mp_unit_ms,      mp_curve_exp },
	{ "rel",   "Release",  10.0f,  2000.0f, 200.0f, mp_unit_ms,      mp_curve_exp },
	{ "phys",  "Physics",  -1.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "gate",  "Gate",     0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "eq",    "Dyn EQ",   -1.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "eqf",   "EQ Freq",  200.0f, 5000.0f, 1000.0f, mp_unit_hz,     mp_curve_exp },
	{ "mix",   "Mix",      0.0f,   1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(9),
	{ "out",   "Output",   -12.0f, 12.0f,   0.0f,   mp_unit_db,      mp_curve_linear },
};

// The mod LFO's destinations (Dest 1, 2, ...)
static const unsigned char k_mod_to[] = { kDynamics, kSens, kPhysics, kSwell, kEQ, kEQFreq, kGate, kOutput, kMix };
static const char* const k_mod_names[] = { "Off", "Dynamics", "Sens", "Physics", "Swell", "Dyn EQ", "EQ Freq", "Gate", "Output", "Mix" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, TG_MOD_CHOICES(k_mod_names), 0 };

typedef struct
{
	float		sample_rate;
	float		gr;				// Gain reduction (dB, >= 0), the ordinary follower
	float		sp, vel;		// Physics left: the spring's position (dB) and speed
	float		jitter;			// Physics right: the held random offset (dB)
	unsigned	jitter_left;	// Ticks until a new one
	float		gain;			// The gain it last reached (linear, before Output)
	float		fast, slow;		// Swell's onset detector: two level followers
	float		swell;			// Swell's gain now, 0..1
	float		sw_in, sw_out;	// Energy into Swell and through it, over about a second, for the makeup
	unsigned	falling;		// 1 while Swell is dropping the gain for a new note
	unsigned	since;			// Ticks since the last onset
	float		gate;			// The gate's gain now
	float		lp[2];			// Dyn EQ's split
	float		lo_g, hi_g;		// ... and its band gains now
	tg_ramp		out, mix;
	unsigned	primed;
	unsigned	seed;
	tg_mod		mod;			// The mod LFO
} swellpress_state;


static void swellpress_reset(void* state)
{
	swellpress_state* st = (swellpress_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->gain = st->swell = st->gate = 1.0f;
	st->sw_in = st->sw_out = 0.0f;
	st->lo_g = st->hi_g = 1.0f;
	st->seed = 0x2468ACE1u;
	st->since = 1000000u;			// Ready for an onset straight away
}

static void swellpress_init(void* state, const mp_init_info* info)
{
	((swellpress_state*)state)->sample_rate = info->sample_rate;
	swellpress_reset(state);
}

// A per-frame coefficient raised to the 4th power: the same speed, per tick
static inline float coef4(float c)
{
	float k = 1.0f - c;
	k *= k;
	return 1.0f - k * k;
}

static void swellpress_process(void* state, const mp_fx_block* blk)
{
	swellpress_state* st = (swellpress_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// Dynamics: the slope above Sens. 0..50% compresses up to a limiter
	// (slope 1); past that the slope goes over 1 (louder comes out quieter)
	// and the release slows, up to 4 times
	float dyn = tg_clamp(p[kDynamics], 0.0f, 1.0f);
	float slope = (dyn <= 0.5f) ? 2.0f * dyn : 1.0f + 0.6f * (dyn - 0.5f);
	float sag = (dyn <= 0.5f) ? 0.0f : 2.0f * (dyn - 0.5f);
	float thr = p[kSens];
	float atk4 = coef4(tg_ms_coef(p[kAttack], sr));
	float rel4 = coef4(tg_ms_coef(p[kRelease] * (1.0f + 3.0f * sag), sr));

	// Automatic makeup: half of what the slope takes from a 0 dB signal, so
	// Dynamics and Sens change the feel more than the level, and past 50%
	// (where louder comes out quieter) a measured 8 dB more at the top.
	// Swell's own makeup is added below, from how far down it holds things.
	float makeup_db = 0.5f * fminf(slope, 1.0f) * -thr + 8.0f * sag;
	float sw_in = st->sw_in, sw_out = st->sw_out;
	float swell_mk = (0.0f < p[kSwell]  &&  1e-9f < sw_in) ? tg_clamp(sqrtf(sw_in / fmaxf(sw_out, sw_in * (1.0f / 64.0f))), 1.0f, 8.0f) : 1.0f;	// Up to +18 dB
	makeup_db += tg_gain_db(swell_mk);
	tg_ramp_begin(&st->out, tg_db(p[kOutput] + makeup_db), frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// Physics: left blends in a spring at 6 Hz, its damping from 0.6 (one
	// soft bounce) down to 0.08 (rings for several); right adds jitter
	float phys = tg_clamp(p[kPhysics], -1.0f, 1.0f);
	float bounce = (phys < 0.0f) ? -phys : 0.0f;
	float twitch = (0.0f < phys) ? phys : 0.0f;
	float sc = TG_TWO_PI * 6.0f * 4.0f / sr;				// The spring's rate, per tick
	float sk = sc * sc, sd = 2.0f * (0.6f - 0.52f * bounce) * sc;

	// Swell: the fade-in time, 20 ms .. 2 s (0 = off)
	float swell_amt = p[kSwell];
	unsigned swelling = (0.0f < swell_amt);
	float swell_up = swelling ? coef4(tg_ms_coef(20.0f * tg_pow2(6.64f * swell_amt), sr)) : 1.0f;
	float fast_r = coef4(tg_ms_coef(40.0f, sr));			// (It jumps straight up to a peak)
	float slow_c = coef4(tg_ms_coef(120.0f, sr));
	unsigned refractory = (unsigned)(0.06f * sr) >> 2;		// 60 ms between onsets, in ticks
	float sw_c = coef4(tg_ms_coef(1000.0f, sr));			// Swell's level, over about a second

	// Gate: threshold -80 .. -30 dB; opens in 1 ms, closes at Release
	float gate_amt = p[kGate];
	float gate_thr = tg_db(-80.0f + 50.0f * gate_amt);
	float gate_open = coef4(tg_ms_coef(1.0f, sr)), gate_close = rel4;

	// Dyn EQ: +-9 dB of tilt at 12 dB of reduction
	float eq = p[kEQ];
	float eq_coef = tg_onepole_coef(p[kEQFreq], sr);

	// Locals, so they stay in registers
	float gr = st->gr, sp = st->sp, vel = st->vel, gain = st->gain;
	float fast = st->fast, slow = st->slow, swell = st->swell, gate = st->gate;
	float lp_l = st->lp[0], lp_r = st->lp[1];
	float lo_g = st->lo_g, hi_g = st->hi_g;
	float out = st->out.value, out_step = st->out.step;
	float mix = st->mix.value, mix_step = st->mix.step;
	unsigned since = st->since, falling = st->falling;

	for (unsigned i0 = 0; i0 < frames; i0 += 4u)
	{
		unsigned n = (frames - i0 < 4u) ? frames - i0 : 4u;
		float level = 0.0f;
		for (unsigned i = i0; i < i0 + n; i++)
			level = fmaxf(level, fmaxf(fabsf(blk->in_l[i]), fabsf(blk->in_r[i])));
		float level_db = tg_gain_db(fmaxf(level, 1e-5f));

		// The gain computer, with a 6 dB soft knee
		float over = level_db - thr;
		float want;
		if (over <= -3.0f)
			want = 0.0f;
		else if (over < 3.0f)
			want = slope * (over + 3.0f) * (over + 3.0f) * (1.0f / 12.0f);
		else
			want = slope * over;

		// Twitch: a random offset, redrawn every 2 to 10 ms, as big as 40%
		// of the reduction (and at least 1 dB while compressing)
		if (0.0f < twitch)
		{
			if (st->jitter_left == 0u)
			{
				st->jitter = tg_noise(&st->seed);
				st->jitter_left = 24u + ((st->seed >> 24) & 0x5Fu);
			}
			st->jitter_left--;
			if (0.0f < want)
				want = fmaxf(want + twitch * st->jitter * fmaxf(0.4f * want, 1.0f), 0.0f);
		}

		// The follower, then the spring hung on it
		gr += (want - gr) * ((gr < want) ? atk4 : rel4);
		float red = gr;
		if (0.0f < bounce)
		{
			vel += (gr - sp) * sk - vel * sd;
			sp += vel;
			red = fmaxf(gr + (sp - gr) * bounce, 0.0f);
		}
		else
		{
			sp = gr;
			vel = 0.0f;
		}

		// Swell: an onset is the fast follower jumping past 1.6 times the slow one
		fast = (fast < level) ? level : fast + (level - fast) * fast_r;
		slow += (fast - slow) * slow_c;				// (Smooths the fast one, so a steady tone reads the same in both)
		since++;
		if (swelling)
		{
			if (refractory < since  &&  1.6f * slow + 0.002f < fast)
			{
				since = 0;
				falling = 1;
			}
			if (falling)
			{
				swell *= 0.3f;					// Down in about 1 ms
				if (swell < 0.002f)
					falling = 0;
			}
			else
				swell += (1.0f - swell) * swell_up;
		}
		else
			swell += (1.0f - swell) * 0.3f;

		// Gate
		if (0.0f < gate_amt)
			gate += (((gate_thr < fast) ? 1.0f : 0.0f) - gate) * ((gate_thr < fast) ? gate_open : gate_close);
		else
			gate = 1.0f;

		float target = tg_db_fast(-red) * swell * gate;
		float l2 = level * level;
		sw_in += (l2 - sw_in) * sw_c;
		sw_out += (l2 * swell * swell - sw_out) * sw_c;
		float g_step = (target - gain) / (float)n;

		// Dyn EQ's band gains for this tick
		float tilt = eq * fminf(red * (1.0f / 12.0f), 1.0f) * 4.5f;	// dB each way
		float lo_t = tg_db_fast(-tilt), hi_t = tg_db_fast(tilt);
		float lo_step = (lo_t - lo_g) / (float)n, hi_step = (hi_t - hi_g) / (float)n;

		for (unsigned i = i0; i < i0 + n; i++)
		{
			gain += g_step;
			lo_g += lo_step;
			hi_g += hi_step;
			float in_l = blk->in_l[i], in_r = blk->in_r[i];
			lp_l += (in_l - lp_l) * eq_coef;
			lp_r += (in_r - lp_r) * eq_coef;
			float g = gain * out;
			float wl = (lp_l * lo_g + (in_l - lp_l) * hi_g) * g;
			float wr = (lp_r * lo_g + (in_r - lp_r) * hi_g) * g;
			blk->out_l[i] = tg_safe(in_l + (wl - in_l) * mix);
			blk->out_r[i] = tg_safe(in_r + (wr - in_r) * mix);
			out += out_step;
			mix += mix_step;
		}
	}

	st->gr = tg_flush(gr);
	st->sp = tg_flush(sp);
	st->vel = tg_flush(vel);
	st->gain = gain;
	st->fast = tg_flush(fast);
	st->slow = tg_flush(slow);
	st->swell = swell;
	st->sw_in = tg_flush(sw_in);
	st->sw_out = tg_flush(sw_out);
	st->gate = gate;
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->lo_g = lo_g;
	st->hi_g = hi_g;
	st->since = (since < 1000000u) ? since : 1000000u;
	st->falling = falling;
	tg_ramp_end(&st->out, tg_db(p[kOutput] + makeup_db));
	tg_ramp_end(&st->mix, p[kMix]);
}

const mp_fx_desc mp_swellpress_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.swellpress", "Swell Press", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDynamics, kSwell,
	sizeof(swellpress_state), 0,
	swellpress_init, swellpress_reset, swellpress_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_swellpress_desc);
