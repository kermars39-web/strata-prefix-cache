# Mixed workloads on four Tesla T4s

These are experimental source patches for [Strata v0.2.33](https://github.com/Niko1221/Strata/tree/4f07a6b1821ddb9f367ed113d68341d7761b1ceb). Use a disposable checkout. Run each section from this repository root in Bash. Stop on any failure.

## 1. Pick the patches

| File | Changes | When to use it |
|---|---|---|
| [bounded-yield.patch](bounded-yield.patch) | Python server | Short prompts wait behind long document reads |
| [t4-split.patch](t4-split.patch) | CUDA split engine, loader and build target | Qwen4-35B-A3B on four SM75 cards |
| [prefix-cache.patch](prefix-cache.patch) | Split session and eviction policy | Sessions share an exact leading system prefix |

Each applies independently. For all three, keep the order below because two touch the same session source. Omit unwanted names in both loops. Use Git, Python 3.10+ and a C++17 compiler. For a fresh checkout run the clone command once.

```bash
set -e
git clone --branch v0.2.33 --depth 1 https://github.com/Niko1221/Strata.git upstream
test "$(git -C upstream rev-parse HEAD)" = 4f07a6b1821ddb9f367ed113d68341d7761b1ceb
test -z "$(git -C upstream status --porcelain)"
python3 tests/check_stack.py upstream
python3 tests/check.py upstream
for p in t4-split prefix-cache bounded-yield; do
  git -C upstream apply --check "../$p.patch"
  git -C upstream apply "../$p.patch"
done
```

## 2. Check scheduling

The first two yields follow the original half-length rule. After those, a text prefill of at least 65,536 tokens may yield up to eight additional times while a request of at most 1,024 tokens waits. The server still needs a suitable boundary and resources to make progress. The cap limits interruptions, with no guarantee of a maximum wait time. Embedding requests keep their existing exclusion at the yield sites. This does not interrupt ongoing token generation.

With the scheduling patch applied, use an isolated Python environment with the upstream terminal dependencies.

```bash
python3 -m venv .venv
.venv/bin/python -m pip install -r upstream/terminal/requirements.txt
PYTHONPATH=upstream/terminal:tests .venv/bin/python -B -m unittest \
  test_schedule serve.test_parallel_yield serve.test_yield_accounting \
  serve.test_admit_order serve.test_parallel serve.test_qwen4_parallel serve.test_qwen4_kind
```

The six new tests exercise the actual server predicate with synthetic wait queues. The remaining tests are upstream regressions. Measure both short and long requests with your own traffic mix.

## 3. Build the four-card target

Use Linux, a CUDA development toolkit with SM75 support, CMake and Ninja. The validation build uses GCC 13.3 and CUDA 13.0.88. Start in a new build directory with the T4 patch applied.

```bash
cmake -G Ninja -S upstream/engine -B build-t4 \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CUDA_ARCHITECTURES=75 \
  -DSTRATA_ENABLE_CUDA=ON -DSTRATA_BUILD_TESTS=OFF \
  -DSTRATA_GEOMETRY=q4_lite -DSTRATA_BUILD_SPLIT=ON \
  -DSTRATA_SPLIT_CARDS=4 -DSTRATA_SPLIT_ARCH=75 \
  -DSTRATA_SPLIT_Q4_LITE=ON -DSTRATA_WERROR=OFF
cmake --build build-t4 -j 4 --target sfnx-q4-c4
build-t4/src/split/sfnx-q4-c4 --help
```

Check for `NCARD=4 ARCH=sm_75 Q4_LITE=1` on a machine with the driver runtime. This target supports the Qwen4 split geometry, merged GGUF tensor views, optional separate PLE data and the MTP draft path. Use trusted, matching weights and MTP assets. DFlash2 and alternative GPU configurations are outside this guide. The split CLI consumes but ignores the values of `--layer-split`, `--native-dense-gguf`, `--peer-device` and `--mtp-hnorm`. Do not rely on these options to configure this target.

For an A/B comparison, set `FNX_PFX_GDN_TC=1 FNX_PFX_GDN_TC75=1` in the environment of a fresh test engine. The SM75 tensor-core scan requires a chunk of at least 1,024 rows and compatible device resources. Smaller chunks take the fallback path. Disable the scan with `FNX_PFX_GDN_TC=0` in a separate run. Keep input, batch, weights and decoding options fixed. Check output quality and memory use before comparing prefill time. The 1,024-row condition is independent of the scheduler's prompt length rule.

## 4. Undo

Stop the test processes. In the disposable checkout, reverse only the patches you applied.

```bash
for p in bounded-yield prefix-cache t4-split; do
  git -C upstream apply --reverse --check "../$p.patch"
  git -C upstream apply --reverse "../$p.patch"
done
git -C upstream diff --exit-code
```

Rebuild in a new directory or return to a known-good binary. Reversing the diff does not change existing binaries or running processes.

## Attribution

The split engine and server are based on Niko1221/Strata and its contributors. The Turing scan adapts [old-llm's Strata PR #9937](https://github.com/Niko1221/Strata/pull/9937) (commit `cf8fd8fe88676d6a6a92a3121ea53984ed07e18a`) to card-local head slices. The adapter and upstream work share the [MIT license](LICENSE). Model licenses apply separately.
