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

The public patch omits the test system's Qwen4 split geometry, Turing kernel changes, draft tuning, scheduling and API gateway. Upstream v0.2.33 names its four-card split build target `strata-split-4`. The tested Qwen4 service used a different target. Do not assume the stock target supports those weights. This repository does not distribute a model or a ready-to-run Qwen4 binary.

## References

- [Strata v0.2.33](https://github.com/Niko1221/Strata/tree/4f07a6b1821ddb9f367ed113d68341d7761b1ceb)
- [Qwen4-35B-A3B](https://huggingface.co/Qwen/Qwen4-35B-A3B)
- [Heretic GGUF model card](https://huggingface.co/synthetic0x/Qwen4-35B-A3B-Heretic-GGUF)

### Optional clean-source compile check

On Linux with a CUDA development toolkit, CMake, a supported C++ compiler and Ninja, run the following after applying the patch. This only checks compilation of the upstream four-card target. It does not install or start a service.

```sh
cmake -G Ninja -S upstream/engine -B build \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CUDA_ARCHITECTURES=75 \
  -DSTRATA_ENABLE_CUDA=ON -DSTRATA_BUILD_TESTS=OFF \
  -DSTRATA_GEOMETRY=q4_lite -DSTRATA_BUILD_SPLIT=ON \
  -DSTRATA_SPLIT_CARDS=4 -DSTRATA_SPLIT_ARCH=75 -DSTRATA_WERROR=OFF
cmake --build build -j 4 --target strata-split-4
```
