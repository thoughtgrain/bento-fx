// Kit Glitch demo: a synthesized 120 BPM drum loop played through the plugin
// while its knobs move, the way they would on the device. Writes a 48 kHz
// 16-bit stereo WAV and prints a timeline of the automation.
//
// Build (from this folder): cc -O2 -I <sdk>/include demo.c -lm -o demo
// Run:   ./demo out.wav [dry.wav]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "kitglitch.c"

#define SR		48000
#define BPM		120.0
#define BLOCK	128
#define BARS	24

static unsigned noise_seed = 12345;
static float noise(void)
{
	noise_seed = noise_seed * 1664525u + 1013904223u;
	return (float)((int)(noise_seed >> 8) - (1 << 23)) / (float)(1 << 23);
}

static void add_kick(float* l, float* r, long at, long n, float vel)
{
	double ph = 0;
	for (long i = 0; i < SR * 0.45 && at + i < n; i++)
	{
		double t = (double)i / SR;
		double f = 45 + 110 * exp(-t * 28);
		ph += 2 * M_PI * f / SR;
		float s = (float)(sin(ph) * exp(-t * 7.5) + 0.25 * exp(-t * 300) * noise()) * vel * 0.9f;
		l[at + i] += s; r[at + i] += s;
	}
}

static void add_snare(float* l, float* r, long at, long n, float vel)
{
	float hp = 0, prev = 0;
	for (long i = 0; i < SR * 0.3 && at + i < n; i++)
	{
		double t = (double)i / SR;
		float x = noise();
		hp = 0.85f * (hp + x - prev); prev = x;
		float body = (float)(sin(2 * M_PI * 190 * t) * exp(-t * 22));
		float s = (0.55f * hp * (float)exp(-t * 14) + 0.5f * body) * vel * 0.7f;
		l[at + i] += s * 0.95f; r[at + i] += s;
	}
}

static void add_hat(float* l, float* r, long at, long n, float vel, int open)
{
	float hp = 0, prev = 0, decay = open ? 9.0f : 45.0f;
	for (long i = 0; i < SR * (open ? 0.35 : 0.08) && at + i < n; i++)
	{
		double t = (double)i / SR;
		float x = noise();
		hp = 0.6f * (hp + x - prev); prev = x;
		float s = hp * (float)exp(-t * decay) * vel * 0.3f;
		l[at + i] += s * 0.8f; r[at + i] += s * 1.1f;
	}
}

// Knob automation: glitch, chaos, at a time in bars
typedef struct { double bar, glitch, chaos; } key;
static const key k_auto[] =
{
	{ 0,   0.00, 0.25 },	// Dry
	{ 2,   0.00, 0.25 },
	{ 14,  1.00, 0.25 },	// Gentle -> intense, rhythmic
	{ 16,  1.00, 0.25 },
	{ 20,  1.00, 1.00 },	// Chaos up: wild
	{ 21,  1.00, 1.00 },
	{ 22,  0.00, 0.25 },	// Back to dry
	{ 24,  0.00, 0.25 },
};

static void automation(double bar, float* glitch, float* chaos)
{
	unsigned n = sizeof(k_auto) / sizeof(k_auto[0]);
	for (unsigned i = 0; i + 1 < n; i++)
		if (bar < k_auto[i + 1].bar)
		{
			double u = (bar - k_auto[i].bar) / (k_auto[i + 1].bar - k_auto[i].bar);
			*glitch = (float)(k_auto[i].glitch + u * (k_auto[i + 1].glitch - k_auto[i].glitch));
			*chaos = (float)(k_auto[i].chaos + u * (k_auto[i + 1].chaos - k_auto[i].chaos));
			return;
		}
	*glitch = (float)k_auto[n - 1].glitch;
	*chaos = (float)k_auto[n - 1].chaos;
}

static void wr16(FILE* f, unsigned v) { fputc(v & 0xFF, f); fputc((v >> 8) & 0xFF, f); }
static void wr32(FILE* f, unsigned v) { wr16(f, v & 0xFFFF); wr16(f, v >> 16); }

int main(int argc, char** argv)
{
	const char* out_path = argc > 1 ? argv[1] : "demo.wav";
	const char* dry_path = argc > 2 ? argv[2] : NULL;
	long spb = (long)(SR * 60.0 / BPM);			// Samples per beat
	long bar_len = 4 * spb;
	long n = BARS * bar_len;
	float* l = calloc(n, sizeof(float));
	float* r = calloc(n, sizeof(float));

	// The beat: a one-bar groove with a fill every fourth bar
	for (int b = 0; b < BARS; b++)
	{
		long s = b * bar_len, e = spb / 4;		// e = one 16th
		add_kick(l, r, s, n, 1.0f);
		add_kick(l, r, s + 6 * e, n, 0.8f);
		add_kick(l, r, s + 8 * e, n, 0.95f);
		if (b % 4 == 3) add_kick(l, r, s + 14 * e, n, 0.7f);
		add_snare(l, r, s + 4 * e, n, 1.0f);
		add_snare(l, r, s + 12 * e, n, 1.0f);
		add_snare(l, r, s + 15 * e, n, b % 4 == 3 ? 0.8f : 0.25f);
		for (int h = 0; h < 16; h += 2)
			add_hat(l, r, s + h * e, n, h % 4 == 0 ? 0.8f : 0.55f, h == 14);
		add_hat(l, r, s + 11 * e, n, 0.3f, 0);
	}

	if (dry_path)
	{
		// Same loop without the plugin, for comparison (written below)
	}

	// The plugin, as the host would run it
	kitglitch_state* st = calloc(1, MP_MAX_STATE_BYTES);
	void* ring = malloc(mp_kitglitch_desc.buffer_bytes);
	memset(ring, 0xFF, mp_kitglitch_desc.buffer_bytes);		// Garbage, like the device
	mp_init_info info = { SR, ring, mp_kitglitch_desc.buffer_bytes, NULL };
	mp_kitglitch_desc.init(st, &info);

	float params[kParamCount];
	for (unsigned i = 0; i < kParamCount; i++)
		params[i] = k_params[i].def;

	mp_transport tr = { SR, (float)BPM, 0, 1 };
	double beats = 0;
	float* out_l = malloc(n * sizeof(float));
	float* out_r = malloc(n * sizeof(float));

	for (long pos = 0; pos < n; pos += BLOCK)
	{
		unsigned frames = (unsigned)((n - pos) < BLOCK ? (n - pos) : BLOCK);
		automation((double)pos / bar_len, &params[kParamGlitch], &params[kParamChaos]);
		tr.song_ticks = (unsigned long long)(beats * MP_TICKS_PER_BEAT);
		mp_fx_block blk = { l + pos, r + pos, out_l + pos, out_r + pos, frames, params, ~0u, &tr, 1, NULL, 0 };
		mp_kitglitch_desc.process(st, &blk);
		beats += frames * (BPM / 60.0) / SR;
	}

	// Timeline
	for (int b = 0; b < BARS; b += 2)
	{
		float g, c;
		automation(b, &g, &c);
		printf("%5.1fs  bar %2d  Glitch %3.0f%%  Chaos %3.0f%%\n", b * 2.0, b + 1, g * 100, c * 100);
	}

	// Write 16-bit WAVs (with a gentle limiter so nothing clips)
	const char* paths[2] = { out_path, dry_path };
	float* ls[2] = { out_l, l };
	float* rs[2] = { out_r, r };
	for (int k = 0; k < 2; k++)
	{
		if (!paths[k]) continue;
		FILE* f = fopen(paths[k], "wb");
		unsigned bytes = (unsigned)n * 4;
		fwrite("RIFF", 1, 4, f); wr32(f, 36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
		wr32(f, 16); wr16(f, 1); wr16(f, 2); wr32(f, SR); wr32(f, SR * 4); wr16(f, 4); wr16(f, 16);
		fwrite("data", 1, 4, f); wr32(f, bytes);
		float peak = 0;
		for (long i = 0; i < n; i++)
		{
			float a = tanhf(ls[k][i] * 0.8f), b = tanhf(rs[k][i] * 0.8f);
			if (!isfinite(a) || !isfinite(b)) { fprintf(stderr, "non-finite at %ld\n", i); return 1; }
			peak = fmaxf(peak, fmaxf(fabsf(a), fabsf(b)));
			wr16(f, (unsigned)(short)(a * 32000)); wr16(f, (unsigned)(short)(b * 32000));
		}
		fclose(f);
		printf("Wrote %s (peak %.2f)\n", paths[k], peak);
	}
	return 0;
}
