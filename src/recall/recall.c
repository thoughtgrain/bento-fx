//
//  recall.c
//  Recall (MIDI FX): it's always listening. Play something you like, press
//  Capture, and the last few bars come back as a loop.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Everything you play goes straight through, and is remembered: the last 64
//  notes, with their timing, length and velocity. Capture, a button, takes
//  the last Bars bars, up to the nearest beat, and loops them, locked to the
//  song. The loop plays while the song plays (or with Free on, all the
//  time), and you can play over it.
//
//  Capture is also how you move on. With a loop playing, press it again:
//  if you've played something new over the loop, the last Bars bars of that
//  become the loop instead; if you haven't, the loop is dropped, everything
//  is forgotten, and it listens again. So one button starts a loop, swaps
//  it for a better one, and clears it.
//
//  Overdub, a latching button, adds what you play to the loop (and those
//  notes are part of the loop, not something new to capture). Without it,
//  playing over the loop leaves the loop as it is.
//
//  Slices cuts the loop into 2, 4, 8 or 16 equal pieces, and Shuffle, a
//  button, deals them into a new order (one in four of them backwards: its
//  notes in reverse order). Every press is a new deal; Slices at Off is the
//  loop as you played it. The loop itself isn't changed.
//
//  Mode, set to Answer, makes it a partner instead of a looper. Play a
//  phrase and stop: after Wait of quiet it plays the phrase back to you,
//  starting on the next beat, in your rhythm but changed by Vary (notes
//  swapped for others from the phrase, or moved a step or two in the
//  project's key, and a different touch). Then it listens again. Start
//  playing while it's answering and it stops to listen. At Vary 0 it's an
//  echo of the whole phrase. Overdub, Bars, Slices and Shuffle are for Loop
//  mode; Capture, in Answer mode, forgets the phrase and starts listening afresh.
//
//  What it can't do: a plugin has no way to write into the sequencer or to
//  the card, so the loop lives here and is gone when the project closes.
//

#define TGM_VOICES	20
#define TGM_KEYS	8
#include "../tg_midi.h"

enum { kMode, kBars, kSlices, kVary, kWait, kCapture, kOverdub, kShuffle, kFree, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "mode",    "Mode",    0.0f, 1.0f, 0.0f, mp_unit_choice, mp_curve_linear },
	{ "bars",    "Bars",    0.0f, 3.0f, 1.0f, mp_unit_choice, mp_curve_linear },	// 2 bars
	{ "slices",  "Slices",  0.0f, 4.0f, 0.0f, mp_unit_choice, mp_curve_linear },
	{ "vary",    "Vary",    0.0f, 1.0f, 0.4f, mp_unit_percent, mp_curve_linear },
	{ "wait",    "Wait",    0.0f, 3.0f, 1.0f, mp_unit_choice, mp_curve_linear },	// 1 beat
	{ "capture", "Capture", 0.0f, 1.0f, 0.0f, mp_unit_button, mp_curve_linear },
	{ "overdub", "Overdub", 0.0f, 1.0f, 0.0f, mp_unit_toggle, mp_curve_linear },
	{ "shuffle", "Shuffle", 0.0f, 1.0f, 0.0f, mp_unit_button, mp_curve_linear },
	{ "free",    "Free",    0.0f, 1.0f, 0.0f, mp_unit_toggle, mp_curve_linear },
};

static const char* const k_bars_names[] = { "1 bar", "2 bars", "4 bars", "8 bars" };
static const float k_bars[] = { 1.0f, 2.0f, 4.0f, 8.0f };
static const char* const k_mode_names[] = { "Loop", "Answer" };
static const char* const k_wait_names[] = { "1/2 beat", "1 beat", "2 beats", "1 bar" };
static const char* const k_slices_names[] = { "Off", "2", "4", "8", "16" };
static const unsigned char k_slices[] = { 0, 2, 4, 8, 16 };
static const char* const* const k_choices[kParamCount] = { k_mode_names, k_bars_names, k_slices_names, 0, k_wait_names, 0, 0, 0, 0 };

#define kEvents		64u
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
	unsigned char	looping, chan, capture_was;
	unsigned short	fresh;			// Notes played over the loop (not overdubbed) since it was captured

	// Answer mode
	double			phrase_from;	// The phrase's first note, on this plugin's clock
	double			answer_at;		// When the answer starts
	float			answer_len;		// Beats, to the end of its last note
	float			quiet;			// Beats since the last key came up
	unsigned		seed;
	unsigned short	phrase_n;		// Notes in the phrase: the newest that many events
	unsigned char	answering, mode_was;

	unsigned		deal;			// The slices' order: 0 for as played
	unsigned char	shuffle_was;
} recall_state;

_Static_assert(sizeof(recall_state) <= 1024, "Recall's state is over 1 KB");

static void recall_reset(void* state)
{
	memset(state, 0, sizeof(recall_state));
	((recall_state*)state)->seed = 0x2545F491u;
}

static void recall_init(void* state, const mp_init_info* info)
{
	recall_reset(state);
}

static void recall_process(void* state, mp_note_block* blk)
{
	recall_state* st = (recall_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	double dbps = (0.0 < tr->beats_per_sample) ? tr->beats_per_sample : 120.0 / (60.0 * 48000.0);
	float bps = (float)dbps;

	unsigned answer = tgm_choice(p[kMode], 1u);
	if (answer != st->mode_was)
	{
		st->phrase_n = st->answering = 0;
		st->mode_was = (unsigned char)answer;
	}
	if (tgm_pressed(&st->shuffle_was, p[kShuffle]))
		st->deal = (st->deal * 1664525u + 1013904223u) | 1u;
	unsigned capture = tgm_pressed(&st->capture_was, p[kCapture]);
	if (capture  &&  (answer  ||  (st->looping  &&  st->fresh == 0u)))
	{
		// Nothing new to capture (or, in Answer mode, nothing to loop): it
		// forgets everything and listens again
		st->looping = 0;
		st->head = st->count = 0;
		st->phrase_n = st->answering = 0;
		st->fresh = 0;
		st->deal = 0;
		memset(st->event_of, 0, sizeof(st->event_of));
	}
	else if (capture  &&  st->count)
	{
		// The loop ends at the nearest beat to now
		double into = tr->beat_pos - (double)mp_floor_int(tr->beat_pos);
		double shift = (into < 0.5) ? -into : 1.0 - into;
		unsigned per_bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
		st->loop_len = k_bars[tgm_choice(p[kBars], 3u)] * (float)per_bar;
		st->loop_from = st->now + shift - (double)st->loop_len;
		st->song_end = tr->beat_pos + shift;
		st->looping = 1;
		st->fresh = 0;

		// Only the loop's notes are kept, packed to the front: what's left
		// of the memory is for whatever is played over it
		unsigned char moved[kEvents];
		unsigned kept = 0;
		for (unsigned i = 0; i < st->count; i++)
		{
			double rel = (double)st->events[i].start / kPerBeat - st->loop_from;
			moved[i] = 0;
			if (rel < -kEarly  ||  (double)st->loop_len - kEarly <= rel)
				continue;
			st->events[kept] = st->events[i];
			moved[i] = (unsigned char)++kept;
		}
		for (unsigned k = 0; k < TGM_KEYS; k++)
			st->event_of[k] = st->event_of[k] ? moved[st->event_of[k] - 1u] : 0;
		st->count = (unsigned short)kept;
		st->head = (unsigned short)(kept % kEvents);
	}

	// Where this block sits in the song (joined to the last block's end, so
	// no note falls between two blocks or into both)
	double from = tr->beat_pos, span = (double)blk->frames * dbps;
	if (!tr->clock_jumped  &&  st->last_end - 1e-6 < from  &&  from < st->last_end + 1e-6)
		from = st->last_end;
	st->last_end = tr->beat_pos + span;
	double length = (double)st->loop_len;
	double pos = 0.0;
	if (st->looping  &&  !answer)
	{
		pos = (from - st->song_end) - length * (double)mp_floor_int((from - st->song_end) / length);

		// The slices' deal: which place each slice plays in, and which run backwards
		unsigned slices = st->deal ? k_slices[tgm_choice(p[kSlices], 4u)] : 0u;
		unsigned char place_of[16], backwards[16];
		if (slices)
		{
			unsigned char order[16];
			unsigned dice = st->deal;
			for (unsigned i = 0; i < slices; i++)
				order[i] = (unsigned char)i;
			for (unsigned i = slices - 1u; 0u < i; i--)
			{
				unsigned j = (unsigned)(tgm_rnd(&dice) * (float)(i + 1u)) % (i + 1u);
				unsigned char swap = order[i];
				order[i] = order[j];
				order[j] = swap;
			}
			for (unsigned i = 0; i < slices; i++)
			{
				place_of[order[i]] = (unsigned char)i;
				backwards[i] = tgm_rnd(&dice) < 0.25f;
			}
		}
		double slice = slices ? length / (double)slices : length;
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
				if (slices)
				{
					unsigned s = (unsigned)(rel / slice);
					if (slices <= s)
						s = slices - 1u;
					double within = rel - (double)s * slice;
					if (backwards[s])
					{
						// Mirrored: its end is as far from the slice's start as its start was from the end
						within = slice - within - (e->len ? (double)e->len / kPerBeat : 0.25);
						if (within < 0.0)
							within = 0.0;
					}
					rel = (double)place_of[s] * slice + within;
				}
				double wait = rel - pos;
				if (wait < 0.0)
					wait += length;
				if (wait < st->last_end - from)
					tgm_add(&st->pool, (float)wait, e->len ? (float)((double)e->len / kPerBeat) : 0.25f, e->note, e->vel, st->chan, 0, 0);
			}
	}

	if (answer)
	{
		// Quiet for long enough after a phrase: the answer starts on the next beat
		unsigned per_bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
		unsigned wait_choice = tgm_choice(p[kWait], 3u);
		float rest = (wait_choice == 0u) ? 0.5f : (wait_choice == 1u) ? 1.0f : (wait_choice == 2u) ? 2.0f : (float)per_bar;
		if (!st->answering  &&  st->phrase_n  &&  tgm_keys_down(&st->keys) == 0u  &&  rest <= st->quiet)
		{
			double into = tr->beat_pos - (double)mp_floor_int(tr->beat_pos);
			st->answer_at = st->now + ((into < 1.0e-6) ? 0.0 : 1.0 - into);
			st->answer_len = 0.0f;
			for (unsigned k = 0; k < st->phrase_n; k++)
			{
				const event* e = &st->events[(st->head + kEvents - 1u - k) % kEvents];
				float end = (float)((double)e->start / kPerBeat - st->phrase_from) + (e->len ? (float)e->len / (float)kPerBeat : 0.25f);
				if (st->answer_len < end)
					st->answer_len = end;
			}
			st->seed = st->seed * 1664525u + 1013904223u;
			st->answering = 1;
		}
		if (st->answering)
		{
			double place = st->now - st->answer_at;			// Negative while it waits for the beat
			float vary = tgm_clampf(p[kVary], 0.0f, 1.0f);
			for (unsigned k = 0; k < st->phrase_n; k++)
			{
				const event* e = &st->events[(st->head + kEvents - 1u - k) % kEvents];
				double wait = (double)e->start / kPerBeat - st->phrase_from - place;
				if (wait < 0.0  ||  span <= wait)
					continue;
				// This note's dice: the same on every look, new for every answer
				unsigned dice = (st->seed ^ ((k + 1u) * 0x9E3779B9u)) | 1u;
				tgm_rnd(&dice);
				tgm_rnd(&dice);
				float how = tgm_rnd(&dice);
				int note = e->note;
				if (how < 0.5f * vary)
					note = st->events[(st->head + kEvents - 1u - (unsigned)(tgm_rnd(&dice) * (float)st->phrase_n)) % kEvents].note;
				else if (how < 0.8f * vary)
				{
					static const signed char k_moves[4] = { -3, -2, 2, 3 };
					note = tgm_snap(tr, note + k_moves[(unsigned)(tgm_rnd(&dice) * 4.0f) & 3u]);
				}
				float vel = (float)e->vel + vary * 24.0f * (2.0f * tgm_rnd(&dice) - 1.0f);
				tgm_add(&st->pool, (float)wait, e->len ? (float)((double)e->len / kPerBeat) : 0.25f, note, vel, st->chan, 0, 0);
			}
			if ((double)st->answer_len < place)
				st->phrase_n = st->answering = 0;			// Done: it listens again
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
		st->quiet = 0.0f;
		if (answer)
		{
			// Playing while it answers: it stops, and this starts a new phrase
			if (st->answering)
				st->phrase_n = st->answering = 0;
		}
		else if (st->looping  &&  tgm_on(p[kOverdub]))
		{
			double place = pos + (double)offset * dbps - 2.0 / kPerBeat;
			place -= length * (double)mp_floor_int(place / length);
			when = st->loop_from + place;
		}
		else if (st->looping)
		{
			// Played over the loop: remembered as it was played, for the
			// next Capture, without touching the loop. With the memory full
			// it takes the place of the oldest note that isn't the loop's;
			// if they all are, it can't be kept.
			if (st->fresh < 0xFFFFu)
				st->fresh++;
			if (st->count == kEvents)
			{
				int oldest = -1;
				for (unsigned i = 0; i < kEvents; i++)
				{
					double rel = (double)st->events[i].start / kPerBeat - st->loop_from;
					if (length - kEarly <= rel  &&  (oldest < 0  ||  st->events[i].start < st->events[oldest].start))
						oldest = (int)i;
				}
				if (oldest < 0)
					continue;
				for (unsigned k = 0; k < TGM_KEYS; k++)
					if (st->event_of[k] == (unsigned)oldest + 1u)
						st->event_of[k] = 0;
				st->head = (unsigned short)oldest;
			}
			else
				st->head = st->count;
		}
		if (when < 0.0)
			when = 0.0;
		st->chan = evt->channel;
		event* e = &st->events[st->head];
		e->start = (unsigned)(when * kPerBeat + 0.5);
		e->len = 0;
		e->note = evt->note;
		e->vel = evt->velocity;
		if (answer)
		{
			if (st->phrase_n == 0)
				st->phrase_from = (double)e->start / kPerBeat;
			if (st->phrase_n < kEvents)
				st->phrase_n++;
		}
		if (src)
			st->event_of[src - 1u] = (unsigned char)(st->head + 1u);
		st->head = (unsigned short)((st->head + 1u) % kEvents);
		if (st->count < kEvents)
			st->count++;
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
	st->now += span;
	st->quiet = (tgm_keys_down(&st->keys) == 0u  &&  st->quiet < 1.0e6f) ? st->quiet + (float)span : 0.0f;
}

const mp_note_desc mp_recall_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.recall", "Recall", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	sizeof(recall_state),
	recall_init, recall_reset, recall_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_recall_desc);
