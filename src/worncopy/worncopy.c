//
//  worncopy.c
//  Worn Copy: tape, copied until it falls apart. Wow, flutter, saturation,
//  failures, four kinds of machine, and a tape stop.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The sound runs through a short delay line (stored at half rate, stereo
//  interleaved) whose length moves: that's the pitch. Wow is the slow drift
//  (a random wander plus a turn at Speed, 0.55 Hz by default, up to about
//  1.5% over Wow's first half and about two semitones at the top), Flutter the fast
//  one (9 and 13 Hz plus a little jitter, with a matching shiver in level).
//  Width lets the right channel drift on its own. Speed and the deep end of
//  Wow came from Tape Wow, which this replaced.
//
//  Model picks the machine: its band (high- and low-pass), how much it
//  hisses, and how much it wobbles. Gens is how many times the tape was
//  copied, 1 to 10, in between too: each copy loses about a sixth of the top
//  and some bottom, hisses more and wobbles a bit more, and its saturation
//  piles up. Tone moves the band up or down an octave. Saturate drives the
//  tape (a soft clip, level-compensated).
//
//  Failure: the machine misbehaves, more often and worse as you turn it up.
//  Dropouts (the level dips for 20 to 200 ms), crinkles (a kink in the tape:
//  the pitch dives and comes back) and, past halfway, sputters (a bad
//  contact chattering for a moment).
//
//  Stop: the motor stops and the pitch falls to nothing, in 0.2 s (Quick),
//  0.5 s (Normal) or 1.2 s (Slow); turn it off and it spins back up as
//  fast, then slides back into time. (The stop time used to be its own
//  control; it moved into Stop to keep the plugin at 16 controls.) The dry
//  sound is cut while it's stopped, so it works at any Mix.
//
//  1.3: Brake, a button, stops the tape while it's held (a Normal stop) and
//  spins it up when you let go, so a stop can be played in time.
//
//  The wet path runs at half the sample rate, like the line (the band stops
//  below 12 kHz anyway), and the frames between are interpolated.
//
//  Hiss is part of the tape, so it's in the wet sound (Mix takes it away).
//  With no input, no hiss and nothing left in the line, it sleeps.
//

#include "../tg_dsp.h"

#define kLineFrames	16384u		// Half-rate stereo frames: 0.68 s at 48 kHz, 64 KB

enum { kWow, kFailure, kSpeed, kFlutter, kSaturate, kModel, kGens, kStop, kHiss, kTone, kMix, kWidth, kBrake, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "wow",   "Wow",      0.0f,   1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	{ "fail",  "Failure",  0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "speed", "Speed",    0.2f,   9.0f,    0.55f,  mp_unit_hz,      mp_curve_exp },	// Wow's rate
	{ "flut",  "Flutter",  0.0f,   1.0f,    0.2f,   mp_unit_percent, mp_curve_linear },
	{ "sat",   "Saturate", 0.0f,   1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	{ "model", "Model",    0.0f,   3.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "gens",  "Gens",     1.0f,   10.0f,   1.0f,   mp_unit_none,    mp_curve_linear },
	{ "stop",  "Stop",     0.0f,   3.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "hiss",  "Hiss",     0.0f,   1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	{ "tone",  "Tone",     -1.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "mix",   "Mix",      0.0f,   1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
	{ "width", "Width",    0.0f,   1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	TG_BUTTON("brake", "Brake"),		// Held: the tape stops (a Normal stop); let go and it spins up
};

static const char* const k_model_names[] = { "Cassette", "VHS", "Reel", "Microcass" };
// Stop: Off, or on with how long the motor takes to stop (and spin back up)
static const char* const k_stop_names[] = { "Off", "Quick", "Normal", "Slow" };
static const float k_stop_s[4] = { 0.5f, 0.2f, 0.5f, 1.2f };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, k_model_names, 0, k_stop_names, 0, 0, 0, 0, 0 };

// The machines: band edges, hiss, wow and flutter scale, drive scale
typedef struct { float lp, hp, hiss, wow, flutter, drive; } model;
static const model k_models[4] =
{
	{ 9000.0f,  40.0f, 1.0f, 1.0f, 1.0f, 1.0f },		// Cassette
	{ 6500.0f,  60.0f, 0.8f, 0.6f, 0.7f, 0.8f },		// VHS (the linear track)
	{ 11000.0f, 25.0f, 0.4f, 0.5f, 0.5f, 1.3f },		// Reel (its top stops at the half-rate line's 12 kHz)
	{ 4200.0f, 180.0f, 1.6f, 1.6f, 2.2f, 1.2f },		// Microcassette
};

typedef struct
{
	tg_hstereo	line;
	float		sample_rate;
	unsigned	seed;
	float		wphase, fphase[2];	// Wow's sine; flutter's two sines
	float		drift[2], target[2];	// Wow's random wander, -1..1, per channel
	float		drift_left;
	float		jit, jit_target;	// Flutter's jitter
	float		kink;				// Failure: a crinkle's pitch kink (frames of delay), dying away
	float		d[2];				// Each channel's delay now (frames)
	float		hp[2], lp1[2], lp2[2];
	float		nhp, nlp;			// The hiss's band
	float		fail_g, fail_target;	// Failure's gain now, and where it's heading
	float		drop_left;			// Frames left in a dropout
	float		sputter_left;		// ... in a sputter
	float		speed;				// Stop: the motor's speed, 0..1
	float		stop_s;				// Stop: how long the last stop took (seconds), for the spin-up
	float		lag;				// ... how far behind it fell (frames)
	float		xf;					// ... the slide back into time, 1 -> 0
	float		dry;				// The dry level (cut while stopped)
	float		prev[2], cur[2];	// The wet path's last two values
	unsigned	ph;					// 1 on the frame between
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
} worncopy_state;


static void worncopy_reset(void* state)
{
	worncopy_state* st = (worncopy_state*)state;
	short* data = st->line.data;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	tg_hs_init(&st->line, data, kLineFrames);
	st->sample_rate = sr;
	st->hold = hold;
	st->seed = 0x5EEDF00Du;
	st->fphase[1] = 0.37f;
	st->fail_g = st->fail_target = 1.0f;
	st->speed = st->dry = 1.0f;
	st->stop_s = 0.5f;
	st->d[0] = st->d[1] = 0.004f * sr;
}

static void worncopy_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Worn Copy 1.2.0");
	worncopy_state* st = (worncopy_state*)state;
	tg_hs_init(&st->line, (short*)info->buffer, kLineFrames);
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.7f, info->sample_rate);
	worncopy_reset(state);
}

static inline float rnd01(unsigned* seed)
{
	return 0.5f * (tg_noise(seed) + 1.0f);
}

// One channel, d full-rate frames ago (d >= 4): both stored pairs come in with
// one 32-bit load each. Read before this frame's write.
static inline float hs_tap(const tg_hstereo* h, float d, unsigned ch)
{
	float dh = 0.5f * (d - 1.5f) - (h->odd ? 0.5f : 0.0f);
	unsigned i = (unsigned)dh;
	float frac = dh - (float)i;
	if (h->filled <= i + 1u)
		return 0.0f;
	const unsigned* w = (const unsigned*)h->data;
	unsigned newest = h->pos - 1u;
	unsigned a = w[(newest - i) & h->mask], b = w[(newest - i - 1u) & h->mask];
	float fa = (float)(short)(ch ? (a >> 16) : (a & 0xFFFFu));
	float fb = (float)(short)(ch ? (b >> 16) : (b & 0xFFFFu));
	return (fa + (fb - fa) * frac) * (1.0f / 32767.0f);
}

static void worncopy_process(void* state, const mp_fx_block* blk)
{
	worncopy_state* st = (worncopy_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;
	unsigned stop_on = tg_choice(p[kStop]);
	if (3u < stop_on)
		stop_on = 3u;
	if (tg_on(p[kBrake])  &&  !stop_on)
		stop_on = 2u;			// Brake with Stop off: a Normal stop
	if (stop_on)
		st->stop_s = k_stop_s[stop_on];		// Kept for the spin-up after it's off
	unsigned stopping = stop_on  ||  st->speed < 1.0f  ||  0.0f < st->lag  ||  st->dry < 1.0f;

	// Asleep: no hiss, no input, nothing left in the line, not stopping
	if (p[kHiss] <= 0.0f  &&  !stopping
		&&  tg_idle(&st->quiet, st->hold, fabsf(st->lp2[0]) + fabsf(st->lp2[1]), blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		tg_hs_init(&st->line, st->line.data, kLineFrames);
		return;
	}

	// The machine, after Gens copies
	unsigned mi = tg_choice(p[kModel]);
	if (3u < mi)
		mi = 3u;
	const model* m = &k_models[mi];
	float g1 = tg_clamp(p[kGens], 1.0f, 10.0f) - 1.0f;		// Copies after the first
	float gs = sqrtf(1.0f + g1);
	float tone = tg_pow2(p[kTone]);
	float lp_hz = fminf(m->lp * tone * tg_pow2(-0.26f * g1), 0.22f * sr);	// A sixth of the top per copy
	float hp_hz = m->hp * tg_pow2(0.12f * g1) / fmaxf(tone, 0.5f);
	float hr = 0.5f * sr;									// The wet path's rate
	float hp_c = tg_onepole_coef(hp_hz, hr), lp_c = tg_onepole_coef(lp_hz, hr);
	float hiss = p[kHiss] * m->hiss * gs * 0.02f;
	float nhp_c = tg_onepole_coef(400.0f, hr), nlp_c = tg_onepole_coef(fminf(lp_hz * 1.5f, 0.22f * sr), hr);
	float sat = p[kSaturate] * m->drive * (1.0f + 0.15f * g1);
	float drive = 1.0f + 4.0f * sat;
	float drive_norm = tg_pow2(-0.8f * tg_log2(drive));		// drive^-0.8: quiet parts gain a little, loud ones squash
	unsigned driven = (0.0f < sat);

	// Wow: its pitch swing is 1.5% per 100% over the first half, then climbs
	// to 22% at the top (the steady turn carries half of it: about two
	// semitones on a cassette): from a worn cassette to a seasick warble. The swing that gives that depth shrinks as Speed
	// rises (a delay moving faster bends the pitch more), so Wow stays the
	// depth whatever the rate. Flutter up to 0.05 ms at 9-13 Hz is about
	// 0.3%, with up to 1 dB of level shiver.
	float wk = p[kWow], wo = fmaxf(wk - 0.5f, 0.0f);
	float wow_depth = m->wow * gs * (0.015f * wk + 0.84f * wo * wo);
	float wow_rate = tg_clamp(p[kSpeed], 0.2f, 9.0f);
	float wow = fminf(wow_depth / (TG_TWO_PI * wow_rate), 0.12f) * sr;		// At most 120 ms of swing, so a stop still has room
	float flut = p[kFlutter] * m->flutter * gs * 0.00005f * sr;
	float shiver = p[kFlutter] * m->flutter * 0.06f;
	float width = p[kWidth];
	float base = 0.004f * sr + wow + 2.0f * flut;			// The center: room to swing both ways

	// Wow's wander: a new random target every 0.3 to 1 s, per channel
	st->drift_left -= (float)frames;
	if (st->drift_left <= 0.0f)
	{
		st->target[0] = tg_noise(&st->seed);
		st->target[1] = tg_noise(&st->seed);
		st->drift_left = (0.3f + 0.7f * rnd01(&st->seed)) * sr;
	}
	float drift_c = tg_clamp((float)frames / (0.4f * sr), 0.0f, 1.0f);
	for (unsigned c = 0; c < 2; c++)
	{
		float tgt = (c == 0) ? st->target[0] : st->target[0] + (st->target[1] - st->target[0]) * width;
		st->drift[c] += (tgt - st->drift[c]) * drift_c;
	}
	st->jit_target = tg_noise(&st->seed);

	// Failure: dice once a block
	float fail = p[kFailure];
	float per_block = (float)frames * (1.0f / 128.0f);
	if (0.0f < fail)
	{
		if (st->drop_left <= 0.0f  &&  st->sputter_left <= 0.0f)
		{
			st->fail_target = 1.0f;
			if (rnd01(&st->seed) < 0.004f * fail * per_block)			// Dropouts: about every 0.7 s at full
			{
				st->drop_left = (0.02f + 0.18f * rnd01(&st->seed)) * sr;
				st->fail_target = tg_db_fast(-fail * (6.0f + 24.0f * rnd01(&st->seed)));
			}
			else if (0.5f < fail  &&  rnd01(&st->seed) < 0.002f * (fail - 0.5f) * per_block)
				st->sputter_left = (0.08f + 0.2f * rnd01(&st->seed)) * sr;
		}
		if (rnd01(&st->seed) < 0.003f * fail * per_block)				// Crinkles
			st->kink = tg_clamp(st->kink + tg_noise(&st->seed) * fail * 0.003f * sr, -0.003f * sr, 0.003f * sr);
		if (0.0f < st->sputter_left)
			st->fail_target = (rnd01(&st->seed) < 0.5f) ? 1.0f : 0.15f;	// Chatter, block by block
		st->drop_left -= (float)frames;
		st->sputter_left -= (float)frames;
	}
	else
	{
		st->fail_target = 1.0f;
		st->drop_left = st->sputter_left = 0.0f;
	}

	// Stop: the motor slows to 0 over the chosen time, and spins back up as fast
	float accel2 = 2.0f / (st->stop_s * sr);		// Per wet frame (every other frame)
	float xf_step = 2.0f / (0.02f * sr);
	float max_lag = 2.0f * (float)kLineFrames - 2.0f * base - 0.004f * sr - 64.0f;	// What the line holds behind the wobble and kinks
	if (max_lag < 0.0f)
		max_lag = 0.0f;

	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// Locals, so they stay in registers
	tg_hstereo h = st->line;
	unsigned seed = st->seed;
	float hp_l = st->hp[0], hp_r = st->hp[1], l1_l = st->lp1[0], l1_r = st->lp1[1], l2_l = st->lp2[0], l2_r = st->lp2[1];
	float nhp = st->nhp, nlp = st->nlp;
	float mix = st->mix.value, mix_step = st->mix.step;
	float speed = st->speed, lag = st->lag, xf = st->xf, dry = st->dry;
	float fg = st->fail_g, fg_target = st->fail_target;
	float prev_l = st->prev[0], prev_r = st->prev[1], cur_l = st->cur[0], cur_r = st->cur[1];
	float wet_l = 0.0f, wet_r = 0.0f;
	unsigned ph = st->ph;

	// The wobble is slow: each channel's delay and level are worked out every
	// 16 frames and stepped evenly in between
	for (unsigned i0 = 0; i0 < frames; i0 += 16u)
	{
		unsigned n = (frames - i0 < 16u) ? frames - i0 : 16u;
		float fn = (float)n;
		st->wphase = tg_wrap(st->wphase + wow_rate / sr * fn);
		st->fphase[0] = tg_wrap(st->fphase[0] + 9.1f / sr * fn);
		st->fphase[1] = tg_wrap(st->fphase[1] + 13.3f / sr * fn);
		st->jit += (st->jit_target - st->jit) * 0.2f;
		st->kink *= 0.93f;										// About 60 ms
		float fl = 0.6f * tg_sin1(st->fphase[0]) + 0.3f * tg_sin1(st->fphase[1]) + 0.3f * st->jit;
		float ws = tg_sin1(st->wphase), wc = tg_sin1(tg_wrap(st->wphase + 0.25f));
		float wl = 0.5f * ws + 0.5f * st->drift[0];
		float wr = 0.5f * (ws + (wc - ws) * width) + 0.5f * st->drift[1];
		float flr = fl + (0.6f * tg_sin1(tg_wrap(st->fphase[0] + 0.5f)) - 0.6f * tg_sin1(st->fphase[0])) * width;
		float dl1 = base + wow * wl + flut * fl + st->kink;
		float dr1 = base + wow * wr + flut * flr + st->kink;
		float step_l = (dl1 - st->d[0]) / fn, step_r = (dr1 - st->d[1]) / fn;
		float dl = st->d[0], dr = st->d[1];
		st->d[0] = dl1;
		st->d[1] = dr1;

		fg += (fg_target - fg) * 0.15f;							// About 2 ms
		float lvl = 1.0f + shiver * fl;
		float g = fg * lvl;

		for (unsigned i = i0; i < i0 + n; i++)
		{
			float in_l = blk->in_l[i], in_r = blk->in_r[i];
			dl += step_l;
			dr += step_r;

			// The wet path runs on every other frame (its band stops below
			// 12 kHz anyway); the frame between is the average of its
			// neighbors
			if (!ph)
			{
				float yl, yr;
				if (stopping)
				{
					// The motor: lag grows by what the tape doesn't move
					speed += stop_on ? -accel2 : accel2;
					speed = tg_clamp(speed, 0.0f, 1.0f);
					if (speed <= 0.0f)
						lag = 0.0f;						// Stopped: it'll spin up from now
					else
						lag = fminf(lag + 2.0f * (1.0f - speed), max_lag);
					yl = hs_tap(&h, dl + lag, 0) * speed;
					yr = hs_tap(&h, dr + lag, 1) * speed;
					if (1.0f <= speed  &&  !stop_on  &&  0.0f < lag)
					{
						// Back up to speed: slide back into time over 20 ms
						xf -= xf_step;
						float bl = hs_tap(&h, dl, 0), br = hs_tap(&h, dr, 1);
						float k = fmaxf(xf, 0.0f);
						yl = bl + (yl - bl) * k;
						yr = br + (yr - br) * k;
						if (xf <= 0.0f)
							lag = 0.0f;
					}
					else
						xf = 1.0f;
					// The dry sound: out while stopped, back once in time
					dry += ((stop_on  ||  0.0f < lag  ||  speed < 1.0f) ? -1.0f : 1.0f) * (1.0f / 120.0f);
					dry = tg_clamp(dry, 0.0f, 1.0f);
				}
				else
				{
					yl = hs_tap(&h, dl, 0);
					yr = hs_tap(&h, dr, 1);
				}

				// The band: high-pass, then two low-pass poles
				hp_l += (yl - hp_l) * hp_c;
				hp_r += (yr - hp_r) * hp_c;
				l1_l += ((yl - hp_l) - l1_l) * lp_c;
				l1_r += ((yr - hp_r) - l1_r) * lp_c;
				l2_l += (l1_l - l2_l) * lp_c;
				l2_r += (l1_r - l2_r) * lp_c;

				// Hiss: one band of noise, inverted on the right
				float nz = tg_noise(&seed);
				nhp += (nz - nhp) * nhp_c;
				nlp += ((nz - nhp) - nlp) * nlp_c;
				float hs = nlp * hiss;

				float tl = l2_l, tr = l2_r;
				if (driven)
				{
					tl = tg_sat(tl * drive) * drive_norm;
					tr = tg_sat(tr * drive) * drive_norm;
				}
				prev_l = cur_l;
				prev_r = cur_r;
				cur_l = tl * g + hs;
				cur_r = tr * g - hs;
				wet_l = 0.5f * (prev_l + cur_l);
				wet_r = 0.5f * (prev_r + cur_r);
			}
			else
			{
				wet_l = cur_l;
				wet_r = cur_r;
			}
			ph ^= 1u;
			tg_hs_write(&h, in_l, in_r);

			float dry_l = in_l * dry, dry_r = in_r * dry;
			blk->out_l[i] = dry_l + (wet_l - dry_l) * mix;
			blk->out_r[i] = dry_r + (wet_r - dry_r) * mix;
			mix += mix_step;
		}
		if (stopping  &&  !stop_on  &&  1.0f <= speed  &&  lag <= 0.0f  &&  1.0f <= dry)
			stopping = 0;
	}

	st->line = h;
	st->seed = seed;
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
	st->lp1[0] = tg_flush(l1_l);
	st->lp1[1] = tg_flush(l1_r);
	st->lp2[0] = tg_flush(l2_l);
	st->lp2[1] = tg_flush(l2_r);
	st->nhp = tg_flush(nhp);
	st->nlp = tg_flush(nlp);
	st->speed = speed;
	st->lag = lag;
	st->xf = xf;
	st->dry = dry;
	st->prev[0] = prev_l;
	st->prev[1] = prev_r;
	st->cur[0] = cur_l;
	st->cur[1] = cur_r;
	st->ph = ph;
	st->fail_g = fg;
	st->kink = tg_flush(st->kink);
	tg_ramp_end(&st->mix, p[kMix]);
}

const mp_fx_desc mp_worncopy_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.worncopy", "Worn Copy", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kWow, kFailure,
	sizeof(worncopy_state), 2u * kLineFrames * sizeof(short),
	worncopy_init, worncopy_reset, worncopy_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_worncopy_desc);
