#!/usr/bin/env python3
"""fx.py: measure the bento-fx plugins.

    python tools/fx.py test    [names]          SDK test + build, no warnings allowed
    python tools/fx.py bench   [names]          instructions per block on an emulated Cortex-M7
    python tools/fx.py bench --lfo [names]    the same, with the mod LFO on each destination in turn
    python tools/fx.py compare REF [names]      how the sound changed since git ref REF (SNR, level)
    python tools/fx.py fuzz    [names]          random audio, controls, tempo and notes under sanitizers
    python tools/fx.py where   name address     which function and source line a crash address is in

Names default to every plugin in src/. Set BENTO_SDK to the SDK folder (the
one holding tools/mpsdk.py and include/).

bench needs arm-none-eabi-gcc (with newlib) and qemu-system-arm. It builds
each plugin with the SDK's flags, runs 400 blocks of noise on QEMU's MPS2-AN500
board (a Cortex-M7) with -icount, and counts instructions per 128-frame block,
at the defaults and at the busy settings in tools/busy.txt. That's a floor on
the real cost: cache misses on a busy bento add cycles. Anything over the cap
(35% of the 64,000-cycle budget, --cap to change) is flagged.

A MIDI FX (a plugin that ends with MP_NOTE_ENTRY) is tested and fuzzed with
tools/note.c instead: random playing, with every note out checked (valid, no
note-off without its note-on, none turned on twice, none left on at the end).
bench and compare skip them: they do next to no work per block.

fuzz builds each plugin on the desktop with the address and undefined-behavior
sanitizers and runs tools/fuzz.c: 100,000 blocks (about 4.5 minutes of audio)
with every control, button, the tempo, the key, the transport and the notes
changing at random (--blocks to change, --seed for another run). It catches a
bad read or write, a hang, or a NaN.

where turns the address in a "Turned off: it crashed" line on the bento's
Developer tab into a function and a source line. The address is where the
plugin's code sat in memory plus an offset, so it needs to know where that
was: give --base ADDRESS (the plugin's load address) or --loaded FILE (the
card's /Plugins/loaded.xml, which records it), or give the offset itself if
you already have it. It rebuilds the plugin with debug information and checks
that the code matches the built plugin in Plugins/, so the lines are right.

compare renders a synthesized drum-and-pad loop through this tree's source and
REF's, at defaults and busy settings, and prints the SNR between them (99 =
identical) and the level change.
"""

import os, re, subprocess, sys, tempfile, shutil

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(ROOT, "tools")
SDK = os.environ.get("BENTO_SDK", "")
BUDGET = 64000.0
ARM = ["-mcpu=cortex-m7", "-mthumb", "-mfpu=fpv5-d16", "-mfloat-abi=hard"]


def names_from(args, src=os.path.join(ROOT, "src")):
    return args or sorted(d for d in os.listdir(src) if os.path.isdir(os.path.join(src, d)))


def busy_sets():
    sets = {}
    for line in open(os.path.join(TOOLS, "busy.txt")):
        line = line.strip()
        if line and not line.startswith("#"):
            name, rest = line.split(" ", 1)
            sets[name] = re.findall(r"(\w+)=([-0-9.]+)", rest)
    return sets


def need_sdk():
    if not os.path.isfile(os.path.join(SDK, "tools", "mpsdk.py")):
        sys.exit("Set BENTO_SDK to the plugin SDK folder (the one with tools/mpsdk.py).")


def is_note(n):
    """Whether a plugin is a MIDI FX (it ends with MP_NOTE_ENTRY)."""
    n = n.split("/")[0]
    return "MP_NOTE_ENTRY" in open(os.path.join(ROOT, "src", n, n + ".c")).read()


def audio_only(names, what):
    """The audio FX among the names (bench and compare don't apply to a MIDI FX)."""
    skipped = [n for n in names if is_note(n)]
    if skipped:
        print(f"({what} is for audio FX: skipping {', '.join(skipped)})")
    return [n for n in names if not is_note(n)]


def note_fuzz(n, seed, blocks):
    """Build tools/note.c with the sanitizers for a MIDI FX and run its fuzz. Returns (ok, output)."""
    tmp = tempfile.mkdtemp()
    exe = os.path.join(tmp, n)
    subprocess.run(["cc", "-O1", "-g", "-w", "-fsanitize=address,undefined,float-cast-overflow", "-fno-sanitize-recover=all",
                    "-I", os.path.join(SDK, "include"), f'-DPLUGIN="{ROOT}/src/{n}/{n}.c"', f"-DDESC=mp_{n}_desc",
                    os.path.join(TOOLS, "note.c"), "-lm", "-o", exe], check=True)
    r = subprocess.run([exe, "fuzz", str(seed), str(blocks)], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
    shutil.rmtree(tmp)
    return r.returncode == 0 and r.stdout.strip().splitlines()[-1].startswith("ok"), r.stdout + r.stderr


# The SDK's MIDI FX test gives a plugin half a second after the keys come up
# to have every note off. A roll or an echo is meant to play on longer than
# that, so for a MIDI FX that one check may fail if tools/note.c's (which
# waits 40 seconds) passes.
RINGS_ON = "every note the plugin turns on is turned off once the input notes are released"


def cmd_test(names):
    need_sdk()
    bad = 0
    for n in names:
        src = os.path.join(ROOT, "src", n)
        t = subprocess.run([sys.executable, "-I", os.path.join(SDK, "tools", "mpsdk.py"), "test", src], capture_output=True, text=True)
        b = subprocess.run([sys.executable, "-I", os.path.join(SDK, "tools", "mpsdk.py"), "build", src, "--out", tempfile.mkdtemp()], capture_output=True, text=True)
        out = t.stdout + t.stderr + b.stdout + b.stderr
        ok = "OK: 0 failure" in out and "Built" in out and not re.search(r"warning|error", out, re.I)
        note = ""
        if not ok and is_note(n):
            fails = [l for l in t.stdout.splitlines() if l.strip().startswith("FAIL ")]
            if fails and all(RINGS_ON in l for l in fails) and "Built" in out and not re.search(r"warning|error", b.stdout + b.stderr, re.I):
                ok, _ = note_fuzz(n, 1, 100000)
                note = "  (plays on after the keys come up, by design: the SDK's half-second check doesn't apply)"
        size = re.search(r"about (\d+) bytes loaded", out)
        print((f"{'ok  ' if ok else 'FAIL'} {n:14s} {int(size.group(1)) / 1024:4.1f} KB loaded" if size else f"FAIL {n}") + (note if ok else ""))
        if not ok:
            bad += 1
            print("\n".join(l for l in out.splitlines() if re.search(r"FAIL|warning|error|refus", l, re.I))[:2000])
    return bad


def qemu_count(src_dir, n, sets):
    # "dir/desc" benches another plugin in the same file (an MP_FX_LIST)
    d, desc = n.split("/") if "/" in n else (n, n)
    elf = os.path.join(tempfile.gettempdir(), f"fxbench_{desc}.elf")
    defs = [f'-DPLUGIN="{src_dir}/{d}/{d}.c"', f"-DDESC=mp_{desc}_desc"]
    if sets:
        # xsweep=N moves X across its range every N blocks (a pad slide), for
        # pad effects whose cost depends on movement
        sweep = [v for k, v in sets if k == "xsweep"]
        sets = [(k, v) for k, v in sets if k != "xsweep"]
        if sweep:
            defs.append(f"-DXSWEEP={int(float(sweep[0]))}")
        if sets:
            defs.append("-DSETS=" + ",".join(f'{{"{k}",{float(v)}f}}' for k, v in sets))
    subprocess.run(["arm-none-eabi-gcc", *ARM, "-O2", "-std=gnu99", "-ffunction-sections", "-fdata-sections", "-w",
                    "-I", os.path.join(SDK, "include"), *defs,
                    os.path.join(TOOLS, "bench.c"), os.path.join(TOOLS, "startup.c"), "-T", os.path.join(TOOLS, "link.ld"),
                    "--specs=rdimon.specs", "-nostartfiles", "-Wl,--gc-sections", "-lc", "-lm", "-lrdimon", "-lc", "-o", elf], check=True)
    out = subprocess.run(["qemu-system-arm", "-M", "mps2-an500", "-nographic", "-semihosting", "-icount", "shift=0", "-kernel", elf],
                         capture_output=True, text=True, timeout=300).stdout.strip().splitlines()
    return int(out[-1].split()[-1])


def descs_of(n):
    """The descriptors in a plugin's file, as fx names (dir, or dir/desc for the others in an MP_FX_LIST)."""
    text = open(os.path.join(ROOT, "src", n, n + ".c")).read()
    found = [d for d in re.findall(r"const mp_fx_desc mp_(\w+)_desc", text)] + re.findall(r"^\w+_DESC\(mp_(\w+)_desc", text, re.M)
    return [n if d == n else f"{n}/{d}" for d in found] or [n]


def cmd_fuzz(names, blocks, seed):
    need_sdk()
    bad = 0
    tmp = tempfile.mkdtemp()
    for n in [n for n in names if is_note(n)]:
        ok, out = note_fuzz(n, seed, blocks)
        print(f"{'ok  ' if ok else 'FAIL'} {n}  (MIDI FX)")
        if not ok:
            bad += 1
            print("\n".join(out.strip().splitlines()[:6]))
    for name in [x for n in names if not is_note(n) for x in (descs_of(n) if "/" not in n else [n])]:
        d, desc = name.split("/") if "/" in name else (name, name)
        exe = os.path.join(tmp, desc)
        subprocess.run(["cc", "-O1", "-g", "-w", "-fsanitize=address,undefined,float-cast-overflow", "-fno-sanitize-recover=all",
                        "-I", os.path.join(SDK, "include"), f'-DPLUGIN="{ROOT}/src/{d}/{d}.c"', f"-DDESC=mp_{desc}_desc",
                        os.path.join(TOOLS, "fuzz.c"), "-lm", "-o", exe], check=True)
        r = subprocess.run([exe, str(seed), str(blocks)], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
        ok = r.returncode == 0 and r.stdout.strip().endswith("ok")
        print(f"{'ok  ' if ok else 'FAIL'} {name}")
        if not ok:
            bad += 1
            print("\n".join((r.stdout + r.stderr).strip().splitlines()[:6]))
    shutil.rmtree(tmp)
    return bad


ARM_FLAGS = ["-mcpu=cortex-m7", "-mthumb", "-mfpu=fpv5-d16", "-mfloat-abi=hard", "-O2", "-std=gnu99", "-ffunction-sections",
             "-fdata-sections", "-fno-common", "-fno-exceptions", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-DMP_LOADABLE"]


def built_elf(n):
    """The built plugin for a source folder (the probes live in Probe/)."""
    for folder in (os.path.join(ROOT, "Plugins", "Thoughtgrain"), os.path.join(ROOT, "Probe")):
        path = os.path.join(folder, n, "plugin.elf")
        if os.path.exists(path):
            return path
    sys.exit(f"no built plugin for {n}")


def section_bytes(elf, name):
    out = tempfile.mktemp()
    subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", "-j", name, elf, out], check=True)
    data = open(out, "rb").read()
    os.remove(out)
    return data


def cmd_where(n, address, base, loaded):
    need_sdk()
    shipped = built_elf(n)
    tmp = tempfile.mkdtemp()
    obj, dbg = os.path.join(tmp, "p.o"), os.path.join(tmp, "p.elf")
    # The same build as the SDK's, plus -g (which doesn't change the code)
    subprocess.run(["arm-none-eabi-gcc"] + ARM_FLAGS + ["-g", "-w", "-I", os.path.join(SDK, "include"), "-c",
                    os.path.join(ROOT, "src", n, n + ".c"), "-o", obj], check=True)
    subprocess.run(["arm-none-eabi-ld", "-r", "-T", os.path.join(SDK, "tools", "plugin.ld"), "-o", dbg, obj], check=True)
    text, rodata = section_bytes(shipped, ".text"), section_bytes(shipped, ".rodata")
    if section_bytes(dbg, ".text") != text:
        print("WARNING: the source doesn't build to the code in the built plugin (was it built from another commit?), so the lines may be off.")
    size = len(text) + len(rodata)

    # Where the plugin sat: given, or found in loaded.xml as a number that puts the address inside it
    if base is None and loaded:
        xml = open(loaded, errors="replace").read()
        near = [l for l in xml.splitlines() if n in l] or xml.splitlines()
        found = set()
        for line in near:
            for h in re.findall(r"(?:0x)?([0-9A-Fa-f]{6,8})\b", line):
                if 0 <= address - int(h, 16) < size:
                    found.add(int(h, 16))
        if len(found) != 1:
            sys.exit(f"couldn't find where {n} was loaded in {loaded} (found {len(found)} candidates); give --base")
        base = found.pop()
        print(f"{n} was loaded at 0x{base:08x} (from {os.path.basename(loaded)})")
    offset = (address - (base or 0)) & ~1            # (An odd address is just the Thumb bit)
    if not 0 <= offset < size:
        sys.exit(f"0x{offset:x} isn't inside {n} (its code and tables are 0x{size:x} bytes). Without --base or --loaded, give the offset into the plugin.")
    if len(text) <= offset:
        print(f"offset 0x{offset:x} is in {n}'s tables (.rodata + 0x{offset - len(text):x}), not its code")
        return 0
    funcs = []
    for line in subprocess.run(["arm-none-eabi-nm", "-S", "--defined-only", dbg], capture_output=True, text=True).stdout.splitlines():
        f = line.split()
        if len(f) == 4 and f[2] in "tT":
            funcs.append((int(f[0], 16) & ~1, int(f[1], 16), f[3]))
    inside = [f for f in funcs if f[0] <= offset < f[0] + f[1]]
    if inside:
        print(f"offset 0x{offset:x}: {inside[0][2]} + 0x{offset - inside[0][0]:x}  (the function is 0x{inside[0][1]:x} bytes)")
    lines = subprocess.run(["arm-none-eabi-addr2line", "-e", dbg, "-j", ".text", "-f", "-i", "-p", hex(offset)], capture_output=True, text=True).stdout
    for line in lines.strip().splitlines():
        print("  " + line.replace(ROOT + os.sep, "").replace(os.path.realpath(ROOT) + os.sep, ""))
    shutil.rmtree(tmp)
    return 0


def mod_dests(n):
    n = n.split("/")[0]
    m = re.search(r"k_mod_names\[\] = \{([^}]*)\}", open(os.path.join(ROOT, "src", n, n + ".c")).read())
    return [x.strip().strip('"') for x in m.group(1).split(",")][1:] if m else []


def cmd_bench(names, cap, lfo=False):
    need_sdk()
    sets = busy_sets()
    over = 0
    print(f"{'effect':14s} {'default':>8s} {'busy':>8s}" + ("  busy+LFO (worst dest)" if lfo else "") + f"   worst  (cap {cap:.0f}%)")
    for n in names:
        d = qemu_count(os.path.join(ROOT, "src"), n, None)
        b = qemu_count(os.path.join(ROOT, "src"), n, sets.get(n, sets.get(n.split("/")[0])))
        extra = ""
        worst_count = max(d, b)
        if lfo and mod_dests(n):
            # The LFO at full depth and 10 Hz on each destination, over the busy settings
            runs = []
            for k, name in enumerate(mod_dests(n), 1):
                base = [(key, v) for key, v in sets.get(n, sets.get(n.split("/")[0], [])) if key not in ("mdest", "mdepth", "mrate")]
                runs.append((qemu_count(os.path.join(ROOT, "src"), n, base + [("mdest", str(k)), ("mdepth", "1"), ("mrate", "10")]), name))
            c, name = max(runs)
            extra = f"  {c:8d} ({name})"
            worst_count = max(worst_count, c)
        worst = 100.0 * worst_count / BUDGET
        flag = "  OVER" if cap < worst else ""
        over += bool(flag)
        print(f"{n:14s} {d:8d} {b:8d}{extra:24s}   {worst:4.1f}%{flag}")
    return over


def test_signal(path):
    import numpy as np
    sr = 48000
    t = np.arange(sr * 4) / sr
    rng = np.random.default_rng(3)
    x = np.zeros(len(t))
    beat = sr // 2
    for k in range(0, len(t), beat):			# Kicks, hats and a pad
        m = min(len(t) - k, sr // 3)
        tt = np.arange(m) / sr
        x[k:k + m] += 0.8 * np.sin(2 * np.pi * (45 + 110 * np.exp(-tt * 28)) * tt) * np.exp(-tt * 7.5)
        h = k + beat // 2
        if h < len(t):
            m = min(len(t) - h, sr // 20)
            x[h:h + m] += 0.15 * rng.standard_normal(m) * np.exp(-np.arange(m) / sr * 45)
    for f in (220.0, 261.63, 329.63):
        x += 0.05 * (2 * ((t * f) % 1.0) - 1)
    np.stack([x, 0.9 * x], 1).astype(np.float32).tofile(path)


def render(src_dir, n, args, inp, out):
    exe = os.path.join(tempfile.gettempdir(), f"fxrender_{abs(hash(src_dir))}_{n}")
    subprocess.run(["cc", "-O2", "-w", "-I", os.path.join(SDK, "include"), f'-DPLUGIN="{src_dir}/{n}/{n}.c"',
                    f"-DDESC=mp_{n}_desc", os.path.join(TOOLS, "render.c"), "-lm", "-o", exe], check=True)
    subprocess.run([exe, inp, out, *args], check=True)


def cmd_compare(ref, names):
    import numpy as np
    need_sdk()
    tmp = tempfile.mkdtemp()
    subprocess.run(f"git -C '{ROOT}' archive {ref} src | tar -x -C '{tmp}'", shell=True, check=True)
    inp = os.path.join(tmp, "in.raw")
    test_signal(inp)
    sets = busy_sets()
    for n in names:
        if not os.path.isdir(os.path.join(tmp, "src", n)):
            print(f"{n:14s} new since {ref}")
            continue
        res = []
        for args in ([], [f"{k}={v}" for k, v in sets.get(n, [])]):
            ys = []
            for src in (os.path.join(tmp, "src"), os.path.join(ROOT, "src")):
                o = os.path.join(tmp, "out.raw")
                try:
                    render(src, n, args, inp, o)
                    ys.append(np.fromfile(o, np.float32))
                except subprocess.CalledProcessError:
                    ys.append(None)
            if ys[0] is None or ys[1] is None:
                res.append("(controls differ)")
                continue
            err = np.sum((ys[1] - ys[0]) ** 2)
            snr = 99.0 if err == 0 else 10 * np.log10(np.sum(ys[0] ** 2) / err)
            lvl = 10 * np.log10((np.mean(ys[1] ** 2) + 1e-20) / (np.mean(ys[0] ** 2) + 1e-20))
            res.append(f"SNR {snr:5.1f} dB, level {lvl:+4.1f} dB" + ("" if np.all(np.isfinite(ys[1])) else " NOT FINITE"))
        print(f"{n:14s} default: {res[0]:28s} busy: {res[1]}")
    shutil.rmtree(tmp)


if __name__ == "__main__":
    a = sys.argv[1:]
    cap = 35.0
    if "--cap" in a:
        i = a.index("--cap")
        cap = float(a[i + 1])
        del a[i:i + 2]
    blocks, seed = 100000, 1
    for flag in ("--blocks", "--seed"):
        if flag in a:
            i = a.index(flag)
            if flag == "--blocks":
                blocks = int(a[i + 1])
            else:
                seed = int(a[i + 1])
            del a[i:i + 2]
    base = loaded = None
    for flag in ("--base", "--loaded"):
        if flag in a:
            i = a.index(flag)
            if flag == "--base":
                base = int(a[i + 1], 16)
            else:
                loaded = a[i + 1]
            del a[i:i + 2]
    if not a or a[0] not in ("test", "bench", "compare", "fuzz", "where"):
        sys.exit(__doc__)
    if a[0] == "where":
        if len(a) != 3:
            sys.exit(__doc__)
        sys.exit(cmd_where(a[1], int(a[2], 16), base, loaded))
    if a[0] == "fuzz":
        sys.exit(cmd_fuzz(names_from(a[1:]), blocks, seed))
    if a[0] == "test":
        sys.exit(cmd_test(names_from(a[1:])))
    if a[0] == "bench":
        lfo = "--lfo" in a
        if lfo:
            a.remove("--lfo")
        sys.exit(cmd_bench(audio_only(names_from(a[1:]), "bench"), cap, lfo))
    if len(a) < 2:
        sys.exit("compare needs a git ref, such as main")
    cmd_compare(a[1], audio_only(names_from(a[2:]), "compare"))
