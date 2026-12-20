//
//  recall.c
//  Recall (MIDI FX): it's always listening. Play something you like, press
//  Capture, and the last few bars come back as a loop.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Everything you play goes straight through, and is remembered: the last 72
//  notes, with their timing, length and velocity. Capture, a button, takes
//  the last Bars bars, up to the nearest beat, and loops them, locked to the
//  song. The loop plays while the song plays (or with Free on, all the
//  time), and you can play over it.
//
//  Overdub, a latching button, adds what you play to the loop. Without it,
//  playing over the loop isn't remembered, so the loop is safe. Clear, a
//  button, drops the loop and forgets everything; then it listens again.
//
//  What it can't do: a plugin has no way to write into the sequencer or to
//  the card, so the loop lives here and is gone when the project closes.
//

#define TGM_VOICES	20
#define TGM_KEYS	8
#include "../tg_midi.h"

enum { kBars, kCapture, kOverdub, kFree, kClear, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "bars",    "Bars",    0.0f, 3.0f, 1.0f, mp_unit_choice, mp_curve_linear },	// 2 bars
	{ "capture", "Capture", 0.0f, 1.0f, 0.0f, mp_unit_button, mp_curve_linear },
	{ "overdub", "Overdub", 0.0f, 1.0f, 0.0f, mp_unit_toggle, mp_curve_linear },
	{ "free",    "Free",    0.0f, 1.0f, 0.0f, mp_unit_toggle, mp_curve_linear },
	{ "clear",   "Clear",   0.0f, 1.0f, 0.0f, mp_unit_button, mp_curve_linear },
};

static const char* const k_bars_names[] = { "1 bar", "2 bars", "4 bars", "8 bars" };
static const float k_bars[] = { 1.0f, 2.0f, 4.0f, 8.0f };
static const char* const* const k_choices[kParamCount] = { k_bars_names, 0, 0, 0, 0 };

#define kEvents		72u
#define kPerBeat	960.0			// Remembered times are in 960ths of a beat
#define kEarly		0.125			// A note up to a 32nd before the loop's first beat belongs to it

typedef struct
{
	unsigned		start;			// When it was played, on this plugin's own clock
	unsigned short	len;			// 0: not known yet (the key's still down)
	unsigned char	note, vel;
} event;

typedef struct
{
	tgm_pool		pool;
	tgm_keys		keys;
	event			events[kEvents];
	double			now;			// This plugin's own clock, beats: it never jumps
	double			loop_from;		// The loop's first beat, on that clock
	double			song_end;		// Where the loop's end sat in the song when captured
	double			last_end;		// Where the last block ended in the song
	float			loop_len;		// Beats
	unsigned short	head, count;
	unsigned char	event_of[TGM_KEYS];	// Each held key's event (its index + 1)
	unsigned char	looping, chan, capture_was, clear_was;
} recall_state;

static void recall_reset(void* state)
{
	memset(state, 0, sizeof(recall_state));
}

static void recall_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Recall 1.0.0");
	recall_reset(state);
}

static void recall_process(void* state, mp_note_block* blk)
{
	recall_state* st = (recall_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	double dbps = (0.0 < tr->beats_per_sample) ? tr->beats_per_sample : 120.0 / (60.0 * 48000.0);
	float bps = (float)dbps;

	if (tgm_pressed(&st->clear_was, p[kClear]))
	{
		st->looping = 0;
		st->head = st->count = 0;
	}
	if (tgm_pressed(&st->capture_was, p[kCapture])  &&  st->count)
	{
		// The loop ends at the nearest beat to now
		double into = tr->beat_pos - (double)mp_floor_int(tr->beat_pos);
		double shift = (into < 0.5) ? -into : 1.0 - into;
		unsigned per_bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
		st->loop_len = k_bars[tgm_choice(p[kBars], 3u)] * (float)per_bar;
		st->loop_from = st->now + shift - (double)st->loop_len;
		st->song_end = tr->beat_pos + shift;
		st->looping = 1;
	}

	// Where this block sits in the song (joined to the last block's end, so
	// no note falls between two blocks or into both)
	double from = tr->beat_pos, span = (double)blk->frames * dbps;
	if (!tr->clock_jumped  &&  st->last_end - 1e-6 < from  &&  from < st->last_end + 1e-6)
		from = st->last_end;
	st->last_end = tr->beat_pos + span;
	double length = (double)st->loop_len;
	double pos = 0.0;
	if (st->looping)
	{
		pos = (from - st->song_end) - length * (double)mp_floor_int((from - st->song_end) / length);
		if (tr->playing  ||  tgm_on(p[kFree]))
			for (unsigned i = 0; i < st->count; i++)
			{
				const event* e = &st->events[i];
				double rel = (double)e->start / kPerBeat - st->loop_from;
				// (A note played just ahead of the first beat is in the loop,
				// and stays that far ahead of it, at the end of each lap)
				if (rel < -kEarly  ||  length - kEarly <= rel)
					continue;
				if (rel < 0.0)
					rel += length;
				double wait = rel - pos;
				if (wait < 0.0)
					wait += length;
				if (wait < st->last_end - from)
					tgm_add(&st->pool, (float)wait, e->len ? (float)((double)e->len / kPerBeat) : 0.25f, e->note, e->vel, st->chan, 0, 0);
			}
	}

	unsigned at = 0;
	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		// A key up: its note ends, and its event gets its length
		float played = 0.0f;
		unsigned src = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, src, played);
		if (src  &&  st->event_of[src - 1u])
		{
			event* e = &st->events[st->event_of[src - 1u] - 1u];
			if (e->note == evt->note  &&  e->len == 0)
				e->len = (unsigned short)tgm_clampf(played * (float)kPerBeat, 1.0f, 65535.0f);
			st->event_of[src - 1u] = 0;
		}
		if (evt->type != MP_NOTE_ON)
			continue;

		src = tgm_key_down(&st->keys, evt->note, evt->channel);
		tgm_add(&st->pool, 0.0f, src ? TGM_HELD : 0.25f, evt->note, evt->velocity, evt->channel, evt->flags, src);

		// Remember it: when it was played or, overdubbing, where in the loop
		// (a hair behind the loop's place, so it's next heard a lap from now)
		double when = st->now + (double)offset * dbps;
		if (st->looping)
		{
			if (!tgm_on(p[kOverdub]))
				continue;
			double place = pos + (double)offset * dbps - 2.0 / kPerBeat;
			place -= length * (double)mp_floor_int(place / length);
			when = st->loop_from + place;
		}
		if (when < 0.0)
			when = 0.0;
		st->chan = evt->channel;
		event* e = &st->events[st->head];
		e->start = (unsigned)(when * kPerBeat + 0.5);
		e->len = 0;
		e->note = evt->note;
		e->vel = evt->velocity;
		if (src)
			st->event_of[src - 1u] = (unsigned char)(st->head + 1u);
		st->head = (unsigned short)((st->head + 1u) % kEvents);
		if (st->count < kEvents)
			st->count++;
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
	st->now += span;
}

const mp_note_desc mp_recall_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.recall", "Recall", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(recall_state),
	recall_init, recall_reset, recall_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_recall_desc);
