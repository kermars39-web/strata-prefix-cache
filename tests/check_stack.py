"""Apply and reverse all seven patch combinations in temporary source copies."""
import hashlib
import itertools
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PATCHES = ("t4-split", "prefix-cache", "bounded-yield")
SPLIT = Path("engine/src/split")
SERVER = Path("terminal/serve/server.py")


def digest(tree):
    return {p.relative_to(tree): hashlib.sha256(p.read_bytes()).digest()
            for p in tree.rglob("*") if p.is_file()}


def apply(tree, name, reverse=False):
    args = ["git", "apply", "--whitespace=error"]
    if reverse:
        args.append("--reverse")
    subprocess.run(args + [str(ROOT / (name + ".patch"))], cwd=tree, check=True)


def check(source, names):
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp)
        shutil.copytree(source / SPLIT, tree / SPLIT)
        (tree / SERVER).parent.mkdir(parents=True)
        shutil.copyfile(source / SERVER, tree / SERVER)
        original = digest(tree)
        for name in names:
            apply(tree, name)
        if digest(tree) == original:
            raise RuntimeError("No files changed")
        for name in reversed(names):
            apply(tree, name, reverse=True)
        if digest(tree) != original:
            raise RuntimeError("Source mismatch after reversal")
        print("PASS", *names)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python3 tests/check_stack.py <pristine Strata v0.2.33>")
    for size in range(1, len(PATCHES) + 1):
        for subset in itertools.combinations(PATCHES, size):
            check(Path(sys.argv[1]), subset)
