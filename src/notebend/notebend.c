//
//  notebend.c
//  Note Bend (MIDI FX): every note slides into its pitch. It sends pitch
//  bend to the track: each note starts bent away and glides home.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  From says where a note starts. Start: a fixed distance away, Start
//  semitones up or down (a scoop, or a fall into the note). Last Note: at
//  the pitch of the note before, so lines glide from note to note like a
//  portamento, whatever the instrument.
//
//  Time is how long the slide takes, and Curve bends its path: left gets
//  most of the way quickly, right hangs back and arrives late.
//
//  Range has to match the instrument's pitch bend range (2 semitones is the
//  usual default), or the slides come out the wrong size. A slide can't
//  start further away than Range.
//
//  Pitch bend moves the whole channel, so this is for one note at a time:
//  in a chord, every note takes the newest one's slide.
//
//  The bento applies what a MIDI FX sends at the start of the next block,
//  so the notes are held back one block (under 3 ms) for the bend to get
//  there first. Otherwise each note would start with a blip at its own
//  pitch.
//

#include "../tg_midi.h"

enum { kStart, kTime, kCurve, kFrom, kRange, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "start", "Start", -24.0f, 24.0f,   -2.0f, mp_unit_int,     mp_curve_linear },	// Semitones
	{ "time",  "Time",  5.0f,   2000.0f, 80.0f, mp_unit_ms,      mp_curve_exp },
	{ "curve", "Curve", -1.0f,  1.0f,    0.0f,  mp_unit_percent, mp_curve_linear },
	{ "from",  "From",  0.0f,   1.0f,    0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "range", "Range", 0.0f,   3.0f,    0.0f,  mp_unit_choice,  mp_curve_linear },
};

static const char* const k_from_names[] = { "Start", "Last Note" };
static const char* const k_range_names[] = { "2 st", "12 st", "24 st", "48 st" };
static const float k_ranges[] = { 2.0f, 12.0f, 24.0f, 48.0f };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_from_names, k_range_names };

#define kCenter	8192

typedef struct
{
	tgm_pool	pool;
	tgm_keys	keys;
	float		begin;			// Semitones away the slide started
	float		t;				// Seconds into it
	int			last;			// The note before, -1 for none
	int			sent;			// The bend last sent
	unsigned	sliding, chan;
	float		sample_rate;
} notebend_state;

static void notebend_reset(void* state)
{
	notebend_state* st = (notebend_state*)state;
	float sample_rate = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sample_rate;
	st->last = -1;
	st->sent = kCenter;
}

static void notebend_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Note Bend 1.0.0");
	((notebend_state*)state)->sample_rate = info->sample_rate;
	notebend_reset(state);
}

static void notebend_process(void* state, mp_note_block* blk)
{
	notebend_state* st = (notebend_state*)state;
	const float* p = blk->params;
	float bps = tgm_bps(blk->transport);
	float range = k_ranges[tgm_choice(p[kRange], 3u)];
	float one_block = (float)blk->frames * bps;
	unsigned at = 0, started = 0;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON)
			continue;

		// The note, one block late, so its bend is there before it
		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		tgm_add(&st->pool, one_block, src ? TGM_HELD : 0.25f, evt->note, evt->velocity, evt->channel, evt->flags, src);

		float begin = (tgm_choice(p[kFrom], 1u)  &&  0 <= st->last) ? (float)(st->last - (int)evt->note) : (float)tgm_int(p[kStart]);
		st->begin = tgm_clampf(begin, -range, range);
		st->t = 0.0f;
		st->sliding = 1;
		st->chan = evt->channel;
		st->last = evt->note;
		started = 1;
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);

	if (!st->sliding)
		return;
	// Where the slide is: 0 at its start, 1 home. (A note that started in
	// this block sounds from the next, so its slide starts there too.)
	float x = tgm_clampf(st->t / (p[kTime] * 0.001f), 0.0f, 1.0f);
	float curve = tgm_clampf(p[kCurve], -1.0f, 1.0f), bent = (0.0f < curve) ? x * x : 1.0f - (1.0f - x) * (1.0f - x);
	float y = x + (bent - x) * ((curve < 0.0f) ? -curve : curve);
	int value = kCenter + (int)(st->begin * (1.0f - y) / range * 8191.0f);
	if (1.0f <= x)
	{
		value = kCenter;
		st->sliding = 0;
	}
	if (value != st->sent  &&  mp_midi_out(blk, 0, st->chan, MP_MIDI_PITCH_BEND, 0, (unsigned)value))
		st->sent = value;
	else if (value != st->sent)
		st->sliding = 1;			// Couldn't send: try again next block
	if (!started)
		st->t += (float)blk->frames / ((0.0f < st->sample_rate) ? st->sample_rate : 48000.0f);
}

const mp_note_desc mp_notebend_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.notebend", "Note Bend", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(notebend_state),
	notebend_init, notebend_reset, notebend_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_MODULATION,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_notebend_desc);
