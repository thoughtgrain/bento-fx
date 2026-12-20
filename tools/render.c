// render.c: run a plugin over raw audio on the desktop, as the bento would.
//
// Build (fx.py does this): cc -O2 -I <sdk>/include -DPLUGIN='"src/x/x.c"' -DDESC=mp_x_desc render.c -lm
// Run:   render in.raw out.raw [key=value ...] [notes=60,64,67] [release=2.5] [root=2 mask=0xAB5]
//        (in notes, +64@1 adds a note without ending the last, for a chord, and -64@2 ends one)
//
//   in.raw, out.raw   interleaved stereo float32 at 48 kHz
//   key=value         a control by its key, in its own units (Hz, ms, dB, 0..1 for %)
//   key@s=value       the same, changed s seconds in (up to 16 of these)
//   notes=a,b,c       note-ons, one every half second from the start (inserts get notes);
//                     or a@s,b@s for notes at given seconds
//   release=s         the Live FX pad is let go at s seconds (tails ring out after it)
//
// The transport plays at 120 BPM from bar 1.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include PLUGIN

int main(int argc, char** argv)
{
	if (argc < 3)
	{
		fprintf(stderr, "usage: render in.raw out.raw [key=value ...] [notes=a,b] [release=s]\n");
		return 2;
	}
	const mp_fx_desc* d = &DESC;
	static unsigned char state[MP_MAX_STATE_BYTES] __attribute__((aligned(8)));
	void* buf = malloc(d->buffer_bytes ? d->buffer_bytes : 4);
	memset(buf, 0xFF, d->buffer_bytes);					// Garbage, like the device
	mp_init_info info = { 48000.0f, buf, d->buffer_bytes, NULL };
	d->init(state, &info);

	float pr[32];
	for (unsigned i = 0; i < d->param_count; i++)
		pr[i] = d->params[i].def;
	float release = -1.0f;
	unsigned key_root = 0, key_mask = 0;		// The project's key: root=N mask=0xAB5 (C major); none is chromatic
	int notes[64], note_kind[64], note_count = 0;		// kind: 0 a note that ends the one before, 1 a note added (+60), 2 a note-off (-60)
	long note_at[64];
	struct { unsigned param; long frame; float value; } later[16];
	int later_count = 0;
	for (int a = 3; a < argc; a++)
	{
		char* eq = strchr(argv[a], '=');
		if (!eq)
		{
			fprintf(stderr, "bad argument %s\n", argv[a]);
			return 2;
		}
		*eq = 0;
		if (!strcmp(argv[a], "release"))
			release = (float)atof(eq + 1);
		else if (!strcmp(argv[a], "root"))
			key_root = (unsigned)atoi(eq + 1);
		else if (!strcmp(argv[a], "mask"))
			key_mask = (unsigned)strtoul(eq + 1, NULL, 0);
		else if (!strcmp(argv[a], "notes"))
		{
			for (char* t = strtok(eq + 1, ","); t && note_count < 64; t = strtok(NULL, ","))
			{
				char* at = strchr(t, '@');
				note_at[note_count] = at ? (long)(atof(at + 1) * 48000.0) : (long)note_count * 24000;
				note_kind[note_count] = (*t == '+') ? 1 : (*t == '-') ? 2 : 0;
				notes[note_count] = atoi(t + (note_kind[note_count] != 0));
				note_count++;
			}
		}
		else
		{
			char* at = strchr(eq + 1, '@');		// key=value@seconds: the time is in the value
			long frame = -1;
			if (at)
			{
				*at = 0;
				frame = (long)(atof(at + 1) * 48000.0);
			}
			int found = 0;
			for (unsigned i = 0; i < d->param_count; i++)
				if (!strcmp(d->params[i].key, argv[a]))
				{
					if (frame < 0)
						pr[i] = (float)atof(eq + 1);
					else if (later_count < 16)
					{
						later[later_count].param = i;
						later[later_count].frame = frame;
						later[later_count++].value = (float)atof(eq + 1);
					}
					found = 1;
				}
			if (!found)
			{
				fprintf(stderr, "no control with key %s\n", argv[a]);
				return 2;
			}
		}
	}

	FILE* f = fopen(argv[1], "rb");
	if (!f)
	{
		fprintf(stderr, "can't open %s\n", argv[1]);
		return 1;
	}
	fseek(f, 0, SEEK_END);
	long n = ftell(f) / 8;
	fseek(f, 0, SEEK_SET);
	float* x = malloc((size_t)n * 8);
	if (fread(x, 8, (size_t)n, f) != (size_t)n)
		return 1;
	fclose(f);
	float* l = malloc((size_t)n * 4);
	float* r = malloc((size_t)n * 4);
	for (long i = 0; i < n; i++)
	{
		l[i] = x[2 * i];
		r[i] = x[2 * i + 1];
	}

	mp_transport tr = { 48000.0f, 120.0f, 0, 1 };
	tr.key_root = key_root;
	tr.scale_mask = key_mask;
	tr.beats_per_sample = 2.0 / 48000.0;
	double beats = 0.0;
	long next_note = 0;
	int playing = -1;
	for (long p = 0; p < n; p += 128)
	{
		unsigned frames = (unsigned)((n - p) < 128 ? (n - p) : 128);
		for (int k = 0; k < later_count; k++)
			if (later[k].frame <= p  &&  p < later[k].frame + 128)
				pr[later[k].param] = later[k].value;
		tr.song_ticks = (unsigned long long)(beats * MP_TICKS_PER_BEAT);
		tr.beat_pos = beats;
		mp_note_evt ev[16];
		unsigned evn = 0;
		while (next_note < note_count  &&  note_at[next_note] < p + frames  &&  evn < 14u)
		{
			long at = (note_at[next_note] < p) ? p : note_at[next_note];
			int kind = note_kind[next_note];
			if (kind == 2)
				ev[evn++] = (mp_note_evt){ (unsigned short)(at - p), MP_NOTE_OFF, 0, (unsigned char)notes[next_note], 0, 0, 0 };
			else
			{
				if (kind == 0  &&  0 <= playing)
					ev[evn++] = (mp_note_evt){ (unsigned short)(at - p), MP_NOTE_OFF, 0, (unsigned char)playing, 0, 0, 0 };
				ev[evn++] = (mp_note_evt){ (unsigned short)(at - p), MP_NOTE_ON, 0, (unsigned char)notes[next_note], 100, 0, 0 };
				if (kind == 0)
					playing = notes[next_note];
			}
			next_note++;
		}
		unsigned engaged = (release < 0.0f  ||  (float)p < release * 48000.0f);
		mp_fx_block blk = { l + p, r + p, l + p, r + p, frames, pr, 0xFFFFFFFFu, &tr, engaged, evn ? ev : NULL, evn };
		d->process(state, &blk);
		beats += (double)frames * 2.0 / 48000.0;
	}

	for (long i = 0; i < n; i++)
	{
		x[2 * i] = l[i];
		x[2 * i + 1] = r[i];
	}
	f = fopen(argv[2], "wb");
	fwrite(x, 8, (size_t)n, f);
	fclose(f);
	return 0;
}
