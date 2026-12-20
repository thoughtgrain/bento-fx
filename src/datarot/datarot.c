//
//  datarot.c
//  Data Rot: the sound of audio squeezed too hard: a bad MP3, a video call
//  breaking up. Sparkling, watery artifacts, dropouts and stuck repeats.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  How a codec loses sound: it cuts the audio into short frames, splits each
//  into frequency bands, and spends its few bits on the loudest bands. Quiet
//  bands next to loud ones get dropped, and which ones survive changes from
//  frame to frame. That flicker is the "sparkle" of low-bitrate audio.
//
//  This does the same with eight bands (120 Hz to 9 kHz, band-pass filters):
//  every frame (Speed, 3 to 60 ms) each band's level is measured, and bands
//  much quieter than the loudest are dropped (Loss sets how much quieter, so
//  more Loss drops more). Survivors flicker a little too. Bandwidth cuts the
//  top bands, as a low bitrate does. Weight tilts which bands it keeps: Dark
//  favors the lows, Bright the highs. The bands change gain at each frame's
//  edge over 2.7 ms, which is where the chirpy edges come from.
//
//  The signal is the input plus each band times (its gain - 1), so with
//  every band kept it's the input untouched. Inverse plays only what was
//  taken away: the ghost of the sound.
//
//  Packets: Loss drops whole frames (a bad connection), Repeat replays the
//  last frame instead (a skipping CD); Pkt Amt is how often.
//
//  It runs at 24 kHz (the frames between are interpolated): codec audio
//  stops well below 12 kHz anyway.
//
//  1.3: Inverse is a latching button. Dropout, held, drops every packet, so
//  the signal stutters out until you let go.
//

#include "../tg_dsp.h"

#define kBands		8
#define kTicks		1440u			// The longest frame (60 ms) in 24 kHz ticks
#define kBufShorts	(2u * 2u * kTicks)	// Two frames (this and the last), stereo

enum { kLoss, kPktAmt, kSpeed, kBandwidth, kWeight, kPackets, kInverse, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kDropout, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "loss",  "Loss",    0.0f, 1.0f,  0.55f, mp_unit_percent, mp_curve_linear },
	{ "pamt",  "Pkt Amt", 0.0f, 1.0f,  0.15f, mp_unit_percent, mp_curve_linear },
	{ "speed", "Speed",   3.0f, 60.0f, 20.0f, mp_unit_ms,      mp_curve_exp },	// Frame length
	{ "bw",    "Bandwdth", 2.0f, 8.0f, 7.0f,  mp_unit_int,     mp_curve_linear },	// Bands kept
	{ "weight", "Weight", 0.0f, 2.0f,  1.0f,  mp_unit_choice,  mp_curve_linear },
	{ "pkts",  "Packets", 0.0f, 2.0f,  1.0f,  mp_unit_choice,  mp_curve_linear },
	TG_TOGGLE("inv", "Inverse", 0.0f),
	{ "mix",   "Mix",     0.0f, 1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(5),
	TG_BUTTON("dropout", "Dropout"),	// Held: packets drop out, all of them
};

// The mod LFO's destinations (Dest 1, 2, ...)
static const unsigned char k_mod_to[] = { kLoss, kSpeed, kBandwidth, kPktAmt, kMix };
static const char* const k_mod_names[] = { "Off", "Loss", "Speed", "Bandwdth", "Pkt Amt", "Mix" };
static const char* const k_weight_names[] = { "Dark", "Neutral", "Bright" };
static const char* const k_packet_names[] = { "Clean", "Loss", "Repeat" };
static const char* const* const k_choices[kParamCount] =
	{ 0, 0, 0, 0, k_weight_names, k_packet_names, 0, 0, TG_MOD_CHOICES(k_mod_names), 0 };

static const float k_centers[kBands] = { 120.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 3500.0f, 6000.0f, 9000.0f };

typedef struct
{
	short*		buf;
	float		sample_rate;
	float		g1[kBands];		// Band-pass coefficients (tan), for the 24 kHz ticks
	float		s1[kBands], s2[kBands];	// Their states (the bands run on the middle)
	float		gain[kBands];	// Each band's gain now
	float		energy[kBands];	// ... and its level this frame
	unsigned	frame_ticks;	// Ticks into this frame
	unsigned	frame_len;		// This frame's length in ticks
	unsigned	half;			// Which half of the buffer records this frame
	unsigned	old_len;		// Ticks recorded in the other half (the last frame)
	float		side_g;			// The sides' gain now: the bands' average
	unsigned	packet;			// This frame: 0 plays, 1 drops, 2 repeats
	float		pgain;			// The packet's output gain (fades in and out)
	float		acc_l, acc_r;	// The input pair being averaged
	unsigned	ph;				// 1 on the second frame of a pair
	float		prev[2], cur[2];	// The last two 24 kHz outputs
	unsigned	seed;
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} datarot_state;


static void datarot_reset(void* state)
{
	datarot_state* st = (datarot_state*)state;
	short* buf = st->buf;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->buf = buf;
	st->sample_rate = sr;
	st->hold = hold;
	st->seed = 0xC0DEC5u;
	st->pgain = 1.0f;
	st->side_g = 1.0f;
	for (unsigned b = 0; b < kBands; b++)
	{
		st->g1[b] = tanf(3.14159265f * k_centers[b] / (0.5f * sr));
		st->gain[b] = 1.0f;
	}
	st->frame_len = 480u;
}

static void datarot_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Data Rot 1.2.0");
	datarot_state* st = (datarot_state*)state;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.15f, info->sample_rate);
	datarot_reset(state);
}

static inline float rnd01(unsigned* seed)
{
	return 0.5f * (tg_noise(seed) + 1.0f);
}

// A new frame: which bands survive, and what the packet does
static void new_frame(datarot_state* st, const float* p, float hr)
{
	float loss = tg_clamp(p[kLoss], 0.0f, 1.0f);
	unsigned kept = (unsigned)tg_clamp(p[kBandwidth] + 0.5f, 2.0f, 8.0f);
	unsigned weight = tg_choice(p[kWeight]);
	float emax = 1e-9f;
	for (unsigned b = 0; b < kBands; b++)
		emax = fmaxf(emax, st->energy[b]);
	// A band survives if it's within this much of the loudest: 48 dB with no
	// Loss (almost everything stays), down to 6 dB at full (only the loudest)
	float thr = tg_db(-48.0f + 42.0f * loss);
	for (unsigned b = 0; b < kBands; b++)
	{
		// Weight: Dark lifts the lows' level as judged (and lowers the
		// highs'), Bright the other way, by up to 12 dB across the bands
		float tilt = (weight == 1u) ? 1.0f : tg_db(((weight == 0u) ? -1.0f : 1.0f) * (12.0f / 7.0f) * ((float)b - 3.5f));
		float e = st->energy[b] * tilt;
		float g;
		if (kept <= b)
			g = 0.0f;					// Above the bandwidth
		else if (e < thr * emax  ||  e < 1e-5f * (float)st->frame_len)
			g = 0.0f;					// Masked: too quiet next to the loudest
		else
			g = 1.0f - 0.5f * loss * rnd01(&st->seed);		// Kept, with a flicker
		st->energy[b] = g;				// (Reused below as the new target)
	}
	// Packets
	unsigned mode = tg_choice(p[kPackets]);
	st->packet = 0;
	if (mode != 0u  &&  rnd01(&st->seed) < 0.6f * p[kPktAmt])
		st->packet = (mode == 1u) ? 1u : 2u;
	// The frame's length (Speed), and the buffer half it records into
	st->frame_len = (unsigned)tg_clamp(p[kSpeed] * 0.001f * hr, 32.0f, (float)kTicks);
	st->old_len = st->frame_ticks;
	st->frame_ticks = 0;
	st->half ^= 1u;
}

// Up to 128 frames (64 ticks) at a time
static void datarot_chunk(datarot_state* st, const float* p, const mp_fx_block* blk)
{
	unsigned frames = blk->frames;
	float hr = 0.5f * st->sample_rate;

	// A new frame when this one's done (checked once a block: frame edges
	// land on 2.7 ms boundaries, which is close enough)
	float targets[kBands];
	unsigned changed = 0;
	if (st->frame_len <= st->frame_ticks)
	{
		new_frame(st, p, hr);
		changed = 1;
	}
	for (unsigned b = 0; b < kBands; b++)
		targets[b] = changed ? st->energy[b] : st->gain[b];
	if (changed)
		for (unsigned b = 0; b < kBands; b++)
			st->energy[b] = 0.0f;			// Start measuring the new frame
	float ptarget = (st->packet == 1u) ? 0.0f : 1.0f;
	unsigned inverse = tg_choice(p[kInverse]);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// The 24 kHz ticks in this block: pairs of input frames averaged
	float xl[65], xr[65], yl[65], yr[65];
	unsigned nt = 0, ph0 = st->ph, j = 0;
	if (st->ph  &&  0u < frames)
	{
		xl[nt] = 0.5f * (st->acc_l + blk->in_l[0]);
		xr[nt++] = 0.5f * (st->acc_r + blk->in_r[0]);
		j = 1;
	}
	for (; j + 1u < frames; j += 2u)
	{
		xl[nt] = 0.5f * (blk->in_l[j] + blk->in_l[j + 1u]);
		xr[nt++] = 0.5f * (blk->in_r[j] + blk->in_r[j + 1u]);
	}
	if (j < frames)
	{
		st->acc_l = blk->in_l[j];
		st->acc_r = blk->in_r[j];
		st->ph = 1;
	}
	else
		st->ph = 0;

	// The bands, one at a time over the whole block, on the middle (L + R):
	// m' = m + sum (g - 1) bp. The sides get one gain, the bands' average, so
	// the stereo image breaks up with the rest. Gains glide to their targets
	// across the block.
	float mid[65], side[65], ym[65];
	for (unsigned t = 0; t < nt; t++)
	{
		mid[t] = 0.5f * (xl[t] + xr[t]);
		side[t] = 0.5f * (xl[t] - xr[t]);
		ym[t] = mid[t];
	}
	const float k = 1.0f / 1.2f;		// Band-pass damping: Q 1.2
	float avg = 0.0f;
	for (unsigned b = 0; b < kBands; b++)
	{
		float g = st->g1[b];
		float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1;
		float s1 = st->s1[b], s2 = st->s2[b];
		float w = st->gain[b] - 1.0f, w_step = (targets[b] - st->gain[b]) / (float)(nt ? nt : 1u);
		float e = 0.0f;
		for (unsigned t = 0; t < nt; t++)
		{
			// A TPT state-variable band-pass
			float v1 = a1 * s1 + a2 * (mid[t] - s2);
			float v2 = s2 + g * v1;
			s1 = 2.0f * v1 - s1;
			s2 = 2.0f * v2 - s2;
			w += w_step;
			ym[t] += w * v1 * k;			// v1 k is the band-pass at unity peak
			e += fabsf(v1);
		}
		st->s1[b] = tg_flush(s1);
		st->s2[b] = tg_flush(s2);
		st->gain[b] = targets[b];
		st->energy[b] += e * k;
		avg += targets[b];
	}
	avg *= 1.0f / (float)kBands;
	float sg = st->side_g, sg_step = (avg - sg) / (float)(nt ? nt : 1u);
	for (unsigned t = 0; t < nt; t++)
	{
		sg += sg_step;
		float sd = side[t] * sg;
		yl[t] = ym[t] + sd;
		yr[t] = ym[t] - sd;
	}
	st->side_g = avg;

	// Inverse (only what was taken), packets (drop, or replay the last
	// frame from the buffer), and record this frame for a later repeat
	short* rec = st->buf + st->half * (2u * kTicks);
	short* old = st->buf + (st->half ^ 1u) * (2u * kTicks);
	float pg = st->pgain, pg_step = (ptarget - pg) / (float)(nt ? nt : 1u);
	unsigned ft = st->frame_ticks;
	for (unsigned t = 0; t < nt; t++)
	{
		float ol = inverse ? xl[t] - yl[t] : yl[t];
		float orr = inverse ? xr[t] - yr[t] : yr[t];
		unsigned at = (ft < kTicks) ? ft : kTicks - 1u;
		if (st->packet == 2u  &&  at < st->old_len)		// (Only what the last frame recorded)
		{
			ol = (float)old[2u * at] * (1.0f / 32767.0f);
			orr = (float)old[2u * at + 1u] * (1.0f / 32767.0f);
		}
		rec[2u * at] = tg_to_short(ol);		// (A repeat records itself, so the next one repeats it again)
		rec[2u * at + 1u] = tg_to_short(orr);
		pg += pg_step;
		yl[t] = ol * pg;
		yr[t] = orr * pg;
		ft++;
	}
	st->frame_ticks = ft;
	st->pgain = ptarget;

	// Out, the frames between ticks interpolated
	float prev_l = st->prev[0], prev_r = st->prev[1], cur_l = st->cur[0], cur_r = st->cur[1];
	float mix = st->mix.value, mix_step = st->mix.step;
	unsigned t = 0;
	j = 0;
#define OUT(j, wl, wr) \
	{ \
		float il = blk->in_l[j], ir = blk->in_r[j]; \
		blk->out_l[j] = il + ((wl) - il) * mix; \
		blk->out_r[j] = ir + ((wr) - ir) * mix; \
		mix += mix_step; \
	}
	if (ph0  &&  0u < frames)
	{
		prev_l = cur_l;
		prev_r = cur_r;
		cur_l = yl[0];
		cur_r = yr[0];
		t = 1;
		OUT(0, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
		j = 1;
	}
	for (; j + 1u < frames; j += 2u)
	{
		OUT(j, cur_l, cur_r)
		prev_l = cur_l;
		prev_r = cur_r;
		cur_l = yl[t];
		cur_r = yr[t];
		t++;
		OUT(j + 1u, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
	}
	if (j < frames)
		OUT(j, cur_l, cur_r)
#undef OUT
	st->prev[0] = prev_l;
	st->prev[1] = prev_r;
	st->cur[0] = cur_l;
	st->cur[1] = cur_r;
	tg_ramp_end(&st->mix, p[kMix]);
}

static void datarot_process(void* state, const mp_fx_block* blk)
{
	datarot_state* st = (datarot_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	float btn_copy[kParamCount];
	if (tg_on(p[kDropout]))
	{
		// Dropout stands in for the packet controls while it's held
		memcpy(btn_copy, p, sizeof(btn_copy));
		btn_copy[kPackets] = 1.0f;		// Loss
		btn_copy[kPktAmt] = 1.7f;		// Past 100%: every frame drops (the odds are 0.6 x Pkt Amt)
		p = btn_copy;
	}
	unsigned frames = blk->frames;

	// Asleep: no input, nothing left in the bands
	float rest = fabsf(st->s1[0]) + fabsf(st->s1[3]) + fabsf(st->s1[7]) + fabsf(st->cur[0]);
	if (tg_idle(&st->quiet, st->hold, rest, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->primed = 0;
		return;
	}

	// In chunks of at most 128 frames (the tick arrays hold 64 ticks plus one)
	for (unsigned i0 = 0; i0 < frames; i0 += 128u)
	{
		mp_fx_block part = *blk;
		part.frames = (frames - i0 < 128u) ? frames - i0 : 128u;
		part.in_l = blk->in_l + i0;
		part.in_r = blk->in_r + i0;
		part.out_l = blk->out_l + i0;
		part.out_r = blk->out_r + i0;
		datarot_chunk(st, p, &part);
	}
}

const mp_fx_desc mp_datarot_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.datarot", "Data Rot", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kLoss, kPktAmt,
	sizeof(datarot_state), kBufShorts * sizeof(short),
	datarot_init, datarot_reset, datarot_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_datarot_desc);
