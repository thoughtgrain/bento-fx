//
//  ccmotion.c
//  CC Motion (MIDI FX): an LFO that sends a MIDI controller, pitch bend or
//  aftertouch to the track, in time with the song. Whatever the track has
//  mapped to that controller moves; on an external track it goes out over
//  MIDI. Notes pass straight through.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Dest picks what it sends: a controller (number CC), pitch bend, or
//  channel pressure. Shape, Rate, Depth and Center are the LFO: it swings
//  Depth either side of Center. S&H jumps to a new random value each cycle,
//  and Drift glides between them.
//
//  It follows the song's position, so the motion sits at the same place in
//  the bar every time. Retrig, a latching button, starts the cycle over on
//  every note instead, for a shape per note. One Shot, also latching, runs
//  the cycle once from each note and then holds where it ended: a Ramp
//  rises and stays up, a Saw falls and stays down (a swell, or a fade, per
//  note, at Rate).
//
//  Two shapes aren't LFOs at all: Note follows the pitch of the last note
//  played (middle C is Center, and two octaves either way reach the ends
//  of Depth), and Velocity how hard it was played. A filter that opens as
//  you play higher, or a decay that shortens as you hit harder. Rate does
//  nothing for those two.
//
//  It sends a value only when it changes, once a block at most (about 375
//  times a second), on the channel of the last note played.
//
//  It's careful about what it touches:
//
//  - Depth starts at 0, and at 0 it sends nothing, so loading it changes
//    nothing until you turn it up. Back at 0 it sends Center once and stops.
//  - Turning CC or Dest doesn't sweep. It goes quiet while the knob moves
//    and starts on the new number a third of a second after it stops, so the
//    numbers on the way (volume, 7, and expression, 11, among them) are
//    never sent.
//  - It can't send the channel mode messages (120-127: all sound off, reset
//    controllers, all notes off...), and it sends nothing on bank select
//    (32), data entry (6, 38) or the RPN controllers (96-101).
//

#include "../tg_midi.h"

enum { kDest, kCC, kShape, kRate, kDepth, kCenter, kRetrig, kOnce, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "dest",   "Dest",   0.0f, 2.0f,   0.0f, mp_unit_choice,  mp_curve_linear },
	{ "cc",     "CC",     1.0f, 119.0f, 1.0f, mp_unit_int,     mp_curve_linear },	// Mod wheel
	{ "shape",  "Shape",  0.0f, 8.0f,   0.0f, mp_unit_choice,  mp_curve_linear },
	{ "rate",   "Rate",   0.0f, 7.0f,   3.0f, mp_unit_choice,  mp_curve_linear },	// 1 bar
	{ "depth",  "Depth",  0.0f, 1.0f,   0.0f, mp_unit_percent, mp_curve_linear },	// Sends nothing until it's raised
	{ "center", "Center", 0.0f, 1.0f,   0.5f, mp_unit_percent, mp_curve_linear },
	{ "retrig", "Retrig", 0.0f, 1.0f,   0.0f, mp_unit_toggle,  mp_curve_linear },
	{ "once",   "One Shot", 0.0f, 1.0f, 0.0f, mp_unit_toggle,  mp_curve_linear },
};

static const char* const k_dest_names[] = { "CC", "Pitch Bend", "Pressure" };
static const char* const k_shape_names[] = { "Sine", "Triangle", "Ramp", "Saw", "Square", "S&H", "Drift", "Note", "Velocity" };
static const char* const k_rate_names[] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" };
static const float k_rate_beats[] = { 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f };
static const char* const* const k_choices[kParamCount] = { k_dest_names, 0, k_shape_names, k_rate_names, 0, 0, 0, 0 };
enum { dest_cc, dest_bend, dest_pressure };
enum { shape_sine, shape_tri, shape_ramp, shape_saw, shape_square, shape_sh, shape_drift, shape_note, shape_velocity };

#define kNoteMiddle	60.0f		// The Note shape: this note is Center ...
#define kNoteReach	24.0f		// ... and this many semitones either side reach the ends of Depth

typedef struct
{
	double		origin;			// Retrig: the beat the cycle started on
	int			cycle;			// The cycle the random values are for
	float		held, next;		// S&H and Drift: this cycle's value and the next's
	unsigned	seed;
	int			sent;			// The last value sent, -1 for none
	unsigned	sent_as;		// ... and what as (the destination and CC number)
	unsigned	chan;
	unsigned	target;			// What it sends to: the destination and CC number
	unsigned	asked;			// ... and what the knobs ask for, once they've settled
	unsigned	have_target;
	unsigned	wait;			// Frames until the knobs count as settled
	unsigned	settle;			// A third of a second, in frames
	unsigned	moving;			// It has sent something since Depth was last 0
	unsigned	last_note, last_vel;	// The Note and Velocity shapes: what was played last
	unsigned	shots;			// Notes so far (One Shot: a new random value for each)
	unsigned	started;		// A note has come
} ccmotion_state;

// Controllers that aren't for modulating: bank select, data entry, RPN and NRPN
static unsigned cc_reserved(unsigned cc)
{
	return cc == 6u  ||  cc == 32u  ||  cc == 38u  ||  (96u <= cc  &&  cc <= 101u)  ||  119u < cc;
}

static void ccmotion_reset(void* state)
{
	ccmotion_state* st = (ccmotion_state*)state;
	unsigned settle = st->settle;
	memset(st, 0, sizeof(*st));
	st->settle = settle;
	st->seed = 0x2545F491u;
	st->sent = -1;
	st->cycle = -0x7FFFFFFF;
	st->last_note = 60;
	st->last_vel = 64;
}

static void ccmotion_init(void* state, const mp_init_info* info)
{
	ccmotion_reset(state);
	((ccmotion_state*)state)->settle = (unsigned)(info->sample_rate / 3.0f);
}

// sin(2 pi x) for x in 0..1, near enough for a controller
static float sine1(float x)
{
	float y = 2.0f * x - 1.0f;
	y = 4.0f * y * (1.0f - ((y < 0.0f) ? -y : y));
	return -(0.225f * (y * ((y < 0.0f) ? -y : y) - y) + y);
}

static void ccmotion_process(void* state, mp_note_block* blk)
{
	ccmotion_state* st = (ccmotion_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		tgm_pass(blk, evt);
		if (evt->type == MP_NOTE_ON)
		{
			st->chan = evt->channel;
			st->last_note = evt->note;
			st->last_vel = evt->velocity;
			if (tgm_on(p[kRetrig])  ||  tgm_on(p[kOnce]))
				st->origin = tr->beat_pos + (double)tgm_offset(blk, evt) * tr->beats_per_sample;
			st->shots++;
			st->started = 1;
		}
	}

	// Where in its cycle, at the start of this block
	unsigned once = tgm_on(p[kOnce]);
	double turns = (tr->beat_pos - ((once  ||  tgm_on(p[kRetrig])) ? st->origin : 0.0)) / (double)k_rate_beats[tgm_choice(p[kRate], 7u)];
	int cycle = mp_floor_int(turns);
	float x = (float)(turns - (double)cycle);
	if (once)
	{
		// One cycle from the note, then it stays at the end (or, before
		// any note, waits at the start)
		cycle = (int)(st->shots & 0xFFFFu);
		x = (!st->started  ||  turns < 0.0) ? 0.0f : (1.0 <= turns) ? 1.0f : (float)turns;
	}
	if (cycle != st->cycle)
	{
		// A new cycle: Drift moves on to the next value, S&H jumps to it
		st->held = (cycle == st->cycle + 1) ? st->next : 2.0f * tgm_rnd(&st->seed) - 1.0f;
		st->next = 2.0f * tgm_rnd(&st->seed) - 1.0f;
		st->cycle = cycle;
	}

	float y;
	switch (tgm_choice(p[kShape], 8u))
	{
		case shape_sine:	y = sine1(x); break;
		case shape_tri:		y = (x < 0.5f) ? 4.0f * x - 1.0f : 3.0f - 4.0f * x; break;
		case shape_ramp:	y = 2.0f * x - 1.0f; break;
		case shape_saw:		y = 1.0f - 2.0f * x; break;
		case shape_square:	y = (x < 0.5f) ? 1.0f : -1.0f; break;
		case shape_note:	y = tgm_clampf(((float)st->last_note - kNoteMiddle) / kNoteReach, -1.0f, 1.0f); break;
		case shape_velocity:	y = (float)st->last_vel / 63.5f - 1.0f; break;
		case shape_sh:		y = st->held; break;
		default:			y = st->held + (st->next - st->held) * x * x * (3.0f - 2.0f * x); break;
	}
	float level = tgm_clampf(p[kCenter] + 0.5f * p[kDepth] * y, 0.0f, 1.0f);

	// Where to. A change of Dest or CC waits for the knob to rest, and
	// nothing is sent meanwhile, so the numbers on the way are left alone.
	unsigned want_dest = tgm_choice(p[kDest], 2u);
	unsigned want_cc = (unsigned)tgm_clampf(p[kCC] + 0.5f, 1.0f, 119.0f);
	unsigned want = (want_dest << 8) | ((want_dest == dest_cc) ? want_cc : 0u);
	if (!st->have_target)
	{
		st->target = st->asked = want;		// As loaded: nothing to wait for
		st->have_target = 1;
	}
	else if (want != st->asked)
	{
		st->asked = want;
		st->wait = st->settle;
	}
	if (st->wait)
	{
		st->wait = (blk->frames < st->wait) ? st->wait - blk->frames : 0;
		if (st->wait)
			return;
		st->target = st->asked;
	}
	unsigned dest = st->target >> 8, cc = st->target & 0xFFu;
	if (dest == dest_cc  &&  cc_reserved(cc))
		return;

	// Depth at 0: nothing, but for Center once if it had been moving
	unsigned still = (p[kDepth] <= 0.0f);
	if (still  &&  !st->moving)
		return;

	int value = (int)(level * ((dest == dest_bend) ? 16383.0f : 127.0f) + 0.5f);
	unsigned as = st->target | (st->chan << 16);
	if (value == st->sent  &&  as == st->sent_as)
	{
		st->moving = !still;
		return;
	}
	unsigned ok = (dest == dest_cc) ? mp_cc_out(blk, 0, st->chan, cc, (unsigned)value)
				: mp_midi_out(blk, 0, st->chan, (dest == dest_bend) ? MP_MIDI_PITCH_BEND : MP_MIDI_CHANNEL_PRESSURE, 0, (unsigned)value);
	if (ok)
	{
		st->sent = value;
		st->sent_as = as;
		st->moving = !still;
	}
}

const mp_note_desc mp_ccmotion_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.ccmotion", "CC Motion", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	sizeof(ccmotion_state),
	ccmotion_init, ccmotion_reset, ccmotion_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_MODULATION,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_ccmotion_desc);
