//
//  bloomfield.c
//  Bloom Field: a sampler that listens. Every new note you play is caught
//  and blooms into a pad (Freeze), and its first moment repeats (Glitch),
//  until the next note takes its place.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Listening: a fast level follower against a slow one; a note starts when
//  the fast one jumps past the slow one (Sens sets how big a jump, and how
//  quiet a note still counts). Hold stops it listening, so what it has stays.
//
//  Freeze: 25 ms after a note starts (past its attack), the next 107 ms are
//  recorded, and a pad made from them fades in over Swell while the last
//  one fades out. The pad is two grains (50 ms, crossfading) reading from
//  random places in the recording, so it sustains without a loop you can
//  hear; Spread pans each grain somewhere random, for width.
//  Octave plays the grains an octave down or up.
//
//  Glitch: each note is recorded from its start for Size, then repeats from
//  there; the next note cuts it off (in 5 ms) and starts its own. While a
//  note is recording, the dry sound carries it.
//
//  Sustain sets how long both hold: from 0.2 s to forever at 100%. Error
//  adds mistakes: grains detuned and reversed; repeats reversed, at half
//  speed, cut short, started somewhere else, or skipped. Texture is lo-fi
//  to the left (down to 4 bits) and gritty drive to the right.
//
//  Memory: two pad recordings and two glitch recordings (so one can play or
//  fade while the next records), stereo, at half rate (24 kHz) in 16 bits:
//  the whole 64 KB. Playback runs at 24 kHz too; the frames between are
//  interpolated.
//
//  1.3: Hold is a latching button.
//

#include "../tg_dsp.h"

// Slots, in half-rate stereo frames (each one 32-bit word: left low, right high)
#define kPadLen		2560u		// 107 ms
#define kGlitchLen	5632u		// 235 ms
#define O_PAD0		0u
#define O_PAD1		kPadLen
#define O_GL0		(2u * kPadLen)
#define O_GL1		(2u * kPadLen + kGlitchLen)
#define kWords		(2u * kPadLen + 2u * kGlitchLen)		// 16384 words, 64 KB

#define kGrain		1200.0f		// Grain length, half-rate frames (50 ms)
#define kCatch		600u		// Wait after a note starts before the pad records (25 ms)
#define kEdge		48.0f		// Fades at a repeat's ends (2 ms)

enum { kFreeze, kGlitch, kSize, kSens, kOctave, kSwell, kSustain, kError, kTexture, kTone, kDetune, kHold, kMix, kSpread, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "frz",    "Freeze",  0.0f,   1.0f,    0.7f,   mp_unit_percent, mp_curve_linear },
	{ "glt",    "Glitch",  0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "size",   "Size",    20.0f,  235.0f,  120.0f, mp_unit_ms,      mp_curve_exp },
	{ "sens",   "Sens",    0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear },
	{ "oct",    "Octave",  0.0f,   2.0f,    1.0f,   mp_unit_choice,  mp_curve_linear },
	{ "swell",  "Swell",   10.0f,  3000.0f, 300.0f, mp_unit_ms,      mp_curve_exp },
	{ "sus",    "Sustain", 0.0f,   1.0f,    0.8f,   mp_unit_percent, mp_curve_linear },
	{ "err",    "Error",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "tex",    "Texture", -1.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "tone",   "Tone",    0.0f,   1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },	// 100% = open
	{ "detune", "Detune",  0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	TG_TOGGLE("hold", "Hold", 0.0f),
	{ "mix",    "Mix",     0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear },
	{ "spread", "Spread",  0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear },
};

static const char* const k_octave_names[] = { "Down", "Off", "Up" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, k_octave_names, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

typedef struct
{
	float		phase;			// 0..1 through the grain
	float		start;			// Where it reads from (half-rate frames into the slot)
	float		rate;			// Frames per tick (negative: reversed)
	float		pan;			// Spread: -1 (left) .. 1 (right)
} grain;

typedef struct
{
	unsigned	slot;			// Word offset of its recording
	unsigned	on;
	float		env, target, step;	// Its level, where it's going, and how fast (per tick)
	grain		g[2];			// Half a grain apart
} pad_voice;

typedef struct
{
	unsigned	slot;			// Word offset of its recording
	unsigned	on;
	unsigned	recorded;		// Frames recorded so far (it plays once it has Size)
	unsigned	len;			// This repeat's length
	float		t;				// Where it is in this repeat
	float		rate;			// 1, 0.5 or -1 (reversed)
	float		start;			// Where this repeat starts
	float		gain;			// Fades with each repeat (Sustain)
	float		mute;			// 0 for a skipped repeat
	float		fade, fade_step;	// Cut-off fade (5 ms) when the next note comes
} glitch_voice;

typedef struct
{
	unsigned*	buf;
	float		sample_rate;
	unsigned	seed;
	float		fast, slow;		// The note detector's followers
	unsigned	since;			// Frames since the last note
	// The pad's capture
	unsigned	cap_slot;		// Where it records next
	unsigned	cap_wait;		// Frames until it starts
	unsigned	cap_pos;		// Frames recorded
	unsigned	capturing;
	pad_voice	pv[2];			// The pad now, and the one fading out
	// Glitch
	glitch_voice gv[2];			// The repeating note, and the one being cut off
	unsigned	gl_next;		// The slot the next note records into
	// Half rate
	float		acc_l, acc_r;	// The pair being averaged
	unsigned	ph;				// 1 on the second frame of a pair
	float		prev[2], cur[2];	// The wet sound's last two values
	float		peak;			// The wet output's peak (for sleeping)
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
	float		tone[2];		// Tone's low-pass, per side
} bloomfield_state;


static void bloomfield_reset(void* state)
{
	bloomfield_state* st = (bloomfield_state*)state;
	unsigned* buf = st->buf;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->buf = buf;
	st->sample_rate = sr;
	st->hold = hold;
	st->seed = 0x0B100Fu;
	st->since = 1000000u;
	st->cap_slot = O_PAD0;
	st->gl_next = O_GL0;
}

static void bloomfield_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Bloom Field 1.2.0");
	bloomfield_state* st = (bloomfield_state*)state;
	st->buf = (unsigned*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.3f, info->sample_rate);
	bloomfield_reset(state);
}

static inline float rnd01(unsigned* seed)
{
	return 0.5f * (tg_noise(seed) + 1.0f);
}

// Both channels at a fractional position in a slot (pos >= 0, pos + 1 inside it)
static inline void tap2(const unsigned* buf, unsigned slot, float pos, float* l, float* r)
{
	unsigned i = (unsigned)pos;
	float f = pos - (float)i;
	unsigned a = buf[slot + i], b = buf[slot + i + 1u];
	float al = (float)(short)(a & 0xFFFFu), ar = (float)(short)(a >> 16);
	float bl = (float)(short)(b & 0xFFFFu), br = (float)(short)(b >> 16);
	*l = al + (bl - al) * f;
	*r = ar + (br - ar) * f;
}

// One channel
static inline float tap1(const unsigned* buf, unsigned slot, float pos, unsigned ch)
{
	unsigned i = (unsigned)pos;
	float f = pos - (float)i;
	unsigned a = buf[slot + i], b = buf[slot + i + 1u];
	float fa = (float)(short)(ch ? (a >> 16) : (a & 0xFFFFu));
	float fb = (float)(short)(ch ? (b >> 16) : (b & 0xFFFFu));
	return fa + (fb - fa) * f;
}

// Two values into one word (left low). Truncated rather than rounded: these
// are recordings, not a feedback loop, so the half-step bias doesn't build up
static inline unsigned pack(float l, float r)
{
#if defined(__ARM_FEATURE_SAT)
	int a = __ssat((int)(l * 32767.0f), 16), b = __ssat((int)(r * 32767.0f), 16);
#else
	int a = (int)tg_clamp(l * 32767.0f, -32767.0f, 32767.0f), b = (int)tg_clamp(r * 32767.0f, -32767.0f, 32767.0f);
#endif
	return ((unsigned)a & 0xFFFFu) | ((unsigned)b << 16);
}

// A new grain: somewhere random in the recording, with Error's detune and reversal
// (Not inlined: it runs once per grain, and inlined into the loops it costs
// them registers)
static __attribute__((noinline)) void new_grain(grain* g, unsigned* seed, float rate, float err)
{
	float r = rate;
	if (0.0f < err)
	{
		r *= tg_pow2(err * 0.083f * tg_noise(seed));		// Up to a semitone either way
		if (rnd01(seed) < 0.25f * err)
			r = -r;
	}
	// A grain has to fit in the pad: an octave up with Detune and Error on
	// top can ask for a little more than there is, so the rate stops there
	const float most = ((float)kPadLen - 4.0f) / kGrain;
	r = tg_clamp(r, -most, most);
	float span = fabsf(r) * kGrain + 2.0f;
	float room = (float)kPadLen - span;
	g->start = rnd01(seed) * room + ((r < 0.0f) ? span - 1.0f : 0.0f);
	g->rate = r;
	g->pan = tg_noise(seed);
}

static void bloomfield_process(void* state, const mp_fx_block* blk)
{
	bloomfield_state* st = (bloomfield_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float sr = st->sample_rate, hr = 0.5f * sr;
	unsigned* const buf = st->buf;

	// Asleep: nothing coming in, nothing playing
	if (!st->capturing  &&  tg_idle(&st->quiet, st->hold, st->peak, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		return;
	}

	float frz = p[kFreeze], glt = p[kGlitch];
	unsigned holding = tg_choice(p[kHold]);
	float err = p[kError];
	unsigned oct = tg_choice(p[kOctave]);
	float rate = (oct == 0u) ? 0.5f : ((oct == 2u) ? 2.0f : 1.0f);
	float spread = p[kSpread];								// How far grains pan
	// Detune: the two grains of a pad play up to 25 cents apart, one sharp
	// and one flat, so the pad chorus-beats against itself
	float det_up = tg_pow2(p[kDetune] * (25.0f / 1200.0f)), det_dn = 1.0f / det_up;
	// Tone: a low-pass on the pad, from open (100%) down to 1 kHz
	unsigned toned = (p[kTone] < 0.999f);
	float tone_c = tg_onepole_coef(1000.0f * tg_pow2(3.6f * p[kTone]), 0.5f * st->sample_rate);
	unsigned glen = (unsigned)(p[kSize] * 0.001f * hr);
	if (kGlitchLen - 2u < glen)
		glen = kGlitchLen - 2u;
	if (glen < 64u)
		glen = 64u;

	// Sustain: 0.2 s .. 20 s to fall 60 dB, forever at 100%
	float sus = p[kSustain];
	float t60 = 0.2f * tg_pow2(6.64f * sus);
	float keep_chunk = (0.995f <= sus) ? 1.0f : tg_pow2(-9.9657843f * 32.0f / (t60 * hr));	// Per chunk (32 ticks)
	float rep_keep = 1.0f;
	float swell_step = 1.0f / (p[kSwell] * 0.001f * hr);

	// Texture: left, fewer bits; right, drive
	float tex = p[kTexture];
	float qs = (tex < 0.0f) ? tg_pow2(15.0f + 11.0f * tex) : 0.0f;	// Steps per unit (16 bits down to 4)
	float qi = (0.0f < qs) ? 1.0f / qs : 0.0f;
	float drv = (0.0f < tex) ? 1.0f + 6.0f * tex : 1.0f;
	float drv_n = tg_pow2(-0.75f * tg_log2(drv));

	// The note detector: Sens sets how big a jump (2.6x .. 1.3x) and how
	// quiet a note still counts (-30 .. -60 dB)
	float sens = p[kSens];
	float jump = 2.6f - 1.3f * sens;
	float floor_lvl = tg_db(-30.0f - 30.0f * sens);
	float fast_r = tg_ms_coef(30.0f, sr) * 64.0f, slow_c = tg_ms_coef(150.0f, sr) * 64.0f;
	unsigned refractory = (unsigned)(0.08f * sr);

	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;
	float mix = st->mix.value, mix_step = st->mix.step;
	unsigned seed = st->seed;
	float peak = 0.0f;
	const float s16 = 1.0f / 32767.0f;
	float frz_s = frz * s16, glt_s = glt * s16;
	if (st->gv[0].on)
		rep_keep = (0.995f <= sus) ? 1.0f : tg_pow2(-9.9657843f * (float)st->gv[0].len / (t60 * hr));

	float acc_l = st->acc_l, acc_r = st->acc_r;
	float prev_l = st->prev[0], prev_r = st->prev[1], cur_l = st->cur[0], cur_r = st->cur[1];
	unsigned ph = st->ph;

	// Chunks of up to 64 frames (32 half-rate ticks), each stage in a pass of
	// its own, so every loop fits in registers
	unsigned words[33];
	float pl[33], pr[33], ql[33], qr[33];
	for (unsigned i0 = 0; i0 < frames; i0 += 64u)
	{
		unsigned n = (frames - i0 < 64u) ? frames - i0 : 64u;
		const float* in_l = blk->in_l + i0;
		const float* in_r = blk->in_r + i0;

		// Listen, once a chunk
		float level = 0.0f;
		for (unsigned j = 0; j < n; j += 2u)			// (Every other frame is plenty to hear a note start)
			level = fmaxf(level, fmaxf(fabsf(in_l[j]), fabsf(in_r[j])));
		st->fast = (st->fast < level) ? level : st->fast - (st->fast - level) * fminf(fast_r, 1.0f);
		st->slow += (st->fast - st->slow) * fminf(slow_c, 1.0f);
		st->since += n;
		if (!holding  &&  refractory < st->since  &&  floor_lvl < st->fast  &&  jump * st->slow < st->fast)
		{
			st->since = 0;
			// The pad: record soon, into the slot no pad is playing from
			unsigned other = (st->cap_slot == O_PAD0) ? O_PAD1 : O_PAD0;
			if (st->pv[0].on  &&  st->pv[0].slot == st->cap_slot)
				st->cap_slot = other;
			for (unsigned v = 0; v < 2; v++)
				if (st->pv[v].on  &&  st->pv[v].slot == st->cap_slot)
				{
					st->pv[v].target = 0.0f;		// Out of the way, fast (5 ms)
					st->pv[v].step = 1.0f / (0.005f * hr);
				}
			st->capturing = 1;
			st->cap_wait = kCatch;
			st->cap_pos = 0;

			// Glitch: cut the repeating note off, record the new one
			if (st->gv[0].on)
			{
				st->gv[1] = st->gv[0];
				st->gv[1].fade_step = 1.0f / (0.005f * hr);
			}
			glitch_voice* g = &st->gv[0];
			g->slot = st->gl_next;
			st->gl_next = (st->gl_next == O_GL0) ? O_GL1 : O_GL0;
			g->on = 1;
			g->recorded = 0;
			g->len = glen;
			g->t = 0.0f;
			g->start = 0.0f;
			g->rate = 1.0f;
			g->gain = 1.0f;
			g->mute = 1.0f;
			g->fade = 1.0f;
			g->fade_step = 0.0f;
		}

		// Pass 1: the half-rate ticks (pairs averaged, packed)
		unsigned nt = 0, ph0 = ph, j = 0;
		if (ph  &&  0u < n)
		{
			words[nt++] = pack(0.5f * (acc_l + in_l[0]), 0.5f * (acc_r + in_r[0]));
			j = 1;
		}
		for (; j + 1u < n; j += 2u)
			words[nt++] = pack(0.5f * (in_l[j] + in_l[j + 1u]), 0.5f * (in_r[j] + in_r[j + 1u]));
		if (j < n)
		{
			acc_l = in_l[j];
			acc_r = in_r[j];
			ph = 1;
		}
		else
			ph = 0;

		// Pass 2: record (the pad's capture, the glitch's note)
		if (st->capturing)
		{
			unsigned t = 0;
			unsigned wait = st->cap_wait;
			unsigned skip = (wait < nt) ? wait : nt;		// Still waiting for the attack to pass
			wait -= skip;
			t = skip;
			st->cap_wait = wait;
			if (t < nt)
			{
				unsigned cp = st->cap_pos, room = kPadLen - cp;
				unsigned cnt = (nt - t < room) ? nt - t : room;
				unsigned* dst = buf + st->cap_slot + cp;
				for (unsigned k = 0; k < cnt; k++)
					dst[k] = words[t + k];
				cp += cnt;
				st->cap_pos = cp;
				if (cp == kPadLen)
				{
					// Captured: the new pad swells in, the last one fades
					st->capturing = 0;
					if (st->pv[0].on)
					{
						st->pv[1] = st->pv[0];
						st->pv[1].target = 0.0f;
						st->pv[1].step = swell_step;
					}
					pad_voice* v = &st->pv[0];
					v->slot = st->cap_slot;
					v->on = 1;
					v->env = 0.0f;
					v->target = 1.0f;
					v->step = swell_step;
					for (unsigned k = 0; k < 2; k++)
					{
						new_grain(&v->g[k], &seed, rate, err);
						v->g[k].phase = 0.5f * (float)k;
					}
					st->cap_slot = (st->cap_slot == O_PAD0) ? O_PAD1 : O_PAD0;
				}
			}
		}
		glitch_voice* g0 = &st->gv[0];
		if (g0->on  &&  g0->recorded <= g0->len)
		{
			unsigned rec = g0->recorded;
			for (unsigned t = 0; t < nt  &&  rec <= g0->len  &&  rec < kGlitchLen - 1u; t++)
				buf[g0->slot + rec++] = words[t];
			g0->recorded = rec;
		}

		// Pass 3: the pad, each voice's two grains (envelopes step once a chunk)
		for (unsigned t = 0; t < nt; t++)
			pl[t] = pr[t] = 0.0f;
		if (0.0f < frz)
		{
			for (unsigned vi = 0; vi < 2; vi++)
			{
				pad_voice* v = &st->pv[vi];
				if (!v->on)
					continue;
				float e0 = v->env;
				float fnt = (float)nt;
				v->env += tg_clamp(v->target - v->env, -v->step * fnt, v->step * fnt);
				if (vi == 0u)
					v->target *= keep_chunk;
				if ((vi == 1u  &&  v->env <= 0.0f)  ||  (vi == 0u  &&  v->env < 1e-4f  &&  v->target < 1e-4f))
				{
					v->on = 0;
					continue;
				}
				float e = 0.5f * (e0 + v->env);				// (Constant across the chunk: 1.3 ms)
				const unsigned* sb = buf + v->slot;
				// Both grains in one loop: grain 1 runs half a cycle behind
				// grain 0, so its window is 1 minus grain 0's, and it
				// starts over when grain 0 is halfway
				grain* ga = &v->g[0];
				grain* gb = &v->g[1];
				const float sc = e * (1.0f / 16384.0f);
				float phs = ga->phase;
				float sa = ga->start, ra = ga->rate * kGrain;
				float sb_ = gb->start, rb = gb->rate * kGrain;
				float la = (1.0f - spread * ga->pan) * sc, rra = (1.0f + spread * ga->pan) * sc;
				float lb = (1.0f - spread * gb->pan) * sc, rrb = (1.0f + spread * gb->pan) * sc;
				for (unsigned t = 0; t < nt; t++)
				{
					float before = phs;
					phs += 1.0f / kGrain;
					if (1.0f <= phs)
					{
						phs -= 1.0f;
						new_grain(ga, &seed, rate * det_up, err);
						sa = ga->start;
						ra = ga->rate * kGrain;
						la = (1.0f - spread * ga->pan) * sc;
						rra = (1.0f + spread * ga->pan) * sc;
					}
					else if (before < 0.5f  &&  0.5f <= phs)
					{
						new_grain(gb, &seed, rate * det_dn, err);
						sb_ = gb->start;
						rb = gb->rate * kGrain;
						lb = (1.0f - spread * gb->pan) * sc;
						rrb = (1.0f + spread * gb->pan) * sc;
					}
					float wa_ = 1.0f - fabsf(2.0f * phs - 1.0f);		// Grain 0's triangle; grain 1's is 1 minus it
					float phb = phs + ((phs < 0.5f) ? 0.5f : -0.5f);

					float at = sa + ra * phs;
					unsigned ia = (unsigned)at;
					int q = (int)((at - (float)ia) * 16384.0f);		// The fraction, Q14
					unsigned w0 = sb[ia], w1 = sb[ia + 1u];
					int al = TG_MAC_L(TG_MAC_L(0, w0, 16384 - q), w1, q);	// Both neighbors, weighted, in integers
					int ar = TG_MAC_R(TG_MAC_R(0, w0, 16384 - q), w1, q);

					float bt = sb_ + rb * phb;
					unsigned ib = (unsigned)bt;
					int qb = (int)((bt - (float)ib) * 16384.0f);
					unsigned w2 = sb[ib], w3 = sb[ib + 1u];
					int bl = TG_MAC_L(TG_MAC_L(0, w2, 16384 - qb), w3, qb);
					int br = TG_MAC_R(TG_MAC_R(0, w2, 16384 - qb), w3, qb);

					float wb_ = 1.0f - wa_;
					pl[t] += (float)al * (wa_ * la) + (float)bl * (wb_ * lb);
					pr[t] += (float)ar * (wa_ * rra) + (float)br * (wb_ * rrb);
				}
				ga->phase = phs;
				gb->phase = phs + ((phs < 0.5f) ? 0.5f : -0.5f);
			}
		}

		// Pass 4: glitch, once the note has Size recorded
		unsigned glitching = 0;
		if (0.0f < glt)
		{
			for (unsigned t = 0; t < nt; t++)
				ql[t] = qr[t] = 0.0f;
			for (unsigned vi = 0; vi < 2; vi++)
			{
				glitch_voice* v = &st->gv[vi];
				if (!v->on  ||  v->recorded <= v->len  ||  v->recorded < 4u)
					continue;							// Off, or still recording (the dry sound has it)
				glitching = 1;
				const unsigned* sb = buf + v->slot;
				float hi = (float)v->recorded - 2.0f;
				float kv = v->gain * v->mute * (1.0f / 16384.0f);
				// Locals, so they stay in registers
				float ft = v->t, len = (float)v->len, vrate = v->rate, vstart = v->start;
				float fade = v->fade, fstep = (vi == 1u) ? v->fade_step : 0.0f;
				for (unsigned t = 0; t < nt; t++)
				{
					fade -= fstep;
					if (fade <= 0.0f)
					{
						v->on = 0;
						break;
					}
					float edge = 1.0f;
					if (ft < kEdge  ||  len - ft < kEdge)
						edge = fminf(ft, len - ft) * (1.0f / kEdge);
					float pos = tg_clamp(vstart + ft * vrate, 0.0f, hi);
					unsigned ia = (unsigned)pos;
					unsigned wa = sb[ia];
					int il, ir;
					if (vrate == 0.5f)
					{
						// Half speed: between stored frames, so interpolate
						int q = (int)((pos - (float)ia) * 16384.0f);
						unsigned wb = sb[ia + 1u];
						il = TG_MAC_L(TG_MAC_L(0, wa, 16384 - q), wb, q);
						ir = TG_MAC_R(TG_MAC_R(0, wa, 16384 - q), wb, q);
					}
					else
					{
						// Whole frames (forward or back from a whole start): just read
						il = (int)(short)(wa & 0xFFFFu) * 16384;
						ir = (int)(short)(wa >> 16) * 16384;
					}
					float k = edge * kv * fade;
					ql[t] += (float)il * k;
					qr[t] += (float)ir * k;
					ft += 1.0f;
					if (len <= ft)
					{
						// The next repeat, and Error's dice
						ft = 0.0f;
						v->gain *= rep_keep;
						vrate = 1.0f;
						vstart = 0.0f;
						v->mute = 1.0f;
						unsigned full = (glen < v->recorded - 1u) ? glen : v->recorded - 1u;	// Size, but no more than it holds
						unsigned l2 = full;
						if (0.0f < err)
						{
							float d = rnd01(&seed);
							if (d < 0.25f * err)
							{
								vrate = -1.0f;					// Backwards
								vstart = (float)full - 1.0f;
							}
							else if (d < 0.45f * err)
								vrate = 0.5f;					// Half speed (an octave down)
							else if (d < 0.65f * err)
								l2 = full >> 1;					// Cut short
							else if (d < 0.8f * err)
								vstart = (float)(unsigned)(rnd01(&seed) * 0.5f * (float)full);	// From somewhere else (a whole frame)
							else if (d < 0.9f * err)
								v->mute = 0.0f;					// Skipped
						}
						len = (float)l2;
						if (vi == 0u  &&  v->gain < 1e-3f)
						{
							v->on = 0;
							break;
						}
						kv = v->gain * v->mute * (1.0f / 16384.0f);
					}
				}
				v->t = ft;
				v->len = (unsigned)len;
				v->rate = vrate;
				v->start = vstart;
				v->fade = fade;
			}
		}

		// Pass 5: wet (the pad and the repeats), Texture, out with the frames
		// between ticks interpolated
		float tn_l = st->tone[0], tn_r = st->tone[1];
		float tc = toned ? tone_c : 1.0f;			// (1: the filter passes straight through)
		for (unsigned t = 0; t < nt; t++)
		{
			tn_l += (pl[t] - tn_l) * tc;				// Tone, on the pad
			tn_r += (pr[t] - tn_r) * tc;
			float yl = tn_l * frz_s, yr = tn_r * frz_s;
			if (glitching)
			{
				yl += ql[t] * glt_s;
				yr += qr[t] * glt_s;
			}
			if (0.0f < qs)
			{
				yl = (float)tg_round_int(yl * qs) * qi;
				yr = (float)tg_round_int(yr * qs) * qi;
			}
			else if (1.0f < drv)
			{
				yl = tg_sat(yl * drv) * drv_n;
				yr = tg_sat(yr * drv) * drv_n;
			}
			pl[t] = tg_safe(yl);					// The pad and the repeats together can pass full scale
			pr[t] = tg_safe(yr);
			peak = fmaxf(peak, fabsf(yl) + fabsf(yr));
		}
		st->tone[0] = tg_flush(tn_l);
		st->tone[1] = tg_flush(tn_r);
		float* out_l = blk->out_l + i0;
		float* out_r = blk->out_r + i0;
		unsigned t = 0;
		j = 0;
#define OUT(j, wl, wr) \
		{ \
			float il = in_l[j], ir = in_r[j]; \
			out_l[j] = il + ((wl) - il) * mix; \
			out_r[j] = ir + ((wr) - ir) * mix; \
			mix += mix_step; \
		}
		if (ph0  &&  0u < n)						// This chunk starts on a tick
		{
			prev_l = cur_l;
			prev_r = cur_r;
			cur_l = pl[0];
			cur_r = pr[0];
			t = 1;
			OUT(0, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
			j = 1;
		}
		for (; j + 1u < n; j += 2u)
		{
			OUT(j, cur_l, cur_r)
			prev_l = cur_l;
			prev_r = cur_r;
			cur_l = pl[t];
			cur_r = pr[t];
			t++;
			OUT(j + 1u, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
		}
		if (j < n)
			OUT(j, cur_l, cur_r)
#undef OUT
	}

	st->acc_l = acc_l;
	st->acc_r = acc_r;
	st->prev[0] = prev_l;
	st->prev[1] = prev_r;
	st->cur[0] = cur_l;
	st->cur[1] = cur_r;
	st->ph = ph;
	st->seed = seed;
	st->peak = peak;
	st->fast = tg_flush(st->fast);
	st->slow = tg_flush(st->slow);
	if (1000000u < st->since)
		st->since = 1000000u;
	tg_ramp_end(&st->mix, p[kMix]);
}

const mp_fx_desc mp_bloomfield_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.bloomfield", "Bloom Field", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFreeze, kGlitch,
	sizeof(bloomfield_state), kWords * sizeof(unsigned),
	bloomfield_init, bloomfield_reset, bloomfield_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_bloomfield_desc);
