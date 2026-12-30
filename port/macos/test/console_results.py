#!/usr/bin/env python3
"""Run tests of port/compat/console_results on a Mac, in the arm64 code of the Mac's game.

    python3 port/macos/test/console_results.py first_person_lights_full_list
    python3 port/macos/test/console_results.py 'first_person_*' tree_cells

port/compat/console_results_test.py runs them on Linux in 32-bit PC code. Here the game's file is compiled as
port/macos/link_game.py does it and runs in the small loader of port/macos/test/run.sh, which has to have run once. No game
data, no window and no game. Without -O2 and with it, as there. A test that prints floats, needs a function of the
console's library or has a C file with it (@with) is for Linux alone.

Exits with 0 if at least one test ran and all passed."""

import argparse
import concurrent.futures
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "port/compat"))
import game_tests  # noqa: E402

OUT = ROOT / "build/port/macos"
START = "port/macos/test/console_results_start.cpp"
SECONDS = 60


def run(command, **more):
    return subprocess.run([str(c) for c in command], capture_output=True, text=True, errors="replace", **more)


def missing_functions(objects, path):
    """Makes an object with each function that OBJECTS call and lack. A call says its name and stops: the linker would leave
    it out in silence. Missing data stays the linker's, at address 0"""
    names = {"u": set(), "d": set()}
    for obj in objects:
        for line in run(["llvm-nm", "-P", obj]).stdout.splitlines():
            name, kind = line.split()[:2]
            names["u" if kind in "Uwv" else "d"].add(name)
    known = {"memcpy", "memmove", "memset", "memcmp", "atexit", "on_exit", "sqrtf"}  # memory.s has these
    text = [".text\n"]
    for i, name in enumerate(sorted(names["u"] - names["d"] - known)):
        if "~~3" not in name:
            text.append('.globl "%s"\n.type "%s",%%function\n"%s":\nadrp x0, .Lname%d\nadd x0, x0, :lo12:.Lname%d\n'
                        'b console_results_missing\n.section .rodata\n.Lname%d: .asciz "%s"\n.text\n' % (name, name, name, i, i, i, name))
    source = path.with_suffix(".s")
    source.write_text("".join(text))
    return run(["clang", "--target=aarch64-linux-gnu", "-c", source, "-o", path])


def build_and_run(probe, env, test, level, folder):
    """Returns whether the test passed, and what it printed or what went wrong"""
    sources = [str(test), START] + " ".join(game_tests.words_of(test, "with")).split()
    flags = " ".join(game_tests.words_of(test, "flags")).split()
    settings = dict(target="arm64-32", cc="cdecl", platform="port/platform", game_build=True, no_game_build=False)
    objects = []
    for i, source in enumerate(sources):
        plain = folder / ("%s%s-%d.o" % (test.stem, level, i))
        command = [c for c in probe.command(probe.settings(**settings), source, folder) if c != "-fsyntax-only"]
        done = probe.arm_object(command[:-1] + flags + [level, "-Dmain=console_results_main", command[-1]], plain, env)
        if done.returncode:
            return False, done.stderr[-2000:]
        # the linker takes what stands behind an @ for a version (link_game.py)
        names = {line.split()[0] for line in run(["llvm-nm", "-P", plain]).stdout.splitlines()}
        table = plain.with_suffix(".names")
        table.write_text("".join("%s %s\n" % (n, n.replace("@", "~")) for n in sorted(names) if "@" in n))
        done = run(["llvm-objcopy", "--redefine-syms=%s" % table, plain])
        if done.returncode:
            return False, done.stderr[-2000:]
        objects.append(plain)
    stops = folder / (test.stem + level + "-missing.o")
    done = missing_functions(objects, stops)
    if done.returncode:
        return False, done.stderr[-2000:]
    objects.append(stops)
    program = folder / (test.stem + level + ".elf")
    done = run(["ld.lld", "-static", "-e", "guest_main", "--image-base=0x400000", "-z", "max-page-size=0x4000", "-z",
                "separate-loadable-segments", "--unresolved-symbols=ignore-all", "--no-demangle", OUT / "memory.o"] +
               objects + ["-o", program])
    if done.returncode:
        return False, done.stderr[-2000:]
    try:
        done = run([OUT / "guest_loader", program], timeout=SECONDS)
    except subprocess.TimeoutExpired:
        return False, "no end after %d seconds" % SECONDS
    lines = [line[len("guest says: "):] for line in done.stdout.splitlines() if line.startswith("guest says: ")]
    if done.returncode < 0:
        lines.append("stopped by signal %d" % -done.returncode)
    return done.returncode == 0, "\n".join(lines + done.stderr.splitlines())


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("tests", nargs="+", help="names of tests, with * for any letters")
    wanted = ap.parse_args().tests
    os.chdir(ROOT)
    for tool in ("guest_bias.dylib", "memory.o", "guest_loader"):
        if not (OUT / tool).exists():
            sys.exit("console_results.py: run port/macos/test/run.sh first (no %s)" % (OUT / tool))
    llvm, lld = (run(["brew", "--prefix", name]).stdout.strip() for name in ("llvm@22", "lld@22"))
    os.environ["PATH"] = "%s/bin:%s/bin:%s" % (llvm, lld, os.environ["PATH"])
    os.environ["HALO2_PORT_ARM64_BIAS"] = str(OUT / "guest_bias.dylib")
    probe = game_tests.load("probe", "port/probe.py")
    env = dict(os.environ, LC_ALL="C", LANG="C")
    tests = [t for t in game_tests.tests_in("port/compat/console_results") if any(t.match(w + ".cpp") for w in wanted)]
    good = count = 0
    with tempfile.TemporaryDirectory() as folder, concurrent.futures.ThreadPoolExecutor(4) as pool:
        runs = [(t.stem, level, pool.submit(build_and_run, probe, env, t, level, Path(folder)))
                for t in tests for level in ("-O0", "-O2")]
        for name, level, job in runs:
            passed, text = job.result()
            good, count = good + passed, count + 1
            print("%s, %s: %s" % (name.replace("_", " "), level, "pass" if passed else "FAIL"))
            print("".join("    %s\n" % line for line in text.splitlines()), end="")
    print("console results on the Mac: %d of %d runs pass" % (good, count))
    return 0 if count and good == count else 1


if __name__ == "__main__":
    sys.exit(main())
