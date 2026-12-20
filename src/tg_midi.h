//
//  tg_midi.h
//  Shared parts for Thoughtgrain's MIDI FX: a pool of scheduled notes that
//  always turns off what it turns on, the keys held down, dice, note values
//  and the project's key.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Time is in beats throughout (a float: 1.0 is a quarter note), stepped by
//  the transport's beats per sample, so everything follows the tempo as it
//  changes and keeps going while the transport is stopped.
//
//  How a plugin uses it: process() walks the block in segments, from one
//  input note to the next. Before each input note it calls tgm_step() to
//  play what's due up to there; then it handles the note (adding voices,
//  releasing them); at the end it steps to the end of the block.
//

#ifndef TG_MIDI_H
#define TG_MIDI_H

#include <string.h>
#include "1010music_plugin.h"
#include "1010music_notes.h"

#ifndef TGM_VOICES
#define TGM_VOICES	40			// Notes waiting or sounding at once (12 bytes each)
#endif
#ifndef TGM_KEYS
#define TGM_KEYS	12			// Input keys tracked at once (8 bytes each)
#endif
#define TGM_HELD	(-1.0f)		// A voice's length while its key is still down
#define TGM_TINY	(1.0f / 256.0f)


//-----------------------------------------------------------------------------
// Small helpers
//-----------------------------------------------------------------------------

static inline float tgm_clampf(float x, float lo, float hi)
{
	return (x < lo) ? lo : (hi < x) ? hi : x;
}

// A choice or whole-number param
static inline unsigned tgm_choice(float value, unsigned max)
{
	unsigned n = (value <= 0.0f) ? 0u : (unsigned)(value + 0.5f);
	return (n < max) ? n : max;
}

static inline int tgm_int(float value)
{
	return (int)(value + ((value < 0.0f) ? -0.5f : 0.5f));
}

static inline unsigned tgm_on(float value)
{
	return 0.5f < value;
}

// 1 on the block a button goes down
static inline unsigned tgm_pressed(unsigned char* was, float value)
{
	unsigned on = tgm_on(value);
	unsigned pressed = on  &&  !*was;
	*was = (unsigned char)on;
	return pressed;
}

// Dice: 0..1, never 1
static inline float tgm_rnd(unsigned* seed)
{
	*seed ^= *seed << 13;
	*seed ^= *seed >> 17;
	*seed ^= *seed << 5;
	return (float)(*seed >> 8) * (1.0f / 16777216.0f);
}

// Beats per sample; 120 BPM if the transport doesn't say
static inline float tgm_bps(const mp_transport* tr)
{
	return (0.0 < tr->beats_per_sample) ? (float)tr->beats_per_sample : 120.0f / (60.0f * 48000.0f);
}

static inline unsigned tgm_vel(float v)
{
	return (v < 1.0f) ? 1u : (127.0f < v) ? 127u : (unsigned)(v + 0.5f);
}

// Note values, as on the audio effects
#define TGM_DIV_COUNT	13
static const char* const k_tgm_div_names[TGM_DIV_COUNT] =
	{ "1/64", "1/32", "1/16t", "1/16", "1/8t", "1/16d", "1/8", "1/4t", "1/8d", "1/4", "1/2t", "1/4d", "1/2" };
static const float k_tgm_div_beats[TGM_DIV_COUNT] =
	{ 0.0625f, 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f };

static inline float tgm_div(float value)
{
	return k_tgm_div_beats[tgm_choice(value, TGM_DIV_COUNT - 1u)];
}

// The project's key: whether a note is in it, and the nearest note that is
// (a tie goes down). A project with no scale counts as chromatic.
static inline unsigned tgm_in_key(const mp_transport* tr, int note)
{
	unsigned mask = tr->scale_mask & 0xFFFu;
	if (mask == 0u)
		return 1u;
	int degree = (note - (int)(tr->key_root % 12u)) % 12;
	if (degree < 0)
		degree += 12;
	return (mask >> degree) & 1u;
}

static inline int tgm_snap(const mp_transport* tr, int note)
{
	for (int d = 0; d <= 6; d++)
	{
		if (tgm_in_key(tr, note - d))
			return note - d;
		if (tgm_in_key(tr, note + d))
			return note + d;
	}
	return note;
}

static inline unsigned tgm_note(int note)
{
	while (note < 0)
		note += 12;
	while (127 < note)
		note -= 12;
	return (unsigned)note;
}


//-----------------------------------------------------------------------------
// Keys: the input notes held down, and how long each has been
//-----------------------------------------------------------------------------

typedef struct
{
	unsigned char	note, chan, on, spare;
	float			age;				// Beats since it went down
} tgm_key;

typedef struct
{
	tgm_key		k[TGM_KEYS];
} tgm_keys;

// A key's id (1 to TGM_KEYS), or 0 if it isn't down
static inline unsigned tgm_key_find(const tgm_keys* keys, unsigned note, unsigned chan)
{
	for (unsigned i = 0; i < TGM_KEYS; i++)
		if (keys->k[i].on  &&  keys->k[i].note == note  &&  keys->k[i].chan == chan)
			return i + 1u;
	return 0u;
}

// A key goes down: its id, or 0 if there's no room
static inline unsigned tgm_key_down(tgm_keys* keys, unsigned note, unsigned chan)
{
	for (unsigned i = 0; i < TGM_KEYS; i++)
		if (!keys->k[i].on)
		{
			keys->k[i].note = (unsigned char)note;
			keys->k[i].chan = (unsigned char)chan;
			keys->k[i].on = 1;
			keys->k[i].age = 0.0f;
			return i + 1u;
		}
	return 0u;
}

// A key comes up: its id (0 if it wasn't down) and how long it was held
static inline unsigned tgm_key_up(tgm_keys* keys, unsigned note, unsigned chan, float* played)
{
	unsigned id = tgm_key_find(keys, note, chan);
	if (id)
	{
		keys->k[id - 1u].on = 0;
		*played = keys->k[id - 1u].age;
	}
	return id;
}

static inline unsigned tgm_keys_down(const tgm_keys* keys)
{
	unsigned count = 0;
	for (unsigned i = 0; i < TGM_KEYS; i++)
		count += keys->k[i].on;
	return count;
}


//-----------------------------------------------------------------------------
// Voices: notes to play. Each has a time to start and a length, so its
// note-off is part of it from the start and can't be forgotten. A length of
// TGM_HELD lasts until tgm_release() says how long its key was held.
//-----------------------------------------------------------------------------

enum { tgm_free, tgm_waiting, tgm_sounding };

typedef struct
{
	float			t;				// Waiting: beats until it starts. Sounding: beats since it did
	float			len;			// Beats, or TGM_HELD
	unsigned char	note, vel, chan, flags;
	unsigned char	src;			// The key it follows (its id), or 0
	unsigned char	gen;			// Free for the plugin: which repeat it is, say
	unsigned char	state;
	unsigned char	spare;
} tgm_voice;

typedef struct
{
	tgm_voice	v[TGM_VOICES];
} tgm_pool;

// A note to play in `delay` beats, for `len` beats (or TGM_HELD). Returns it,
// or 0 if the pool is full (the note is dropped).
static inline tgm_voice* tgm_add(tgm_pool* pool, float delay, float len, int note, float vel, unsigned chan, unsigned flags, unsigned src)
{
	for (unsigned i = 0; i < TGM_VOICES; i++)
	{
		tgm_voice* v = &pool->v[i];
		if (v->state != tgm_free)
			continue;
		v->t = (0.0f < delay) ? delay : 0.0f;
		v->len = (len < 0.0f) ? TGM_HELD : (len < TGM_TINY) ? TGM_TINY : len;
		v->note = (unsigned char)tgm_note(note);
		v->vel = (unsigned char)tgm_vel(vel);
		v->chan = (unsigned char)(chan & 15u);
		v->flags = (unsigned char)flags;
		v->src = (unsigned char)src;
		v->gen = 0;
		v->state = tgm_waiting;
		return v;
	}
	return 0;
}

// A key came up after `played` beats: every voice following it gets that length
static inline void tgm_release(tgm_pool* pool, unsigned src, float played)
{
	if (src == 0u)
		return;
	for (unsigned i = 0; i < TGM_VOICES; i++)
	{
		tgm_voice* v = &pool->v[i];
		if (v->state != tgm_free  &&  v->src == src  &&  v->len < 0.0f)
			v->len = (played < TGM_TINY) ? TGM_TINY : played;
	}
}

// Every held voice ends now, and nothing waiting starts (bypass, Clear)
static inline void tgm_stop(tgm_pool* pool)
{
	for (unsigned i = 0; i < TGM_VOICES; i++)
	{
		tgm_voice* v = &pool->v[i];
		if (v->state == tgm_waiting)
			v->state = tgm_free;
		else if (v->state == tgm_sounding)
			v->len = 0.0f;
	}
}

static inline unsigned tgm_active(const tgm_pool* pool)
{
	unsigned count = 0;
	for (unsigned i = 0; i < TGM_VOICES; i++)
		count += (pool->v[i].state != tgm_free);
	return count;
}

// Play what's due in frames from .. to - 1 of the block, and move time on.
// A note-on for a note that's already sounding ends the old one first (the
// host plays a note-off before a note-on at the same offset), and a voice's
// own note-off always lands after its note-on. When the block's output is
// full, a note-on is dropped and a note-off waits for the next segment.
//
// It goes round twice: first the notes that start, then the ones that end.
// That way a note that ends in this segment can't have its note-off land
// after a later voice has started the same note again.
static inline void tgm_run(tgm_pool* pool, mp_note_block* blk, unsigned from, unsigned to, float bps)
{
	if (to <= from)
		return;
	float span = (float)(to - from) * bps, per_beat = 1.0f / bps;
	unsigned short on_at[TGM_VOICES];			// Where each voice started, if it started in this segment
	for (unsigned i = 0; i < TGM_VOICES; i++)
		on_at[i] = 0xFFFFu;

	for (unsigned i = 0; i < TGM_VOICES; i++)
	{
		tgm_voice* v = &pool->v[i];
		if (v->state != tgm_waiting)
			continue;
		if (span <= v->t)
		{
			v->t -= span;
			continue;
		}
		unsigned at = from + (unsigned)(v->t * per_beat);
		if (to <= at)
			at = to - 1u;

		// The same note, still sounding from another voice: it ends here.
		// (If that voice only just started, at this frame or later, this
		// note isn't played: its note-off would cut the wrong one.)
		unsigned room = blk->out_max - blk->out_count, cut = 0, clash = 0;
		for (unsigned j = 0; j < TGM_VOICES; j++)
		{
			const tgm_voice* u = &pool->v[j];
			if (j == i  ||  u->state != tgm_sounding  ||  u->note != v->note  ||  u->chan != v->chan)
				continue;
			cut++;
			clash |= (on_at[j] != 0xFFFFu  &&  at <= on_at[j]);
		}
		if (clash  ||  room < cut + 1u)
		{
			v->state = tgm_free;
			continue;
		}
		for (unsigned j = 0; j < TGM_VOICES; j++)
		{
			tgm_voice* u = &pool->v[j];
			if (j != i  &&  u->state == tgm_sounding  &&  u->note == v->note  &&  u->chan == v->chan)
			{
				mp_note_out(blk, at, MP_NOTE_OFF, u->chan, u->note, 0, u->flags);
				u->state = tgm_free;
			}
		}
		mp_note_out(blk, at, MP_NOTE_ON, v->chan, v->note, v->vel, v->flags);
		v->state = tgm_sounding;
		v->t = span - v->t;						// Its age when this segment ends (exact, not rounded to the frame)
		on_at[i] = (unsigned short)at;
	}

	for (unsigned i = 0; i < TGM_VOICES; i++)
	{
		tgm_voice* v = &pool->v[i];
		if (v->state != tgm_sounding)
			continue;
		if (on_at[i] != 0xFFFFu)
		{
			// Started in this segment, and over already: its off comes at
			// least a frame after its on (or the next segment ends it)
			if (0.0f <= v->len  &&  v->len < v->t)
			{
				unsigned off = on_at[i] + (unsigned)(v->len * per_beat);
				if (off <= on_at[i])
					off = on_at[i] + 1u;
				if (off < to  &&  mp_note_out(blk, off, MP_NOTE_OFF, v->chan, v->note, 0, v->flags))
					v->state = tgm_free;
			}
			continue;
		}
		float left = v->len - v->t;
		if (0.0f <= v->len  &&  left < span)
		{
			unsigned off = from + ((0.0f < left) ? (unsigned)(left * per_beat) : 0u);
			if (to <= off)
				off = to - 1u;
			if (mp_note_out(blk, off, MP_NOTE_OFF, v->chan, v->note, 0, v->flags))
			{
				v->state = tgm_free;
				continue;
			}
		}
		if (v->t < 1.0e6f)
			v->t += span;
	}
}

// One segment: play what's due, and age the keys
static inline void tgm_step(tgm_pool* pool, tgm_keys* keys, mp_note_block* blk, unsigned from, unsigned to, float bps)
{
	if (to <= from)
		return;
	tgm_run(pool, blk, from, to, bps);
	if (keys)
	{
		float span = (float)(to - from) * bps;
		for (unsigned i = 0; i < TGM_KEYS; i++)
			if (keys->k[i].on  &&  keys->k[i].age < 1.0e6f)
				keys->k[i].age += span;
	}
}

// An input note's offset, kept inside the block
static inline unsigned tgm_offset(const mp_note_block* blk, const mp_note_evt* evt)
{
	return (evt->offset < blk->frames) ? evt->offset : blk->frames - 1u;
}

// Pass a note straight through
static inline void tgm_pass(mp_note_block* blk, const mp_note_evt* evt)
{
	mp_note_out(blk, tgm_offset(blk, evt), evt->type, evt->channel, evt->note, evt->velocity, evt->flags);
}

//-----------------------------------------------------------------------------
// Scale steps. A project with no scale counts as major.
//-----------------------------------------------------------------------------

// Whether a note is in the scale
static inline unsigned tgm_in_scale(const mp_transport* tr, int note)
{
	unsigned mask = tr->scale_mask & 0xFFFu;
	if (mask == 0u)
		mask = 0xAB5u;
	int degree = (note - (int)(tr->key_root % 12u)) % 12;
	if (degree < 0)
		degree += 12;
	return (mask >> degree) & 1u;
}

// A note moved by that many steps of the scale. (One that's out of the
// scale starts from the scale note below it.)
static inline int tgm_move_steps(const mp_transport* tr, int note, int steps)
{
	for (int d = 0; d < 12  &&  !tgm_in_scale(tr, note); d++)
		note--;
	for (; 0 < steps  &&  note < 127; steps--)
		for (int d = 0; d < 12  &&  note < 127; d++)
			if (tgm_in_scale(tr, ++note))
				break;
	for (; steps < 0  &&  0 < note; steps++)
		for (int d = 0; d < 12  &&  0 < note; d++)
			if (tgm_in_scale(tr, --note))
				break;
	return note;
}

#endif // TG_MIDI_H
