//
//  sixstring.c
//  Six String: six plucked strings that the sound plays, from the X/Y pad.
//  X moves from smooth (the strings hum along with everything, like the
//  sympathetic strings on a sitar) through strum (each hit sweeps across the
//  strings) to pluck (each hit snaps all six at once, short and bright).
//  Y tunes them.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Live FX only.
//
//  How it works:
//
//    - Each string is a Karplus-Strong loop: a delay line one period long,
//      with a low-pass in the loop, fed back with a gain set for its decay.
//      Whatever goes in comes out as a plucked tone at that pitch.
//    - The six are tuned in fifths and octaves over the root (0, 7, 12, 19,
//      24 and 31 semitones up), an open chord with no third, so it fits a
//      major or a minor song alike. They're panned low on the left to high
//      on the right.
//    - The input reaches the strings two ways. Smooth feeds it in all the
//      time, so the strings ring with whatever is playing. Strum and pluck
//      listen for hits (a fast level jumping well past a slow one) and open
//      a short window of the input into each string: one after another for a
//      strum, all at once for a pluck. Strums alternate down and up.
//    - The strings run at 24 kHz (see tg_ks.h), which halves their cost.
//    - A slow makeup holds the strings at about the input's level, since a
//      sparse pluck carries far less than a hum, but no higher than puts
//      their peaks at 0.55, so plucks don't hit the limiter. It only follows while
//      there's input, so a ring-out keeps its gain.
//    - Let go and the strings ring out (the host keeps the output wet while
//      they do).
//
//  The pad:
//
//    X, Style, left to right:
//      Smooth: fed all the time, 4 s decay, dark and soft.
//      Strum (middle): each hit sweeps the strings 30 ms apart, through a
//        40 ms window, 1.5 s decay.
//      Pluck: each hit snaps all six through a 6 ms window with a click,
//        0.35 s decay, bright.
//      Everything in between blends: the strum tightens toward a pluck, the
//      steady feed fades out toward the middle.
//    Y, Pitch: the root, C2 to C4 (C3 in the middle), stepping through the
//      notes of the project's key (every semitone in a chromatic project).
//      A new root glides there over about 20 ms (a block at a time), like
//      bending the strings.
//
//  1.3: Y steps through the notes of the project's key instead of every
//  semitone, so the strings stay in key wherever you put them. A chromatic
//  project works as before.
//

#include "../tg_ks.h"

enum { kStyle, kPitch, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "style", "Style", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
	{ "pitch", "Pitch", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
};

#define kStrings	6u
#define kSemis		24u					// Root range: C2 .. C4
#define kLowHz		65.406395f			// C2
#define kLowestHz	60.0f				// Line length is set for this
#define kMaxFrames	128u				// Longer blocks run in parts
#define kMakeMin	0.5f
#define kMakeMax	8.0f
#define kClickAmp	0.25f
#define kPeakMax	0.55f				// Where the makeup stops, at the strings' peak
#define kDry		0.7f
#define kWet		0.8f

static const unsigned char k_tuning[kStrings] = { 0, 7, 12, 19, 24, 31 };
static const float k_pan_l[kStrings] = { 0.97f, 0.91f, 0.82f, 0.71f, 0.59f, 0.45f };
static const float k_pan_r[kStrings] = { 0.26f, 0.42f, 0.57f, 0.71f, 0.81f, 0.89f };

typedef struct
{
	float		sample_rate;			// The strings run at half of it
	float*		buf;					// kStrings lines of len floats
	unsigned	len;
	unsigned	w;
	unsigned	valid;					// Lines cleared since reset
	tg_ks_rate	rate;

	float		period[kStrings];		// Loop length now (ticks), gliding to the target
	float		z[kStrings];			// Loop filter memory
	float		target[kStrings];		// Loop length for the root (ticks)
	float		fb[kStrings];			// Loop gain, and the steady feed's
	float		feed_k[kStrings];		// scale, kept until they change
	float		last_x;
	int			last_root;
	unsigned	gate_wait[kStrings];	// Ticks until this string's window opens
	unsigned	gate_left[kStrings];	// Ticks left in it
	unsigned	gate_len[kStrings];

	int			root;					// Semitones over C2, -1 before the first
	int			at;						// Which of the key's roots Y is on, -1 before the first
	float		fast, slow;				// Hit detector
	unsigned	holdoff;
	unsigned	up;						// Strum direction, flips each hit
	unsigned	seed;
	float		hp;
	float		hp_c, f_rel, s_c;		// Their coefficients, at the tick rate
	float		level;
	float		in_ms, wet_ms, makeup;
	float		wet_pk;					// The strings' recent peak, before the makeup
} six_state;


static void six_reset(void* state)
{
	six_state* st = (six_state*)state;
	for (unsigned v = 0; v < kStrings; v++)
	{
		st->period[v] = 0.0f;
		st->z[v] = 0.0f;
		st->gate_wait[v] = st->gate_left[v] = st->gate_len[v] = 0u;
	}
	memset(&st->rate, 0, sizeof(st->rate));
	st->last_x = -1.0f;
	st->last_root = -1;
	st->w = 0u;
	st->valid = 0u;
	st->root = -1;
	st->at = -1;
	st->fast = st->slow = 0.0f;
	st->holdoff = 0u;
	st->up = 0u;
	st->seed = 0x9E3779B9u;
	st->hp = 0.0f;
	st->level = 0.0f;
	st->in_ms = st->wet_ms = 0.0f;
	st->makeup = 1.0f;
	st->wet_pk = 0.0f;
}

static void six_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Six String 1.2.0");
	six_state* st = (six_state*)state;
	st->sample_rate = info->sample_rate;
	st->buf = (float*)info->buffer;
	st->len = (unsigned)(0.5f * info->sample_rate / kLowestHz) + 8u;
	float sr2 = 0.5f * info->sample_rate;
	st->hp_c = tg_onepole_coef(70.0f, sr2);
	st->f_rel = tg_onepole_coef(200.0f, sr2);			// Fast: the level smoothed at 200 Hz
	st->s_c = tg_onepole_coef(4.0f, sr2);
	if (kStrings * st->len * sizeof(float) > info->buffer_bytes)
		st->len = info->buffer_bytes / (kStrings * sizeof(float));
	six_reset(state);
}

static void six_run(six_state* st, const mp_fx_block* blk, unsigned i0, unsigned n)
{
	const float* p = blk->params;
	float sr = st->sample_rate, sr2 = 0.5f * sr;
	unsigned len = st->len;
	unsigned engaged = blk->engaged;
	const float* in_l = blk->in_l + i0;
	const float* in_r = blk->in_r + i0;

	// The buffer isn't cleared on reset (the host's rule), so the first
	// block after one clears the lines before anything reads them
	if (!st->valid)
	{
		memset(st->buf, 0, kStrings * len * sizeof(float));
		st->valid = 1u;
	}

	// X: the style
	float x = tg_clamp(p[kStyle], 0.0f, 1.0f);
	float feed = tg_clamp(1.0f - 2.0f * x, 0.0f, 1.0f);			// Steady feed, gone by the middle
	float hits = 1.0f - 0.7f * feed;								// Hit windows (some in smooth too)
	float spread_ms = 30.0f * tg_clamp(2.0f - 2.0f * x, 0.0f, 1.0f);	// Strum: 30 ms, 0 at pluck
	float window_ms = 40.0f - 34.0f * tg_clamp(2.0f * x - 1.0f, 0.0f, 1.0f);
	float click = kClickAmp * tg_clamp((x - 0.6f) * 2.5f, 0.0f, 1.0f);
	float t60 = (x < 0.5f) ? 4.0f * tg_pow2(-2.83f * x) : 1.5f * tg_pow2(-4.2f * (x - 0.5f));	// 4 > 1.5 > 0.35 s
	float damp = 0.45f - 0.3f * x;								// Dark .. bright

	// Y: the root, from the notes of the project's key between C2 and C4
	// (every semitone when it's chromatic), with a little hysteresis
	unsigned char roots[kSemis + 1u];
	unsigned count = 0;
	for (unsigned s = 0; s <= kSemis; s++)
		if (tg_in_key(blk->transport, 36 + (int)s))
			roots[count++] = (unsigned char)s;
	float raw = tg_clamp(p[kPitch], 0.0f, 1.0f) * (float)count;
	int at = (int)raw;
	if ((int)count - 1 < at)
		at = (int)count - 1;
	if (0 <= st->at  &&  st->at < (int)count  &&  (float)st->at - 0.2f < raw  &&  raw < (float)st->at + 1.2f)
		at = st->at;
	st->at = at;
	int root = roots[at];
	st->root = root;

	// The input: mono, down to the tick rate, high-passed; the hit detector
	// runs on the ticks
	float tick_in[kMaxFrames / 2u + 1u], tl[kMaxFrames / 2u + 1u], tr[kMaxFrames / 2u + 1u];
	float e_in = 0.0f;
	unsigned ph0 = st->rate.ph;
	unsigned m = tg_ks_down2(&st->rate, in_l, in_r, n, tick_in, &e_in);
	float hp = st->hp, fast = st->fast, slow = st->slow;
	float hp_c = st->hp_c, f_rel = st->f_rel, s_c = st->s_c;
	unsigned holdoff = st->holdoff, holdoff_len = (unsigned)(0.06f * sr2);
	int hit_at = -1;
	for (unsigned i = 0; i < m; i++)
	{
		float t = tick_in[i];
		hp += (t - hp) * hp_c;
		t -= hp;
		tick_in[i] = t;
		float a = fabsf(t);
		fast += (a - fast) * f_rel;
		slow += (a - slow) * s_c;
		if (hit_at < 0  &&  2.0f * slow + 2e-3f < fast  &&  i >= holdoff)
			hit_at = (int)i;
	}
	// The hold-off after a hit, in ticks (a block's worth at a time)
	holdoff = (holdoff > m) ? holdoff - m : 0u;
	if (0 <= hit_at)
		holdoff = (unsigned)hit_at + holdoff_len - m;
	st->hp = tg_flush(hp);
	st->fast = tg_flush(fast);
	st->slow = tg_flush(slow);
	st->holdoff = holdoff;

	// A hit opens each string's window, one after another (in ticks)
	if (0 <= hit_at  &&  engaged)
	{
		unsigned spread = (unsigned)(spread_ms * 0.001f * sr2);
		unsigned window = (unsigned)(window_ms * 0.001f * sr2) + 1u;
		for (unsigned v = 0; v < kStrings; v++)
		{
			unsigned rank = st->up ? kStrings - 1u - v : v;
			st->gate_wait[v] = (unsigned)hit_at + rank * spread;
			st->gate_left[v] = st->gate_len[v] = window;
		}
		st->up ^= 1u;
	}

	float mk = st->makeup;

	memset(tl, 0, m * sizeof(float));
	memset(tr, 0, m * sizeof(float));
	float glide = tg_clamp((float)n / (0.02f * sr), 0.0f, 1.0f);
	// The windows: when they open together (a pluck) the six strings' first
	// passes add up, so each gets less, down to a sixth
	float together = 1.0f - spread_ms * (1.0f / 30.0f);
	float k_hit = engaged ? hits * 1.2f / (1.0f + 5.0f * together) : 0.0f;
	float k_click = click / mk;
	float ex[kStrings][kMaxFrames / 2u + 1u];
	tg_ks_voice vc[kStrings];
	for (unsigned v = 0; v < kStrings; v++)
	{
		if (root != st->last_root)
		{
			float hz = kLowHz * tg_pow2((float)(root + (int)k_tuning[v]) * (1.0f / 12.0f));
			st->target[v] = sr2 / hz;
		}
		float target_p = st->target[v] - damp;
		float per = st->period[v];
		if (per <= 0.0f)
			per = target_p;
		unsigned moving = (1e-4f < fabsf(target_p - per));
		if (moving)
			per += (target_p - per) * glide;
		st->period[v] = per;
		if (moving  ||  x != st->last_x)
		{
			float fb = tg_pow2(-9.9657843f * (per + damp) / (t60 * sr2));	// 10^(-3 P / (T sr))
			st->fb[v] = fb;
			st->feed_k[v] = sqrtf(fmaxf(1.0f - fb * fb, 0.0f)) * 0.41f;		// / sqrt(6): six share it
		}
		float fb = st->fb[v];
		float k_feed = engaged ? st->feed_k[v] * feed : 0.0f;

		// This string's drive: the steady feed, plus its hit window if open
		unsigned wait = st->gate_wait[v], left = st->gate_left[v];
		vc[v].drive = tick_in;
		vc[v].kd = k_feed;
		if (left  &&  wait < m)
		{
			float win_step = 1.0f / (float)st->gate_len[v];
			for (unsigned i = 0; i < m; i++)
				ex[v][i] = tick_in[i] * k_feed;
			unsigned end = (left < m - wait) ? wait + left : m;
			float env = (float)left * win_step;							// 1 .. 0 over the window
			for (unsigned i = wait; i < end; i++)
			{
				ex[v][i] += env * (tick_in[i] * k_hit + (env * env) * k_click * tg_noise(&st->seed));
				env -= win_step;
			}
			left -= end - wait;
			wait = 0u;
			vc[v].drive = ex[v];
			vc[v].kd = 1.0f;
		}
		else if (wait)
			wait -= (wait < m) ? wait : m;
		st->gate_wait[v] = wait;
		st->gate_left[v] = left;

		vc[v].line = st->buf + v * len;
		vc[v].per = per;
		vc[v].fb = fb;
		vc[v].pl = k_pan_l[v];
		vc[v].pr = k_pan_r[v];
		vc[v].z = &st->z[v];
	}
	st->last_root = root;
	st->last_x = x;
	for (unsigned v = 0; v < kStrings; v += 2u)
	{
		tg_ks_pair(&vc[v], &vc[v + 1u], len, st->w, damp, m, tl, tr);
	}
	st->w = (st->w + m) % len;

	// The wet's level and peak, at the tick rate (for the makeup and the tail)
	float e_wet = 0.0f, pk = 0.0f;
	for (unsigned i = 0; i < m; i++)
	{
		e_wet += tl[i] * tl[i] + tr[i] * tr[i];
		pk = fmaxf(pk, fmaxf(fabsf(tl[i]), fabsf(tr[i])));
	}
	e_wet *= 2.0f;
	st->wet_pk = fmaxf(pk, st->wet_pk * tg_clamp(1.0f - (float)n / (0.5f * sr), 0.0f, 1.0f));	// Falls over 0.5 s

	// Makeup: the strings at about the input's level, but never so high that
	// their peak passes kPeakMax. The strings are already worked out for
	// this block, so its own peak counts: a hot pluck after quiet ones is
	// caught before it's heard, not after.
	float target = mk;
	if (1e-7f < st->in_ms  &&  1e-9f < st->wet_ms)
		target = tg_clamp(sqrtf(st->in_ms / st->wet_ms), kMakeMin, kMakeMax);
	float cap = (1e-6f < st->wet_pk) ? kPeakMax / (kWet * st->wet_pk) : kMakeMax;
	target = fminf(target, cap);
	mk = fminf(mk, cap);
	float mk1 = mk + (target - mk) * 0.05f;
	float peak = pk * fmaxf(mk, mk1) * kWet;

	// Back to frames (a tick and a half late, see tg_ks.h) and the mix
	float gw = mk * kWet, gs = (mk1 - mk) * kWet / (float)n;		// The wet's gain, ramped
	float* out_l = blk->out_l + i0;
	float* out_r = blk->out_r + i0;
	tg_ks_rate* rt = &st->rate;
	float p1l = rt->p1[0], p2l = rt->p2[0], p1r = rt->p1[1], p2r = rt->p2[1];
	// (A frame that starts a pair plays halfway between the last two ticks;
	// one that ends it takes the next tick and plays the one before.)
#define SIX_OUT(i, wl, wr) \
	{ \
		gw += gs; \
		float a_ = (wl) * gw, b_ = (wr) * gw; \
		float l_ = in_l[i], r_ = in_r[i]; \
		out_l[i] = tg_safe(l_ * kDry + a_); \
		out_r[i] = tg_safe(r_ * kDry + b_); \
	}
	unsigned i = 0, k = 0;
	if (ph0  &&  0u < n)
	{
		p2l = p1l; p2r = p1r; p1l = tl[k]; p1r = tr[k]; k++;
		SIX_OUT(0, p2l, p2r)
		i = 1u;
	}
	for (; i + 1u < n; i += 2u)
	{
		SIX_OUT(i, 0.5f * (p1l + p2l), 0.5f * (p1r + p2r))
		p2l = p1l; p2r = p1r; p1l = tl[k]; p1r = tr[k]; k++;
		SIX_OUT(i + 1u, p2l, p2r)
	}
	unsigned ph = 0u;
	if (i < n)
	{
		SIX_OUT(i, 0.5f * (p1l + p2l), 0.5f * (p1r + p2r))
		ph = 1u;
	}
#undef SIX_OUT
	rt->p1[0] = tg_flush(p1l);
	rt->p2[0] = tg_flush(p2l);
	rt->p1[1] = tg_flush(p1r);
	rt->p2[1] = tg_flush(p2r);
	rt->ph = ph;
	st->makeup = mk1;
	st->level = peak;
	if (1e-7f < e_in / (float)n)
	{
		float c = tg_clamp((float)n / (0.5f * sr), 0.0f, 1.0f);		// 0.5 s
		st->in_ms += (e_in / (float)n - st->in_ms) * c;
		st->wet_ms += (e_wet / (float)n - st->wet_ms) * c;
	}
}

static void six_process(void* state, const mp_fx_block* blk)
{
	six_state* st = (six_state*)state;
	unsigned frames = blk->frames;
	if (!blk->engaged  &&  st->level < 1e-5f)
	{
		memmove(blk->out_l, blk->in_l, frames * sizeof(float));
		memmove(blk->out_r, blk->in_r, frames * sizeof(float));
		return;
	}
	for (unsigned i0 = 0; i0 < frames; i0 += kMaxFrames)
		six_run(st, blk, i0, (frames - i0 < kMaxFrames) ? frames - i0 : kMaxFrames);
}

static unsigned six_tail(void* state)
{
	return 1e-4f < ((six_state*)state)->level;
}

const mp_fx_desc mp_sixstring_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.sixstring", "Six String", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kStyle, kPitch,
	sizeof(six_state), kStrings * 808u * sizeof(float),
	six_init, six_reset, six_process, six_tail,
	MP_FX_CONTEXT_LIVE,
	0, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_sixstring_desc);
