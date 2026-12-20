//
//  needledrop.c
//  Needle Drop: a record player. Crackle and pops, surface hiss, motor
//  rumble, the slow pitch wander of a record that isn't quite centered,
//  and the narrowing tone of a well-played disc.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Signal path: a short delay whose length wanders (Wow: once per turn of
//  the record, 0.56 Hz at 33, 0.75 at 45, 1.3 at 78, with a little faster
//  flutter on top) -> Wear (a two-pole low-pass closing from 18 kHz toward
//  3 kHz, and a soft saturator on the mid, both deeper as Wear goes up) -> Width (the
//  lows below 150 Hz are always mono, as they're cut on a record; Width
//  sets the stereo above) -> plus the surface: Crackle, Hiss and Rumble.
//
//  Crackle: pops land at random times, Density setting how many (about one
//  a second up to sixty). Each is a sharp step that dies away within a
//  millisecond, through a high-pass so it ticks rather than thumps; most
//  are small, a few are big, and each is panned a little differently.
//  Hiss is white noise, different on each side; Rumble is noise
//  low-passed below 40 Hz, the same on both (a turntable's motor and
//  bearing). Speed also sets the character: 78 is narrower and noisier.
//
//  The surface noise is part of the sound, so while any of it is up the
//  effect never sleeps; with it all at zero and no input, it does.
//
//  1.3: Jump, a button, makes the needle jump back a groove the moment you
//  press it, and play the last turn once more. Skip's memory now always
//  records, so Jump has a turn to go back to.
//

#include "../tg_dsp.h"

#define kLineFrames		2048u		// 42 ms of stereo, interleaved 16-bit
#define kSub			16u			// Frames between Wow updates
#define kSkipShorts		22000u		// Skip's memory: one turn at 33 (1.8 s) of mono at 12 kHz

enum { kWear, kCrackle, kDensity, kHiss, kRumble, kWow, kSpeed, kSkip, kWidth, kMix, kJump, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "wear",   "Wear",    0.0f, 1.0f, 0.3f, mp_unit_percent, mp_curve_linear },
	{ "crack",  "Crackle", 0.0f, 1.0f, 0.4f, mp_unit_percent, mp_curve_linear },
	{ "dens",   "Density", 0.0f, 1.0f, 0.4f, mp_unit_percent, mp_curve_linear },
	{ "hiss",   "Hiss",    0.0f, 1.0f, 0.2f, mp_unit_percent, mp_curve_linear },
	{ "rumble", "Rumble",  0.0f, 1.0f, 0.15f, mp_unit_percent, mp_curve_linear },
	{ "wow",    "Wow",     0.0f, 1.0f, 0.2f, mp_unit_percent, mp_curve_linear },
	{ "speed",  "Speed",   0.0f, 2.0f, 0.0f, mp_unit_choice,  mp_curve_linear },
	{ "skip",   "Skip",    0.0f, 1.0f, 0.0f, mp_unit_percent, mp_curve_linear },	// 0 = off
	{ "width",  "Width",   0.0f, 1.0f, 0.8f, mp_unit_percent, mp_curve_linear },
	{ "mix",    "Mix",     0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	TG_BUTTON("jump", "Jump"),		// Press: the needle jumps back a groove now
};


static const char* const k_speed_names[] = { "33", "45", "78" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, k_speed_names, 0, 0, 0, 0 };

// Per speed: turns per second (the wow rate), the top end's ceiling, and
// how much more surface noise
static const float k_turns[3] = { 0.5556f, 0.75f, 1.3f };
static const float k_ceiling[3] = { 1.0f, 1.0f, 0.55f };
static const float k_surface[3] = { 1.0f, 1.0f, 1.8f };

typedef struct
{
	short*		ring;			// Interleaved stereo
	short*		skip;			// Skip's memory (mono, a quarter of the rate)
	unsigned	sk_w, sk_filled, sk_n;	// Its write index, how much is in it, frames toward the next
	float		sk_acc;
	unsigned	jump_was;		// Jump, last block
	unsigned	sk_on, sk_reps, sk_left, sk_len;	// A skip: on, repeats to go, frames left in this one, the turn
	float		sk_r, sk_start;	// Where it reads, and where each repeat starts
	float		sample_rate;
	unsigned	pos, filled;
	float		turn, flutter;	// Wow and flutter phases, 0..1
	float		delay;			// The wandering delay now, frames
	float		lp1[2], lp2[2];	// Wear's two-pole low-pass
	float		side_hp;		// The side's high-pass (mono lows)
	float		rum1, rum2;		// Rumble's low-passes
	float		pop, pop_l, pop_r;	// The pop now, and its pan
	float		pop_decay;
	float		pop_hp[2];
	unsigned	pop_left;		// Frames the current pop still sounds
	float		to_pop;			// Frames until the next one
	float		rum_now, nr;	// Rumble now (made every 16 frames); the last noise
	unsigned	seed;
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
} needledrop_state;


static void needledrop_reset(void* state)
{
	needledrop_state* st = (needledrop_state*)state;
	short* ring = st->ring;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->ring = ring;
	st->skip = ring + 2u * kLineFrames;
	st->sample_rate = sr;
	st->hold = hold;
	st->seed = 0x9E3779B9u;
	st->delay = 2.0f;
	st->pop_l = st->pop_r = 1.0f;
}

static void needledrop_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Needle Drop 1.2.0");
	needledrop_state* st = (needledrop_state*)state;
	st->ring = (short*)info->buffer;
	st->skip = st->ring + 2u * kLineFrames;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.05f, info->sample_rate);
	needledrop_reset(state);
}

static inline float rnd01(unsigned* seed)
{
	return 0.5f + 0.5f * tg_noise(seed);
}

static void needledrop_process(void* state, const mp_fx_block* blk)
{
	needledrop_state* st = (needledrop_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;

	// Asleep: no surface noise to make, no input, nothing left in the line
	unsigned surface = (0.0f < p[kCrackle]  ||  0.0f < p[kHiss]  ||  0.0f < p[kRumble]);
	if (!surface  &&  tg_idle(&st->quiet, st->hold, fabsf(st->lp2[0]) + fabsf(st->lp2[1]) + fabsf(st->pop), blk))
	{
		memcpy(out_l, in_l, frames * sizeof(float));
		memcpy(out_r, in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		st->filled = 0;
		return;
	}

	unsigned speed = tg_choice(p[kSpeed]);
	if (2u < speed)
		speed = 2u;

	// Wear: the low-pass (18 kHz down to 4 kHz, lower still at 78) and a
	// saturator, unity for quiet signals
	float wear = p[kWear];
	float lp_hz = 18000.0f * tg_exp2(-2.58f * wear) * k_ceiling[speed];		// 18 kHz .. 3 kHz
	float lp_coef = tg_onepole_coef(lp_hz * 1.25f, sr);		// Two poles, each a bit above, meet near lp_hz
	unsigned saturate = (0.0f < wear);
	float drive = 1.0f + 1.5f * wear, inv_drive = 1.0f / drive;

	// Width: the side, high-passed at 150 Hz, times Width
	float side_coef = tg_onepole_coef(150.0f, sr);
	float width = p[kWidth];

	// The surface
	float noise_gain = k_surface[speed];
	float hiss = 0.018f * p[kHiss] * p[kHiss] * noise_gain;		// Up to about -40 dB RMS
	float rumble = 0.13f * p[kRumble] * noise_gain;
	float rum_coef16 = tg_onepole_coef(25.0f, sr / (float)kSub) * 4.0f;	// (x4: the noise is sampled sparsely, so it's quieter)
	rum_coef16 = fminf(rum_coef16, 0.9f);
	float crackle = 0.35f * p[kCrackle] * noise_gain;
	float density = p[kDensity];
	float pop_gap = sr / (1.0f + 59.0f * density * density);		// Mean frames between pops
	float pop_hp_coef = tg_onepole_coef(1200.0f, sr);

	// Mix, ramped
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;
	float mix = st->mix.value, mix_step = st->mix.step;

	// Wow: up to 1.5 ms of swing once a turn, flutter (6.5 Hz) a tenth of
	// that; the delay is worked out every 16 frames and stepped in between
	float swing = p[kWow] * 0.0015f * sr;
	float turn_inc = k_turns[speed] * (float)kSub / sr, flutter_inc = 6.5f * (float)kSub / sr;

	// Skip: the needle jumps back a groove now and then and plays the last
	// turn of the record again, one to three times, with a click at each
	// jump. Skip sets how often: up to every other turn at 100%. The turn is
	// kept as mono at 12 kHz (all an insert's memory allows for 1.8 s), so a
	// skip sounds a little dull and narrow, as a skipping record does.
	unsigned sk_len = (unsigned)(0.25f * sr / k_turns[speed]);
	if (kSkipShorts - 4u < sk_len)
		sk_len = kSkipShorts - 4u;
	unsigned jump = tg_pressed(&st->jump_was, p[kJump]);
	if (!st->sk_on  &&  sk_len <= st->sk_filled  &&  (jump  ||  (0.0f < p[kSkip]
		&&  rnd01(&st->seed) < 0.5f * p[kSkip] * k_turns[speed] * (float)frames / sr)))
	{
		st->sk_on = 1u;
		st->sk_reps = jump ? 1u : 1u + (st->seed >> 30) % 3u;		// Jump plays the turn once more
		st->sk_len = sk_len;
		st->sk_start = st->sk_r = (float)((st->sk_w + kSkipShorts - sk_len) % kSkipShorts);
		st->sk_left = 4u * sk_len;
		st->pop = 0.5f;
		st->pop_l = st->pop_r = 1.0f;
		st->pop_decay = 0.92f;
		st->pop_left = 64u;
	}
	// While skipping, this block's playback is worked out first; it may end
	// partway (sk_frames), and the live sound takes over from there
	short* const skip = st->skip;
	float skv[256];
	unsigned sk_frames = 0;
	if (st->sk_on)
	{
		const float s16k = 1.0f / 32767.0f;
		unsigned lim = (frames < 256u) ? frames : 256u;
		// The read point moves a quarter of a stored sample a frame, so each
		// stored sample is read once and stepped across its four frames
		float r = st->sk_r;
		unsigned ri = (unsigned)r;
		unsigned q = (unsigned)((r - (float)ri) * 4.0f + 0.5f) & 3u;		// Where in the four
		while (sk_frames < lim)
		{
			unsigned r1 = (ri + 1u < kSkipShorts) ? ri + 1u : 0u;
			float a = (float)skip[ri] * s16k, dv = ((float)skip[r1] * s16k - a) * 0.25f;
			float v = a + dv * (float)q;
			unsigned stop = 0;
			for (; q < 4u  &&  sk_frames < lim; q++)
			{
				skv[sk_frames++] = v;
				v += dv;
				if (--st->sk_left == 0u)
				{
					if (--st->sk_reps)
					{
						ri = (unsigned)st->sk_start;	// Back a groove, again (the click lands at this block's start)
						q = 0u;
						st->sk_left = 4u * st->sk_len;
						st->pop = 0.5f;
						st->pop_l = st->pop_r = 1.0f;
						st->pop_decay = 0.92f;
						st->pop_left = 64u;
						stop = 2u;
					}
					else
						stop = 1u;
					break;
				}
			}
			if (stop == 1u)
			{
				st->sk_on = 0u;
				break;
			}
			if (stop == 0u  &&  q == 4u)
			{
				q = 0u;
				ri = r1;
			}
		}
		st->sk_r = (float)ri + 0.25f * (float)q;
	}

	// Locals, so they stay in registers
	short* const ring = st->ring;
	// The line starts silent: cleared once when it starts (or wakes), so the
	// loop needn't check what's been written
	if (st->filled == 0u)
	{
		memset(st->ring, 0, 2u * kLineFrames * sizeof(short));
		st->filled = kLineFrames;
	}
	unsigned pos = st->pos;
	float d = st->delay;
	float lp1_l = st->lp1[0], lp1_r = st->lp1[1], lp2_l = st->lp2[0], lp2_r = st->lp2[1];
	float side_hp = st->side_hp;
	float rum1 = st->rum1, rum2 = st->rum2;
	float pop = st->pop, pop_l = st->pop_l, pop_r = st->pop_r, pop_decay = st->pop_decay;
	float ph_l = st->pop_hp[0], ph_r = st->pop_hp[1];
	unsigned seed = st->seed;
	unsigned pop_left = st->pop_left;
	float to_pop = st->to_pop, nr_last = st->nr;
	float rum_now = st->rum_now;
	const float s16 = 1.0f / 32767.0f;

	for (unsigned i0 = 0; i0 < frames; i0 += kSub)
	{
		unsigned n = (frames - i0 < kSub) ? frames - i0 : kSub;
		st->turn = tg_wrap(st->turn + turn_inc * (float)n / (float)kSub);
		st->flutter = tg_wrap(st->flutter + flutter_inc * (float)n / (float)kSub);
		// (Never negative: with Wow past about 30%, the flutter's troughs
		// could take the delay a few frames below zero, a read ahead of the
		// write head)
		float target = fmaxf(2.0f + swing * (1.0f + tg_sin1(st->turn) + 0.1f * tg_sin1(st->flutter)), 0.0f);
		float d_step = (target - d) / (float)n;

		// Rumble lives below 40 Hz: made once per 16 frames (from a fresh
		// noise, through two poles set for that rate) and stepped in between
		float rn = tg_noise(&seed);
		rum1 += (rn - rum1) * rum_coef16;
		rum2 += (rum1 - rum2) * rum_coef16;
		float rum_step = (rumble * rum2 - rum_now) / (float)n;

		for (unsigned i = i0; i < i0 + n; i++)
		{
			float xl = in_l[i], xr = in_r[i];
			short* w = ring + 2u * (pos & (kLineFrames - 1u));
			w[0] = tg_to_short(xl);
			w[1] = tg_to_short(xr);

			// Wow: read the wandering delay (silent until written)
			unsigned di = (unsigned)d;
			float fr = d - (float)di;
			float yl = 0.0f, yr = 0.0f;
			if (i < sk_frames)
				yl = yr = skv[i];					// Skipping: the last turn instead
			else
			{
				const short* a = ring + 2u * ((pos - di) & (kLineFrames - 1u));
				const short* b = ring + 2u * ((pos - di - 1u) & (kLineFrames - 1u));
				float a0 = (float)a[0], a1 = (float)a[1];
				yl = (a0 + ((float)b[0] - a0) * fr) * s16;
				yr = (a1 + ((float)b[1] - a1) * fr) * s16;
			}
			d += d_step;

			// Wear
			lp1_l += (yl - lp1_l) * lp_coef;
			lp1_r += (yr - lp1_r) * lp_coef;
			lp2_l += (lp1_l - lp2_l) * lp_coef;
			lp2_r += (lp1_r - lp2_r) * lp_coef;
			// Width, with mono lows; Wear's saturation on the mid (where a
			// groove's distortion lives)
			float mid = 0.5f * (lp2_l + lp2_r), side = 0.5f * (lp2_l - lp2_r);
			if (saturate)
				mid = tg_sat_soft(mid * drive) * inv_drive;
			side_hp += (side - side_hp) * side_coef;
			side = (side - side_hp) * width;
			yl = mid + side;
			yr = mid - side;

			// The surface. Pops: the gap to the next is drawn when one starts
			// (an exponential spread, as random events have), so a frame only
			// counts down; a pop sounds for 64 frames, then is skipped.
			to_pop -= 1.0f;
			if (to_pop <= 0.0f)
			{
				to_pop += -pop_gap * logf(fmaxf(rnd01(&seed), 1e-6f));
				if (0.0f < crackle)
				{
					float size = rnd01(&seed);
					pop = crackle * size * size * ((tg_noise(&seed) < 0.0f) ? -1.0f : 1.0f);
					float pan = 0.3f * tg_noise(&seed);
					pop_l = 1.0f - pan;
					pop_r = 1.0f + pan;
					pop_decay = 0.85f + 0.12f * rnd01(&seed);	// Gone within 0.1 .. 1 ms
					pop_left = 64u;
				}
			}
			if (pop_left)
			{
				float cl = pop * pop_l, cr = pop * pop_r;
				pop *= pop_decay;
				ph_l += (cl - ph_l) * pop_hp_coef;
				ph_r += (cr - ph_r) * pop_hp_coef;
				yl += cl - ph_l;
				yr += cr - ph_r;
				if (--pop_left == 0u)
					pop = ph_l = ph_r = 0.0f;
			}
			// Hiss: one white noise a frame; the right gets the left's last
			// (white noise a frame apart is unrelated)
			float nl = tg_noise(&seed), nr = nr_last;
			nr_last = nl;
			yl += hiss * nl + rum_now;
			yr += hiss * nr + rum_now;
			rum_now += rum_step;

			out_l[i] = tg_safe(xl + (yl - xl) * mix);
			out_r[i] = tg_safe(xr + (yr - xr) * mix);
			mix += mix_step;
			pos++;
		}
	}

	tg_ramp_end(&st->mix, p[kMix]);

	// Skip's memory: the live sound, every fourth frame (the average of two
	// of the four, both sides: it records all the time now, and this halves
	// what that costs), unless a skip is playing it back. Always, so Jump has
	// a turn to go back to.
	if (!st->sk_on)
	{
		unsigned w = st->sk_w, nk = st->sk_n;
		float acc = st->sk_acc;
		unsigned i = sk_frames;
		for (; i < frames  &&  nk != 0u; i++)		// Finish a group of four left from the last block
		{
			if (nk == 2u)
				acc += in_l[i] + in_r[i];
			if (++nk == 4u)
			{
				skip[w] = tg_to_short(acc * 0.25f);
				w = (w + 1u < kSkipShorts) ? w + 1u : 0u;
				acc = 0.0f;
				nk = 0u;
			}
		}
		unsigned written = (frames - i) / 4u, left = written;
		while (left)								// Then whole groups, up to the memory's end and around
		{
			unsigned run = (left < kSkipShorts - w) ? left : kSkipShorts - w;
			short* to = skip + w;
			for (unsigned g = 0; g < run; g++, i += 4u)
			{
				float a = (in_l[i] + in_r[i]) + (in_l[i + 2u] + in_r[i + 2u]);
				to[g] = tg_to_short(a * 0.25f);
			}
			w = (w + run < kSkipShorts) ? w + run : 0u;
			left -= run;
		}
		for (; i < frames; i++)					// And the start of the next
		{
			if (nk == 0u  ||  nk == 2u)
				acc += in_l[i] + in_r[i];
			nk++;
		}
		st->sk_filled = (st->sk_filled + written + 1u < kSkipShorts) ? st->sk_filled + written + 1u : kSkipShorts;
		st->sk_w = w;
		st->sk_n = nk;
		st->sk_acc = acc;
	}
	else if (!st->sk_on)
		st->sk_filled = 0u;							// Off: nothing kept, so turning it on starts fresh
	st->pos = pos;
	st->delay = d;
	st->lp1[0] = tg_flush(lp1_l);
	st->lp1[1] = tg_flush(lp1_r);
	st->lp2[0] = tg_flush(lp2_l);
	st->lp2[1] = tg_flush(lp2_r);
	st->side_hp = tg_flush(side_hp);
	st->rum1 = tg_flush(rum1);
	st->rum2 = tg_flush(rum2);
	st->pop = tg_flush(pop);
	st->pop_l = pop_l;
	st->pop_r = pop_r;
	st->pop_decay = pop_decay;
	st->pop_hp[0] = tg_flush(ph_l);
	st->pop_hp[1] = tg_flush(ph_r);
	st->seed = seed;
	st->pop_left = pop_left;
	st->to_pop = to_pop;
	st->nr = nr_last;
	st->rum_now = rum_now;
}

const mp_fx_desc mp_needledrop_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.needledrop", "Needle Drop", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kWear, kCrackle,
	sizeof(needledrop_state), (2u * kLineFrames + kSkipShorts) * sizeof(short),
	needledrop_init, needledrop_reset, needledrop_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_needledrop_desc);
