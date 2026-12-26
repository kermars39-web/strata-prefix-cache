# What was measured

## Synthetic replay on four Tesla T4 GPUs

A separate customized build of the Strata split engine served Qwen4-35B-A3B (Heretic IQ4_XS) with a 32 GiB host cache, four slots and High reasoning. Both runs used the same synthetic sequence. The numbers below describe a single run per version. No user data or machine logs are included.

| Responses API request | Input tokens | Previous policy, reused | Patched policy, reused | Patched input processing |
|---|---:|---:|---:|---:|
| First question | 651 | 0 | 0 | 679 ms |
| Change the question | 651 | 0 | 634 | 188 ms |
| Change it again | 651 | 0 | 634 | 186 ms |
| Return after six other prefixes | 651 | 0 | 634 | 247 ms |

The 679 ms and 188 ms values compare a cold request and a warm request **within the patched run**. They measure engine input processing only. The observations do not establish a percentage reduction for end-to-end latency. First-time snapshot creation has a cost. A separate short conversation replay restored a 647-token checkpoint from host memory.

## Recreate the workload

The Responses API workload used a developer message and a user message. Send full input with storage off and High reasoning. Reuse the same server throughout. Use a fresh cache for each policy if you run both. Configure your own authorized test service.

```python
def sample(label, i):
    prefix = (label + "\nRead silently. Output only OK.\n"
              + " neutral information." * 202)
    return [
        {"role": "developer", "content": prefix},
        {"role": "user", "content": f"Test {i}. Reply only OK."},
    ]

sequence = [sample("River", i) for i in (1, 2, 3)]
sequence += [sample(label, i) for i, label in
             enumerate(["Tree", "Sun", "Moon", "Sky", "Sand", "Wind"], 10)]
sequence.append(sample("River", 4))
```

Record input tokens, cached input tokens, and prompt processing time separately. The three groups of three rows in `tests/fixture.ids` are the first three River questions rendered with system, developer and user roles respectively. The template maps developer to system. The final group is a negative control for independent root creation. The numbers are synthetic token IDs, each row a full prompt. Version or template changes may move the boundaries.

## Build scope

The CPU harness compiles the patched cache methods against simulated storage. It checks role boundaries, byte-budget pressure, aging and recovery of snapshots. The simulation uses a simplified byte cost. It cannot establish real GPU speed or memory safety under production load.

The v0.1.0 cache patch alone omits the hardware and scheduling changes. For v0.2.0 see the [four-card build guide](GUIDE.md). Upstream v0.2.33 names its four-card split build target `strata-split-4`. The tested Qwen4 service used a different target. Do not assume the stock target supports those weights. This repository does not distribute a model or a ready-to-run Qwen4 binary.

## Mixed workloads on a separate customized service

These historical observations compare two service builds with multiple changes. They cannot isolate the effect of the scheduler or the SM75 kernel. The public patch set has not been benchmarked on live GPUs.

| Test | Short time to first token, before → after | Document time to first token, before → after |
|---|---:|---:|
| HTTP, one short question during 99,979 input tokens | 48.00 → 1.62 s | 54.62 → 52.45 s |
| Direct server, five short questions during 127,717 input tokens | 48.95 → 1.23 s (median) | 66.71 → 70.55 s |

In the second test the long request waited 3.84 seconds longer. For a local comparison, repeat the same synthetic document with fixed arrival offsets and fresh cache state. Record both latencies, total completion time and failure counts. Vary one patch or flag at a time.

## CPU eviction selection

Run `python3 tests/check.py upstream --benchmark` on the pinned checkout described in the [guide](GUIDE.md). The test compares the full stable sort from `e96e464` against the patched selector. Both select the same victim in the boundary tests and 20,000 seeded randomized cases.

The synthetic benchmark reuses fixed entry sets, varies the protection budget and alternates the order of the two implementations. Each cell shows the median elapsed nanoseconds per selection across nine batches on macOS arm64 with Apple Clang 21, C++17 and `-O2`. The dense case deliberately uses tied timestamps.

| Parked entries | Eligible roots | Full sort (ns) | Filtered sort (ns) |
|---:|---:|---:|---:|
| 16 | 0 | 227 | 18 |
| 16 | 1 | 233 | 48 |
| 16 | 16 | 239 | 146 |
| 64 | 0 | 708 | 67 |
| 64 | 4 | 718 | 101 |
| 64 | 64 | 768 | 564 |
| 1,024 | 0 | 28,775 | 1,016 |
| 1,024 | 64 | 28,530 | 1,546 |
| 1,024 | 1,024 | 29,080 | 11,424 |

Each choice scans all entries and sorts only the eligible indices. With no eligible roots the algorithm uses constant extra space. When every entry qualifies it still sorts the entire set. These timings cover the selector alone. The test excludes cache size accounting, erasing entries, copying KV data and GPU inference. Real savings depend on how often eviction runs and how many entries compete for protection.

## References

- [Strata v0.2.33](https://github.com/Niko1221/Strata/tree/4f07a6b1821ddb9f367ed113d68341d7761b1ceb)
- [Qwen4-35B-A3B](https://huggingface.co/Qwen/Qwen4-35B-A3B)
- [Heretic GGUF model card](https://huggingface.co/synthetic0x/Qwen4-35B-A3B-Heretic-GGUF)

### Optional compile check for the cache patch alone

On Linux with a CUDA development toolkit, CMake, a supported C++ compiler and Ninja, run the following after applying the patch. This only checks compilation of the upstream four-card target. It does not install or start a service.

```sh
cmake -G Ninja -S upstream/engine -B build \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CUDA_ARCHITECTURES=75 \
  -DSTRATA_ENABLE_CUDA=ON -DSTRATA_BUILD_TESTS=OFF \
  -DSTRATA_GEOMETRY=q4_lite -DSTRATA_BUILD_SPLIT=ON \
  -DSTRATA_SPLIT_CARDS=4 -DSTRATA_SPLIT_ARCH=75 -DSTRATA_WERROR=OFF
cmake --build build -j 4 --target strata-split-4
```
