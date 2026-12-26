# Strata patches for mixed Qwen4 workloads

Maintained by **kermars** · [中文说明](README.zh-CN.md) · [Build and test](GUIDE.md) · [Measurements](BENCHMARKS.md)

Three optional source patches for [Strata v0.2.33](https://github.com/Niko1221/Strata/releases/tag/v0.2.33). No model weights, hosted endpoint or client plug-in are included.

| Goal | Patch | Trade-off |
|---|---|---|
| Let short questions through during long document reads | [Bounded yielding](bounded-yield.patch) | A document may take longer to reach its first token |
| Run the Qwen4-35B-A3B split target on four Tesla T4 GPUs | [T4 split engine](t4-split.patch) | Requires a fresh CUDA build and matching assets |
| Reuse a system prefix after the active slot changes | [Short-prefix caching](prefix-cache.patch) | More host copies and memory pressure |

**Start with the [guide](GUIDE.md)** for the combined build, the six queue tests, and attribution to Strata and old-llm. The rest of this page covers the standalone cache patch from v0.1.0.

## The 13-token problem

In our Qwen4 test, the template inserted a 13-token reasoning header before the application's 621-token system message. The original engine considered only the first turn for a standalone cache entry. Lowering the threshold alone left a cache miss every time the user question changed.

The patch walks consecutive leading system/developer turns until the first eligible boundary. It stops at the first other role. In the synthetic test, 634 of 651 tokens became reusable across different questions. This depends on the template, exact token IDs and existing engine behavior.

## Test on CPU

Use a separate checkout with Git, Python 3.9+ and a C++17 compiler on Linux or macOS. Keep the upstream checkout's LF line endings. Run from the directory containing this README.

```sh
git clone --branch v0.2.33 --depth 1 https://github.com/Niko1221/Strata.git upstream
git -C upstream rev-parse HEAD
python3 tests/check.py upstream
```

Expected commit: `4f07a6b1821ddb9f367ed113d68341d7761b1ceb`. The runner verifies two original source digests, applies the patch in a temporary directory and compiles the actual cache methods against a simulated KV store. The included synthetic token IDs exercise system, developer and user inputs. The third PASS line checks eviction order against the original implementation, including 20,000 randomized cases. No model is required. Add `--benchmark` to measure [CPU selection time](BENCHMARKS.md#cpu-eviction-selection).

## Apply and undo

Start with a clean disposable checkout. Rebuild all split-engine objects after changing the cache struct. Never replace a running binary in place.

```sh
git -C upstream apply --check ../prefix-cache.patch
git -C upstream apply ../prefix-cache.patch
git -C upstream apply --reverse --check ../prefix-cache.patch
```

To undo the source changes, run `git -C upstream apply --reverse ../prefix-cache.patch` and rebuild. Keep a known-good binary for rollback. The default upstream build and the hardware used in the case study have different model support. See [build scope](BENCHMARKS.md#build-scope).

## Policy

- With host caching enabled, park conversations at 512 tokens and above. A short literal greeting alone will generally fall below that.
- A standalone leading system/developer state of 512–16,384 tokens becomes eligible for priority after two exact prefix reuses no more than 128 cache-clock ticks apart. Full user conversations retain ordinary eviction priority. A matching prompt can also reuse an ordinary longer checkpoint.
- Give recent eligible states priority up to one eighth of the host budget. Count checkpoints conservatively. Priority fades after 128 cache-clock ticks since the last hit. Ticks track cache activity, not wall-clock time.
- Prefix selection and eviction are separate. The cache sets aside no space in advance for priority roots. A request can still miss. Creating more snapshots costs host memory and copy time. Victim selection scans the parked set once and sorts only roots eligible for protection. With no eligible roots, it allocates no index array. Benchmark under memory pressure before adoption.

## Deployment limits

The role tokens are specific to this engine and template. A role label does not establish trust. Callers can provide system text, and the engine does not establish tenant isolation. Use separate cache domains for unrelated trust groups. Assess timing exposure and memory retention before using a shared service. Never include private prompts, credentials or production logs in issues.

## Credits and license

Based on [Niko1221/Strata](https://github.com/Niko1221/Strata) and its contributors. The upstream MIT notice is preserved in [LICENSE](LICENSE). The patch targets a historical revision. No claim of upstream endorsement or novelty relative to later revisions is made. Model and tokenizer files remain with their respective publishers.
