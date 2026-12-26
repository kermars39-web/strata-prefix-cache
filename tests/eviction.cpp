#include "policy.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <random>
#include <vector>

using std::size_t;

struct State {
    size_t bytes;
    size_t total() const { return bytes; }
};

struct Entry {
    long used;
    bool root;
    unsigned root_hits;
    size_t len;
    const State* kv;
    std::vector<const State*> ckpts;
};

using Entries = std::vector<Entry>;

// Full stable sort from e96e464, kept as the reference for both tests and timings.
size_t reference(const Entries& entries, long now, size_t budget) {
    std::vector<size_t> order;
    for (size_t i = 0; i < entries.size(); ++i) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](size_t i, size_t j) {
        return entries[i].used > entries[j].used;
    });
    size_t left = budget / 8, oldest = order.back();
    for (auto i : order) {
        const auto& c = entries[i];
        if (c.root && c.root_hits >= 2 && now - c.used <= 128 && c.len >= 512 && c.len <= 16384) {
            size_t cost = c.kv->total();
            for (auto ck : c.ckpts) cost += ck->total();
            if (cost <= left) {
                left -= cost;
                continue;
            }
        }
        oldest = i;
    }
    return oldest;
}

constexpr State small{100}, large{300};

void check() {
    using prefix_policy::victim;
    const Entry root{0, true, 2, 512, &small, {}}, cold{0, false, 0, 512, &small, {}};
    assert(victim(Entries{cold, cold}, 128, 0) == 1);
    assert(victim(Entries{root, cold}, 128, 0) == 1);
    assert(victim(Entries{cold, root}, 128, 800) == 0);
    assert(victim(Entries{cold, root}, 129, 800) == 1);
    assert(victim(Entries{root, root}, 128, 800) == 1);   // first equal-time root is protected
    assert(victim(Entries{root, root}, 128, 1600) == 1);  // all protected
    Entry costly{1, true, 2, 16384, &small, {&large}};
    assert(victim(Entries{root, costly}, 128, 3199) == 1);  // skip, still protect root
    assert(victim(Entries{root, costly}, 128, 3200) == 0);  // newest consumes the cap

    std::mt19937 rng(12345);
    const size_t lengths[]{511, 512, 513, 16383, 16384, 16385};
    for (int trial = 0; trial < 20000; ++trial) {
        Entries entries(1 + rng() % 96);
        for (auto& c : entries) {
            c = {long(rng() % 8), rng() % 3 != 0, unsigned(rng() % 4),
                 lengths[rng() % 6], rng() % 2 ? &small : &large, {}};
            c.ckpts.assign(rng() % 3, &small);
        }
        const long now = (trial % 2) ? 130 : 8;
        const size_t budget = rng() % 32000;
        assert(victim(entries, now, budget) == reference(entries, now, budget));
    }
    std::puts("PASS eviction ties, checkpoints, boundaries and 20000 randomized comparisons");
}

void benchmark() {
    using Clock = std::chrono::steady_clock;
    for (size_t n : {16, 64, 1024}) {
        for (size_t hot : {size_t(0), n / 16, n}) {
            std::mt19937 rng(42);
            Entries entries;
            for (size_t i = 0; i < n; ++i)
                entries.push_back({long(rng() % 128), i < hot, 2, 512, &small, {}});
            const size_t repeats = 262144 / n;
            double before[9], after[9];
            auto measure = [&](auto pick) {
                volatile size_t sum = 0;
                const auto start = Clock::now();
                for (size_t i = 0; i < repeats; ++i)
                    sum += pick(entries, 128, 800 * (i % (hot + 1)));
                const auto elapsed = Clock::now() - start;
                return std::chrono::duration<double, std::nano>(elapsed).count() / repeats;
            };
            for (int run = 0; run < 9; ++run) {
                if (run % 2 == 0) before[run] = measure(reference);
                after[run] = measure(prefix_policy::victim<Entries>);
                if (run % 2 != 0) before[run] = measure(reference);
            }
            std::sort(before, before + 9);
            std::sort(after, after + 9);
            std::printf("n=%zu eligible=%zu median ns/selection full=%.0f filtered=%.0f\n",
                        n, hot, before[4], after[4]);
        }
    }
}

int main(int argc, char**) {
    check();
    if (argc > 1) benchmark();
    return 0;
}
