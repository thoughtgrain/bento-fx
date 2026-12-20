//
//  strum.c
//  Strum (MIDI FX): spreads a chord's notes out in time, like a hand
//  across strings.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Notes that arrive together are a chord. Speed is the time from each of
//  its notes to the next, and Dir the order: Up (lowest first), Down,
//  Up/Down (taking turns, like strumming), Random, or As Played.
//
//  Curve makes the strum speed up as it goes (right) or slow down (left).
//  Vel Tilt makes the later notes softer (left) or the earlier ones
//  (right). Loose makes the timing and touch a little uneven.
//
//  Strum, a button, strums the keys you're holding again, so you can hold
//  a chord and play its rhythm with the button.
//
//  To know a chord's notes before it plays the first of them, it waits a
//  moment for the rest: 10 ms for what you play. What the sequencer plays
//  arrives all at once and isn't held up. A note keeps its length.
//

#include "../tg_midi.h"

enum { kSpeed, kDir, kCurve, kTilt, kLoose, kStrum, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed", "Speed",    0.0f,  200.0f, 35.0f, mp_unit_ms,      mp_curve_linear },
	{ "dir",   "Dir",      0.0f,  4.0f,   0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "curve", "Curve",    -1.0f, 1.0f,   0.0f,  mp_unit_percent, mp_curve_linear },
	{ "tilt",  "Vel Tilt", -1.0f, 1.0f,   -0.3f, mp_unit_percent, mp_curve_linear },
	{ "loose", "Loose",    0.0f,  1.0f,   0.0f,  mp_unit_percent, mp_curve_linear },
	{ "strum", "Strum",    0.0f,  1.0f,   0.0f,  mp_unit_button,  mp_curve_linear },
};

static const char* const k_dir_names[] = { "Up", "Down", "Up/Down", "Random", "As Played" };
static const char* const* const k_choices[kParamCount] = { 0, k_dir_names, 0, 0, 0, 0 };
enum { dir_up, dir_down, dir_both, dir_random, dir_played };

#define kGather			TGM_KEYS
#define kGatherSeconds	0.010f

// A note waiting for the rest of its chord
typedef struct
{
	float			len;			// Beats, once its key has come up; TGM_HELD until then
	unsigned char	note, vel, chan, flags;
	unsigned char	src;
} waiting;

typedef struct
{
	tgm_pool		pool;
	tgm_keys		keys;
	waiting			chord[kGather];
	unsigned		count;
	float			left;			// Beats until the chord is strummed
	float			sample_rate;
	unsigned		seed;
	unsigned char	down_next, strum_was;
} strum_state;

static void strum_reset(void* state)
{
	strum_state* st = (strum_state*)state;
	float sample_rate = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sample_rate;
	st->seed = 0x2545F491u;
}

static void strum_init(void* state, const mp_init_info* info)
{
	((strum_state*)state)->sample_rate = info->sample_rate;
	strum_reset(state);
}

// The chord is in: its notes go out, in order, each a little after the last
static void strum_now(strum_state* st, const float* p, float bps)
{
	unsigned count = st->count;
	st->count = 0;
	if (count == 0u)
		return;

	// The order: by pitch, then as Dir says
	unsigned char order[kGather];
	unsigned dir = tgm_choice(p[kDir], 4u);
	for (unsigned i = 0; i < count; i++)
	{
		unsigned j = i;
		for (; dir != dir_played  &&  0u < j  &&  st->chord[i].note < st->chord[order[j - 1u]].note; j--)
			order[j] = order[j - 1u];
		order[j] = (unsigned char)i;
	}
	unsigned down = (dir == dir_down)  ||  (dir == dir_both  &&  st->down_next);
	if (dir == dir_both)
		st->down_next ^= 1;
	if (dir == dir_random)
		for (unsigned i = count - 1u; 0u < i; i--)
		{
			unsigned j = (unsigned)(tgm_rnd(&st->seed) * (float)(i + 1u)) % (i + 1u);
			unsigned char swap = order[i];
			order[i] = order[j];
			order[j] = swap;
		}

	float sample_rate = (0.0f < st->sample_rate) ? st->sample_rate : 48000.0f;
	float gap = tgm_clampf(p[kSpeed], 0.0f, 200.0f) * 0.001f * sample_rate * bps;
	float shrink = 1.0f - 0.4f * tgm_clampf(p[kCurve], -1.0f, 1.0f);		// Each gap, as a share of the one before
	float tilt = tgm_clampf(p[kTilt], -1.0f, 1.0f), loose = tgm_clampf(p[kLoose], 0.0f, 1.0f);
	float when = 0.0f;
	for (unsigned i = 0; i < count; i++)
	{
		const waiting* w = &st->chord[order[down ? count - 1u - i : i]];
		float place = (1u < count) ? (float)i / (float)(count - 1u) : 0.0f;
		float level = (tilt < 0.0f) ? 1.0f + 0.7f * tilt * place : 1.0f - 0.7f * tilt * (1.0f - place);
		float vel = (float)w->vel * level + loose * 12.0f * (2.0f * tgm_rnd(&st->seed) - 1.0f);
		float late = loose * 0.5f * gap * tgm_rnd(&st->seed);
		// (A key that's come up already: its note has the length it was held)
		tgm_add(&st->pool, when + late, w->len, w->note, vel, w->chan, w->flags, (w->len < 0.0f) ? w->src : 0u);
		when += gap;
		gap *= shrink;
	}
}

// Move on to frame `to`, strumming the chord when its wait is over
static void advance(strum_state* st, mp_note_block* blk, unsigned from, unsigned to, float bps)
{
	while (from < to)
	{
		unsigned end = to;
		if (st->count)
		{
			unsigned frames = (unsigned)(st->left / bps);
			if (frames < to - from)
			{
				tgm_step(&st->pool, &st->keys, blk, from, from + frames, bps);
				from += frames;
				strum_now(st, blk->params, bps);
				continue;
			}
			st->left -= (float)(to - from) * bps;
		}
		tgm_step(&st->pool, &st->keys, blk, from, end, bps);
		from = end;
	}
}

static void strum_process(void* state, mp_note_block* blk)
{
	strum_state* st = (strum_state*)state;
	const float* p = blk->params;
	float bps = tgm_bps(blk->transport);
	float sample_rate = (0.0f < st->sample_rate) ? st->sample_rate : 48000.0f;
	unsigned at = 0;

	// Strum: the held keys' notes end, and are strummed again
	if (tgm_pressed(&st->strum_was, p[kStrum]))
	{
		strum_now(st, p, bps);
		for (unsigned i = 0; i < TGM_KEYS; i++)
		{
			tgm_key* k = &st->keys.k[i];
			if (!k->on)
				continue;
			k->age = 0.0f;				// Its new note lasts from here until the key comes up
			for (unsigned j = 0; j < TGM_VOICES; j++)
			{
				tgm_voice* v = &st->pool.v[j];
				if (v->src != i + 1u  ||  0.0f <= v->len)
					continue;
				if (v->state == tgm_waiting)
					v->state = tgm_free;
				else if (v->state == tgm_sounding)
					v->len = v->t;
			}
			st->chord[st->count++] = (waiting){ TGM_HELD, k->note, k->spare ? k->spare : 100, k->chan, 0, (unsigned char)(i + 1u) };
		}
		st->left = 0.0f;
	}

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		advance(st, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		// A key up: its note gets its length, whether it's playing or still waiting
		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		for (unsigned i = 0; up  &&  i < st->count; i++)
			if (st->chord[i].src == up  &&  st->chord[i].len < 0.0f)
				st->chord[i].len = (played < TGM_TINY) ? TGM_TINY : played;
		if (evt->type != MP_NOTE_ON)
			continue;

		if (st->count == kGather)
			strum_now(st, p, bps);
		if (st->count == 0u)
			st->left = (evt->flags & MP_NOTE_PERFORMED) ? kGatherSeconds * sample_rate * bps : 0.0f;
		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		if (src)
			st->keys.k[src - 1u].spare = evt->velocity;
		st->chord[st->count++] = (waiting){ src ? TGM_HELD : 0.25f, evt->note, evt->velocity, evt->channel, evt->flags, (unsigned char)src };
	}
	advance(st, blk, at, blk->frames, bps);
}

const mp_note_desc mp_strum_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.strum", "Strum", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(strum_state),
	strum_init, strum_reset, strum_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_CHORD,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_strum_desc);
