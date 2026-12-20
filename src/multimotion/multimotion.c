//
//  multimotion.c
//  Multi Motion (MIDI FX): four LFOs at once, each sending its own MIDI
//  controller in time with the song. CC Motion moves one thing; this moves
//  four, each at its own speed and in its own shape. Notes pass straight
//  through.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Each lane has a controller number (CC), a Shape, a Rate, a Depth and a
//  Center: it swings Depth either side of Center. Whatever the track has
//  mapped to that controller moves. Set the lanes to different lengths (1
//  bar, 2 bars, 1/2...) and the four together take a long time to repeat.
//
//  Two shapes aren't LFOs: Note follows the pitch of the last note played
//  (middle C is Center; two octaves either way reach the ends of Depth),
//  and Velocity how hard it was played.
//
//  Amount scales all four Depths at once: it's the one control to ride, and
//  at 0 everything rests at its Center. Retrig, a latching button, starts
//  every lane's cycle over on each note; One Shot, also latching, runs each
//  cycle once per note and holds where it ended.
//
//  It's as careful as CC Motion about what it touches, lane by lane:
//
//  - Every Depth starts at 0, and a lane at 0 sends nothing, so loading it
//    changes nothing until you turn one up. Back at 0 a lane sends its
//    Center once and stops.
//  - Turning a lane's CC doesn't sweep: the lane goes quiet while the knob
//    moves and starts on the new number a third of a second after it stops.
//  - It can't send the channel mode messages (120-127), and sends nothing
//    on bank select (32), data entry (6, 38) or the RPN controllers
//    (96-101).
//  - Two lanes on the same number would fight, so only the lower-numbered
//    lane sends.
//
//  Each lane sends a value only when it changes, once a block at most, on
//  the channel of the last note played.
//

#include "../tg_midi.h"

#define kLanes	4u
// (Amount first, then the lanes: a lane's controls are at p + lane * kLaneParams + these)
enum { kAmount, kCC1, kShape1, kRate1, kDepth1, kCenter1, kLaneParams = 5,
	   kRetrig = 1 + kLanes * kLaneParams, kOnce, kParamCount };

#define LANE(n, cc, shape, rate) \
	{ "cc" #n,     "CC " #n,     1.0f, 119.0f, cc,    mp_unit_int,     mp_curve_linear }, \
	{ "shape" #n,  "Shape " #n,  0.0f, 8.0f,   shape, mp_unit_choice,  mp_curve_linear }, \
	{ "rate" #n,   "Rate " #n,   0.0f, 7.0f,   rate,  mp_unit_choice,  mp_curve_linear }, \
	{ "depth" #n,  "Depth " #n,  0.0f, 1.0f,   0.0f,  mp_unit_percent, mp_curve_linear }, \
	{ "center" #n, "Center " #n, 0.0f, 1.0f,   0.5f,  mp_unit_percent, mp_curve_linear }

static const mp_param_desc k_params[kParamCount] =
{
	{ "amount", "Amount",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	LANE(1, 1.0f,  0.0f, 3.0f),		// Mod wheel: a sine over 1 bar
	LANE(2, 74.0f, 1.0f, 2.0f),		// 74 (by custom, brightness): a triangle over 2 bars
	LANE(3, 71.0f, 6.0f, 1.0f),		// 71 (by custom, resonance): a drift over 4 bars
	LANE(4, 10.0f, 5.0f, 5.0f),		// 10 (pan): a new value every beat
	{ "retrig", "Retrig",   0.0f, 1.0f, 0.0f, mp_unit_toggle,  mp_curve_linear },
	{ "once",   "One Shot", 0.0f, 1.0f, 0.0f, mp_unit_toggle,  mp_curve_linear },
};

static const char* const k_shape_names[] = { "Sine", "Triangle", "Ramp", "Saw", "Square", "S&H", "Drift", "Note", "Velocity" };
static const char* const k_rate_names[] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" };
static const float k_rate_beats[] = { 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f };
#define LANE_CHOICES	0, k_shape_names, k_rate_names, 0, 0
static const char* const* const k_choices[kParamCount] = { 0, LANE_CHOICES, LANE_CHOICES, LANE_CHOICES, LANE_CHOICES, 0, 0 };
enum { shape_sine, shape_tri, shape_ramp, shape_saw, shape_square, shape_sh, shape_drift, shape_note, shape_velocity };

#define kNoteMiddle	60.0f		// The Note shape: this note is Center ...
#define kNoteReach	24.0f		// ... and this many semitones either side reach the ends of Depth

typedef struct
{
	int			cycle;			// The cycle the random values are for
	float		held, next;		// S&H and Drift: this cycle's value and the next's
	int			sent;			// The last value sent, -1 for none
	unsigned	sent_as;		// ... and what as (the CC number and channel)
	unsigned	target;			// The CC number it sends to
	unsigned	asked;			// ... and the one its knob asks for, once it's settled
	unsigned	wait;			// Frames until the knob counts as settled
	unsigned char	have_target, moving;
} lane;

typedef struct
{
	lane		lanes[kLanes];
	double		origin;			// Retrig: the beat the cycles started on
	unsigned	seed;
	unsigned	chan;
	unsigned	settle;			// A third of a second, in frames
	unsigned	last_note, last_vel;	// The Note and Velocity shapes: what was played last
	unsigned	shots;			// Notes so far (One Shot: new random values for each)
	unsigned	started;		// A note has come
} multimotion_state;

// Controllers that aren't for modulating: bank select, data entry, RPN and NRPN
static unsigned cc_reserved(unsigned cc)
{
	return cc == 6u  ||  cc == 32u  ||  cc == 38u  ||  (96u <= cc  &&  cc <= 101u)  ||  119u < cc;
}

static void multimotion_reset(void* state)
{
	multimotion_state* st = (multimotion_state*)state;
	unsigned settle = st->settle;
	memset(st, 0, sizeof(*st));
	st->settle = settle;
	st->seed = 0x2545F491u;
	st->last_note = 60;
	st->last_vel = 64;
	for (unsigned i = 0; i < kLanes; i++)
	{
		st->lanes[i].sent = -1;
		st->lanes[i].cycle = -0x7FFFFFFF;
	}
}

static void multimotion_init(void* state, const mp_init_info* info)
{
	multimotion_reset(state);
	((multimotion_state*)state)->settle = (unsigned)(info->sample_rate / 3.0f);
}

// sin(2 pi x) for x in 0..1, near enough for a controller
static float sine1(float x)
{
	float y = 2.0f * x - 1.0f;
	y = 4.0f * y * (1.0f - ((y < 0.0f) ? -y : y));
	return -(0.225f * (y * ((y < 0.0f) ? -y : y) - y) + y);
}

static void multimotion_process(void* state, mp_note_block* blk)
{
	multimotion_state* st = (multimotion_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	unsigned once = tgm_on(p[kOnce]), retrig = once  ||  tgm_on(p[kRetrig]);

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		tgm_pass(blk, evt);
		if (evt->type == MP_NOTE_ON)
		{
			st->chan = evt->channel;
			st->last_note = evt->note;
			st->last_vel = evt->velocity;
			if (retrig)
				st->origin = tr->beat_pos + (double)tgm_offset(blk, evt) * tr->beats_per_sample;
			st->shots++;
			st->started = 1;
		}
	}

	float amount = tgm_clampf(p[kAmount], 0.0f, 1.0f);
	unsigned busy[kLanes];			// The numbers the lanes before this one are sending on

	for (unsigned i = 0; i < kLanes; i++)
	{
		lane* l = &st->lanes[i];
		const float* q = p + i * kLaneParams;
		busy[i] = 0;

		// Where in its cycle, at the start of this block
		double turns = (tr->beat_pos - (retrig ? st->origin : 0.0)) / (double)k_rate_beats[tgm_choice(q[kRate1], 7u)];
		int cycle = mp_floor_int(turns);
		float x = (float)(turns - (double)cycle);
		if (once)
		{
			// One cycle from the note, then it stays at the end (or, before
			// any note, waits at the start)
			cycle = (int)(st->shots & 0xFFFFu);
			x = (!st->started  ||  turns < 0.0) ? 0.0f : (1.0 <= turns) ? 1.0f : (float)turns;
		}
		if (cycle != l->cycle)
		{
			// A new cycle: Drift moves on to the next value, S&H jumps to it
			l->held = (cycle == l->cycle + 1) ? l->next : 2.0f * tgm_rnd(&st->seed) - 1.0f;
			l->next = 2.0f * tgm_rnd(&st->seed) - 1.0f;
			l->cycle = cycle;
		}

		float y;
		switch (tgm_choice(q[kShape1], 8u))
		{
			case shape_sine:	y = sine1(x); break;
			case shape_tri:		y = (x < 0.5f) ? 4.0f * x - 1.0f : 3.0f - 4.0f * x; break;
			case shape_ramp:	y = 2.0f * x - 1.0f; break;
			case shape_saw:		y = 1.0f - 2.0f * x; break;
			case shape_square:	y = (x < 0.5f) ? 1.0f : -1.0f; break;
			case shape_note:	y = tgm_clampf(((float)st->last_note - kNoteMiddle) / kNoteReach, -1.0f, 1.0f); break;
			case shape_velocity:	y = (float)st->last_vel / 63.5f - 1.0f; break;
			case shape_sh:		y = l->held; break;
			default:			y = l->held + (l->next - l->held) * x * x * (3.0f - 2.0f * x); break;
		}
		float depth = tgm_clampf(q[kDepth1], 0.0f, 1.0f) * amount;
		float level = tgm_clampf(q[kCenter1] + 0.5f * depth * y, 0.0f, 1.0f);

		// Where to. A change of CC waits for the knob to rest, and nothing
		// is sent meanwhile, so the numbers on the way are left alone.
		unsigned want = (unsigned)tgm_clampf(q[kCC1] + 0.5f, 1.0f, 119.0f);
		if (!l->have_target)
		{
			l->target = l->asked = want;		// As loaded: nothing to wait for
			l->have_target = 1;
		}
		else if (want != l->asked)
		{
			l->asked = want;
			l->wait = st->settle;
		}
		if (l->wait)
		{
			l->wait = (blk->frames < l->wait) ? l->wait - blk->frames : 0;
			if (l->wait)
				continue;
			l->target = l->asked;
		}
		unsigned cc = l->target;
		if (cc_reserved(cc))
			continue;

		// Depth at 0: nothing, but for Center once if it had been moving
		unsigned still = (depth <= 0.0f);
		if (still  &&  !l->moving)
			continue;

		// A lower lane has this number: it's theirs
		unsigned taken = 0;
		for (unsigned j = 0; j < i; j++)
			taken |= (busy[j] == cc);
		if (taken)
			continue;
		busy[i] = cc;

		int value = (int)(level * 127.0f + 0.5f);
		unsigned as = cc | (st->chan << 16);
		if (value == l->sent  &&  as == l->sent_as)
		{
			l->moving = !still;
			continue;
		}
		if (mp_cc_out(blk, 0, st->chan, cc, (unsigned)value))
		{
			l->sent = value;
			l->sent_as = as;
			l->moving = !still;
		}
	}
}

const mp_note_desc mp_multimotion_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.multimotion", "Multi Motion", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	sizeof(multimotion_state),
	multimotion_init, multimotion_reset, multimotion_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_MODULATION,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_multimotion_desc);
