#!/usr/bin/env python3
"""Compile the cache methods in a disposable CPU fixture. Leave upstream untouched."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SPLIT = Path("engine/src/split/src")
EXPECTED = {
    "session.cpp": "0340978568ffc7ebf29fba656d588f2859540291b32b2b7794aca4eb4a576b87",
    "session.hpp": "49428b69cec7244a35118097ad0e00540db685fadb7d1a4453cc87cfa552d07a",
}


def prepare(checkout, work):
    target = work / SPLIT
    target.mkdir(parents=True)
    for name, digest in EXPECTED.items():
        source = checkout / SPLIT / name
        if hashlib.sha256(source.read_bytes()).hexdigest() != digest:
            raise SystemExit(f"Expected pristine Strata v0.2.33 sources, check {name}")
        shutil.copyfile(source, target / name)
    patch = HERE.parent / "prefix-cache.patch"
    subprocess.run(["git", "apply", str(patch)], cwd=work, check=True)
    return target


def check_promotions(work):
    line = b"prefix policy: hot root 512 tokens\n"
    for gaps, expected in (([1], 0), ([1, 128], 1), ([1, 129], 0),
                           ([1, 1, 128], 1), ([1, 1, 129], 1), ([1, 1, 129, 128], 2),
                           ([1] * 1000, 1)):
        run = subprocess.run(["./mock", *map(str, gaps)], cwd=work, stderr=subprocess.PIPE)
        if run.returncode:
            raise RuntimeError(run.stderr.decode(errors="replace"))
        events = [event for event in run.stderr.splitlines(keepends=True)
                  if event.startswith(b"prefix policy:")]
        if events != [line] * expected:
            raise AssertionError(f"{len(gaps)} reuses, expected {expected} promotions, got {len(events)}")


def extract(text, start, stop):
    first = text.index(start)
    return text[first:text.index(stop, first)]


def test(checkout, work, benchmark=False):
    target = prepare(checkout, work)
    header = (target / "session.hpp").read_text()
    source = (target / "session.cpp").read_text()
    mock = (HERE / "fixture.cpp").read_text()
    fragments = {
        "// CONV": extract(header, "struct CachedConv {", "class Session {"),
        "// CONSTANTS": extract(source, "constexpr size_t PARK_MIN", "}  // namespace"),
        "// READ": extract(source, "void Session::read(", "CacheStats Session::cache_stats"),
    }
    for marker, code in fragments.items():
        if mock.count(marker) != 1:
            raise ValueError(f"Missing or ambiguous fixture marker {marker}")
        mock = mock.replace(marker, code)
    (work / "mock.cpp").write_text(mock)
    shutil.copyfile(target / "policy.hpp", work / "policy.hpp")
    build = ["c++", "-std=c++17", "-UNDEBUG", "mock.cpp", "-o", "mock"]
    subprocess.run(build, cwd=work, check=True)
    check_promotions(work)
    data = (HERE / "fixture.ids").read_bytes()
    subprocess.run(["./mock"], cwd=work, input=data, check=True)

    subprocess.run(["c++", "-std=c++17", "-O2", "-UNDEBUG", "-I.", str(HERE / "eviction.cpp"),
                    "-o", "eviction"], cwd=work, check=True)
    subprocess.run(["./eviction"] + (["--benchmark"] if benchmark else []), cwd=work, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    parser.add_argument("--benchmark", action="store_true", help="Time synthetic CPU eviction choices")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        test(args.checkout.resolve(), Path(tmp), args.benchmark)
