// note.c: run a MIDI FX on the desktop, as the bento would.
//
// Build (fx.py does this): cc -O1 -g -fsanitize=address,undefined -I <sdk>/include
//                             -DPLUGIN='"src/x/x.c"' -DDESC=mp_x_desc note.c -lm
//
// note run [key=value ...] [in=60@0:0.5,64@1:0.25] [set=key:value@beat,...] [beats=8] [stop=1] [root=2] [mask=0xAB5]
//   Plays the notes in `in` (note@beat:length, in beats; s60@0:0.5 comes
//   from the sequencer instead of being played, 60v40@0:0.5 has velocity 40) at 120 BPM and
//   prints what comes out, a line an event, with its time in beats:
//     1.5000 on 60 100 0      (note, velocity, channel)
//     1.7500 off 60
//     2.0000 cc 1 64          bend 8192          press 30
//   set changes a control at a beat (a button press, say). stop=1 leaves
//   the transport stopped (the clock still runs).
//
//   touch=40@1,0@2 sends channel pressure (to a plugin that takes it).
//
// note fuzz seed blocks [key=value ...]
//   Random playing (some notes played, some from the sequencer), controls, buttons, tempo, key and block sizes, with the
//   transport starting, stopping and jumping. Every note out must be valid,
//   every note-off must be for a note that's on, and no note may be turned on
//   twice. Then everything is let go, the buttons go back to their defaults
//   (and any key=value given is set: a latch's way to let go, say), the
//   transport stops, and after 40 seconds nothing may be left on.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include PLUGIN

static const mp_note_desc* d = &DESC;
static void* g_state;
static float g_params[MP_MAX_DECLARED_PARAMS];
static mp_transport g_tr;
static int g_on[16][128];
static long g_ons, g_offs, g_bad;

static unsigned fz_seed = 1;
static unsigned fz_rnd(void) { fz_seed ^= fz_seed << 13; fz_seed ^= fz_seed >> 17; fz_seed ^= fz_seed << 5; return fz_seed; }

static int param_index(const char* key)
{
	for (unsigned i = 0; i < d->param_count; i++)
		if (!strcmp(d->params[i].key, key))
			return (int)i;
	fprintf(stderr, "no control with key %s\n", key);
	exit(2);
}

static int by_offset(const void* a, const void* b)
{
	const mp_note_evt* x = (const mp_note_evt*)a;
	const mp_note_evt* y = (const mp_note_evt*)b;
	if (x->offset != y->offset)
		return (int)x->offset - (int)y->offset;
	return (int)x->type - (int)y->type;			// Offs first
}

// One block. Returns the events out, sorted as the host would; print != 0 lists them.
// Channel pressure to hand the plugin in the next block (if it takes it)
static mp_midi_evt g_midi_in[4];
static unsigned g_midi_in_count;

static void block(mp_note_evt* in, unsigned in_count, unsigned frames, double sample_beats, int print, const char* what)
{
	mp_note_evt out[MP_MAX_NOTES_OUT + 8];
	mp_cc_evt cc[MP_MAX_CCS + 8];
	mp_midi_evt midi[MP_MAX_MIDI + 8];
	mp_note_block blk;
	memset(&blk, 0, sizeof(blk));
	qsort(in, in_count, sizeof(*in), by_offset);
	blk.in = in; blk.in_count = in_count;
	blk.out = out; blk.out_max = MP_MAX_NOTES_OUT;
	blk.frames = frames; blk.params = g_params; blk.params_changed = 0xFFFFFFFFu; blk.transport = &g_tr;
	blk.cc_out = cc; blk.cc_out_max = MP_MAX_CCS;
	blk.midi_out = midi; blk.midi_out_max = MP_MAX_MIDI;
	if (d->midi_in & (1u << MP_MIDI_CHANNEL_PRESSURE))
		blk.midi_in = g_midi_in, blk.midi_in_count = g_midi_in_count;
	g_midi_in_count = 0;
	d->process(g_state, &blk);

	if (blk.out_max < blk.out_count  ||  blk.cc_out_max < blk.cc_out_count  ||  blk.midi_out_max < blk.midi_out_count)
	{
		printf("BAD %s: more events out than the block holds\n", what);
		g_bad++;
		return;
	}
	qsort(out, blk.out_count, sizeof(*out), by_offset);
	for (unsigned i = 0; i < blk.out_count; i++)
	{
		const mp_note_evt* e = &out[i];
		double t = g_tr.beat_pos + (double)e->offset * sample_beats;
		if (frames <= e->offset  ||  127 < e->note  ||  15 < e->channel  ||  1 < e->type  ||  (e->type == MP_NOTE_ON  &&  (e->velocity < 1  ||  127 < e->velocity)))
		{
			printf("BAD %s: event out of range (offset %u note %u vel %u)\n", what, e->offset, e->note, e->velocity);
			g_bad++;
			continue;
		}
		if (e->type == MP_NOTE_ON)
		{
			if (g_on[e->channel][e->note])
			{
				printf("BAD %s: note %u turned on twice at %.3f\n", what, e->note, t);
				g_bad++;
			}
			g_on[e->channel][e->note] = 1;
			g_ons++;
			if (print)
				printf("%.4f on %u %u %u\n", t, e->note, e->velocity, e->channel);
		}
		else
		{
			if (!g_on[e->channel][e->note])
			{
				printf("BAD %s: note-off for note %u, which isn't on, at %.3f\n", what, e->note, t);
				g_bad++;
			}
			g_on[e->channel][e->note] = 0;
			g_offs++;
			if (print)
				printf("%.4f off %u\n", t, e->note);
		}
	}
	for (unsigned i = 0; print  &&  i < blk.cc_out_count; i++)
		printf("%.4f cc %u %u\n", g_tr.beat_pos, cc[i].cc, cc[i].value);
	for (unsigned i = 0; i < blk.midi_out_count; i++)
	{
		if ((midi[i].type == MP_MIDI_PITCH_BEND ? 16383 : 127) < midi[i].value)
		{
			printf("BAD %s: bend or pressure out of range\n", what);
			g_bad++;
		}
		if (print)
			printf("%.4f %s %u\n", g_tr.beat_pos, midi[i].type == MP_MIDI_PITCH_BEND ? "bend" : "press", midi[i].value);
	}
	g_tr.clock_jumped = 0;
	g_tr.beat_pos += (double)frames * sample_beats;
}

static long left_on(void)
{
	long n = 0;
	for (int c = 0; c < 16; c++)
		for (int k = 0; k < 128; k++)
			n += g_on[c][k];
	return n;
}

static void start(void)
{
	g_state = calloc(1, d->state_bytes + 16);
	mp_init_info info = { 48000.0f, NULL, 0, NULL };
	d->init(g_state, &info);
	for (unsigned i = 0; i < d->param_count; i++)
		g_params[i] = d->params[i].def;
	memset(&g_tr, 0, sizeof(g_tr));
	g_tr.sample_rate = 48000.0f;
	g_tr.tempo_bpm = 120.0f;
	g_tr.playing = 1;
	g_tr.state = MP_TRANSPORT_PLAYING;
	g_tr.beats_per_sample = 120.0 / (60.0 * 48000.0);
	g_tr.beats_per_bar = 4;
	g_tr.clock_jumped = 1;
	g_tr.swing = 0.5f;
}

static int run(int argc, char** argv)
{
	struct { double at, len; int note, vel, flags; int sent_on, sent_off; } notes[128];
	struct { double at; int param; float value; int done; } sets[96];
	struct { double at; int value; int done; } presses[32];
	int press_count = 0;
	int note_count = 0, set_count = 0;
	double beats = 8.0;
	start();
	for (int a = 2; a < argc; a++)
	{
		char* eq = strchr(argv[a], '=');
		if (!eq)
			return 2;
		*eq = 0;
		if (!strcmp(argv[a], "beats"))
			beats = atof(eq + 1);
		else if (!strcmp(argv[a], "stop"))
			g_tr.playing = !atoi(eq + 1), g_tr.state = g_tr.playing ? MP_TRANSPORT_PLAYING : MP_TRANSPORT_STOPPED;
		else if (!strcmp(argv[a], "root"))
			g_tr.key_root = (unsigned)atoi(eq + 1);
		else if (!strcmp(argv[a], "mask"))
			g_tr.scale_mask = (unsigned)strtoul(eq + 1, NULL, 0);
		else if (!strcmp(argv[a], "in"))
			for (char* t = strtok(eq + 1, ","); t  &&  note_count < 128; t = strtok(NULL, ","))
			{
				char* at = strchr(t, '@');
				char* len = at ? strchr(at, ':') : NULL;
				char* vel = strchr(t, 'v');
				notes[note_count].flags = (*t == 's') ? 0 : MP_NOTE_PERFORMED;
				notes[note_count].note = atoi(t + (*t == 's'));
				notes[note_count].vel = (vel  &&  (!at  ||  vel < at)) ? atoi(vel + 1) : 100;
				notes[note_count].at = at ? atof(at + 1) : 0.0;
				notes[note_count].len = len ? atof(len + 1) : 0.25;
				notes[note_count].sent_on = notes[note_count].sent_off = 0;
				note_count++;
			}
		else if (!strcmp(argv[a], "touch"))			// touch=value@beat,...: channel pressure in
			for (char* t = strtok(eq + 1, ","); t  &&  press_count < 32; t = strtok(NULL, ","))
			{
				char* at = strchr(t, '@');
				presses[press_count].value = atoi(t);
				presses[press_count].at = at ? atof(at + 1) : 0.0;
				presses[press_count++].done = 0;
			}
		else if (!strcmp(argv[a], "set"))
			for (char* t = strtok(eq + 1, ","); t  &&  set_count < 96; t = strtok(NULL, ","))
			{
				char* colon = strchr(t, ':');
				char* at = colon ? strchr(colon, '@') : NULL;
				if (!colon  ||  !at)
					return 2;
				*colon = 0;
				sets[set_count].param = param_index(t);
				sets[set_count].value = (float)atof(colon + 1);
				sets[set_count].at = atof(at + 1);
				sets[set_count].done = 0;
				set_count++;
			}
		else
			g_params[param_index(argv[a])] = (float)atof(eq + 1);
	}

	const double sb = g_tr.beats_per_sample;
	while (g_tr.beat_pos < beats)
	{
		double end = g_tr.beat_pos + 128.0 * sb;
		for (int s = 0; s < set_count; s++)
			if (!sets[s].done  &&  sets[s].at < end)
				g_params[sets[s].param] = sets[s].value, sets[s].done = 1;
		mp_note_evt in[32];
		unsigned in_count = 0;
		for (int n = 0; n < note_count  &&  in_count < 30; n++)
		{
			if (!notes[n].sent_on  &&  notes[n].at < end)
			{
				double off = (notes[n].at - g_tr.beat_pos) / sb;
				in[in_count++] = (mp_note_evt){ (unsigned short)(off < 0 ? 0 : off), MP_NOTE_ON, 0, (unsigned char)notes[n].note, (unsigned char)notes[n].vel, (unsigned char)notes[n].flags, 0 };
				notes[n].sent_on = 1;
			}
			if (notes[n].sent_on  &&  !notes[n].sent_off  &&  notes[n].at + notes[n].len < end)
			{
				double off = (notes[n].at + notes[n].len - g_tr.beat_pos) / sb;
				in[in_count++] = (mp_note_evt){ (unsigned short)(off < 0 ? 0 : off), MP_NOTE_OFF, 0, (unsigned char)notes[n].note, 0, (unsigned char)notes[n].flags, 0 };
				notes[n].sent_off = 1;
			}
		}
		for (int s = 0; s < press_count; s++)
			if (!presses[s].done  &&  presses[s].at < g_tr.beat_pos + 128.0 * sb)
			{
				g_midi_in[0] = (mp_midi_evt){ 0, 0, MP_MIDI_CHANNEL_PRESSURE, 0, 0, (unsigned short)presses[s].value };
				g_midi_in_count = 1;
				presses[s].done = 1;
			}
		block(in, in_count, 128, sb, 1, "run");
	}
	if (g_bad)
		printf("BAD: %ld problem(s)\n", g_bad);
	return g_bad ? 1 : 0;
}

static int fuzz(int argc, char** argv)
{
	if (argc < 4)
		return 2;
	unsigned seed = (unsigned)atoi(argv[2]);
	long blocks = atol(argv[3]);
	fz_seed = seed * 2654435761u + 1u;
	start();
	g_tr.scale_mask = 0xAB5;
	int held[10] = { 0 }, played[10] = { 0 };

	for (long b = 0; b < blocks  &&  g_bad < 5; b++)
	{
		unsigned frames = (fz_rnd() % 6 == 0) ? 1 + fz_rnd() % 256 : 128;
		if (fz_rnd() % 60 == 0)
			for (unsigned i = 0; i < d->param_count; i++)
			{
				const mp_param_desc* q = &d->params[i];
				g_params[i] = q->min + (q->max - q->min) * (float)(fz_rnd() % 1001) / 1000.0f;
				if (q->unit == mp_unit_choice  ||  q->unit == mp_unit_int  ||  q->unit == mp_unit_button  ||  q->unit == mp_unit_toggle)
					g_params[i] = (float)(int)(g_params[i] + 0.5f);
			}
		if (fz_rnd() % 40 == 0)
		{
			unsigned i = fz_rnd() % d->param_count;
			if (d->params[i].unit == mp_unit_button  ||  d->params[i].unit == mp_unit_toggle)
				g_params[i] = (float)(fz_rnd() & 1);
		}
		if (fz_rnd() % 700 == 0)
		{
			g_tr.tempo_bpm = (fz_rnd() % 12 == 0) ? 20.0f : 40.0f + (float)(fz_rnd() % 260);
			g_tr.beats_per_sample = g_tr.tempo_bpm / (60.0 * 48000.0);
		}
		if (fz_rnd() % 900 == 0)
		{
			g_tr.playing ^= 1;
			g_tr.state = g_tr.playing ? MP_TRANSPORT_PLAYING : MP_TRANSPORT_STOPPED;
			if (g_tr.playing)
				g_tr.beat_pos = 0.0, g_tr.clock_jumped = 1;
		}
		if (fz_rnd() % 1500 == 0)
			g_tr.beat_pos = (double)(fz_rnd() % 4000) * 0.25, g_tr.clock_jumped = 1;		// A locate
		if (fz_rnd() % 800 == 0)
			g_tr.key_root = fz_rnd() % 14, g_tr.scale_mask = (fz_rnd() % 5 == 0) ? 0 : (fz_rnd() & 0xFFF);

		mp_note_evt in[16];
		unsigned in_count = 0, events = (fz_rnd() % 3 == 0) ? 1 + fz_rnd() % 2 : 0, used = 0;
		if (b % 500 == 0)
			events = 6;
		for (unsigned e = 0; e < events; e++)
		{
			unsigned slot = fz_rnd() % 10;
			if (used & (1u << slot))
				continue;
			used |= 1u << slot;
			unsigned offset = fz_rnd() % frames;
			if (!held[slot])
			{
				// (No two slots on the same note: the input never plays a note twice)
				// (nor one that was let go in this same block)
				int note = 30 + (int)(fz_rnd() % 70), clash = 0;
				for (int s = 0; s < 10; s++)
					clash |= (held[s] == note);
				for (unsigned k = 0; k < in_count; k++)
					clash |= (in[k].note == note);
				if (clash)
					continue;
				held[slot] = note;
				played[slot] = (int)(fz_rnd() & 1) * MP_NOTE_PERFORMED;
				in[in_count++] = (mp_note_evt){ (unsigned short)offset, MP_NOTE_ON, 0, (unsigned char)note, (unsigned char)(1 + fz_rnd() % 127), (unsigned char)played[slot], 0 };
			}
			else
			{
				in[in_count++] = (mp_note_evt){ (unsigned short)offset, MP_NOTE_OFF, 0, (unsigned char)held[slot], 0, (unsigned char)played[slot], 0 };
				held[slot] = 0;
			}
		}
		if (fz_rnd() % 150 == 0)
		{
			g_midi_in[0] = (mp_midi_evt){ 0, 0, MP_MIDI_CHANNEL_PRESSURE, 0, 0, (unsigned short)((fz_rnd() % 3 == 0) ? 0 : fz_rnd() % 128) };
			g_midi_in_count = 1;
		}
		block(in, in_count, frames, g_tr.beats_per_sample, 0, "fuzz");
	}

	// Let go, buttons to their defaults, stop, and wait
	for (unsigned i = 0; i < d->param_count; i++)
		if (d->params[i].unit == mp_unit_button  ||  d->params[i].unit == mp_unit_toggle)
			g_params[i] = d->params[i].def;
	for (int a = 4; a < argc; a++)
	{
		char* eq = strchr(argv[a], '=');
		if (!eq)
			return 2;
		*eq = 0;
		g_params[param_index(argv[a])] = (float)atof(eq + 1);
	}
	mp_note_evt in[16];
	unsigned in_count = 0;
	for (int s = 0; s < 10; s++)
		if (held[s])
			in[in_count++] = (mp_note_evt){ 0, MP_NOTE_OFF, 0, (unsigned char)held[s], 0, (unsigned char)played[s], 0 };
	g_tr.playing = 0;
	g_tr.state = MP_TRANSPORT_STOPPED;
	g_tr.tempo_bpm = 120.0f;
	g_tr.beats_per_sample = 120.0 / (60.0 * 48000.0);
	g_midi_in[0] = (mp_midi_evt){ 0, 0, MP_MIDI_CHANNEL_PRESSURE, 0, 0, 0 };		// ... and the pressure comes off
	g_midi_in_count = 1;
	block(in, in_count, 128, g_tr.beats_per_sample, 0, "release");
	for (int b = 0; b < 15000; b++)
		block(in, 0, 128, g_tr.beats_per_sample, 0, "after");
	long left = left_on();
	if (left)
		printf("BAD: %ld note(s) left on 40 s after everything was let go\n", left), g_bad++;
	printf("%s (%ld on, %ld off)\n", g_bad ? "FAILED" : "ok", g_ons, g_offs);
	return g_bad ? 1 : 0;
}

int main(int argc, char** argv)
{
	if (2 <= argc  &&  !strcmp(argv[1], "run"))
		return run(argc, argv);
	if (2 <= argc  &&  !strcmp(argv[1], "fuzz"))
		return fuzz(argc, argv);
	fprintf(stderr, "usage: note run [key=value ...] [in=60@0:0.5,...] [set=key:value@beat,...] [beats=8] [stop=1] [root=N] [mask=0x...]\n       note fuzz seed blocks\n");
	return 2;
}
