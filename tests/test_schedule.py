"""Synthetic wait queues for the server policy. No GPU or running service required."""
from serve.server import StrataEngine
import threading
import unittest
CEILING = 10

class Bounds(unittest.TestCase):

    def setUp(self):
        self.e = object.__new__(StrataEngine)
        self.e.slot_cv = threading.Condition()
        self.e.wait_lens = []

    def apply(self, n, i, queue):
        self.e.wait_lens = [[k, 0, True, None, None] for k in queue]
        return self.e._bounded_yield(n, i)

    def test_first_two_match_upstream(self):
        for n in (1, 128, 1024, 65535, 65536, 127717, 262143):
            for i in range(2):
                for q in ([], [1], [n // 2], [n // 2 + 1], [n], [125000, 450]):
                    self.assertEqual(self.apply(n, i, q), any((v * 2 <= n for v in q)))

    def test_idle_or_peer(self):
        for i in range(10):
            self.assertFalse(self.apply(262144, i, []))
            self.assertFalse(self.apply(127717, i, [88000, 106747]))

    def test_short_prompt_budget(self):
        for i in range(2, 10):
            self.assertFalse(self.apply(65535, i, [1]))
            self.assertFalse(self.apply(8192, i, [1024]))

    def test_interactive_only(self):
        for i in range(2, CEILING):
            for n in [65536, 127717, 262143]:
                self.assertTrue(self.apply(n, i, [1024]))
                self.assertTrue(self.apply(n, i, [12000, 36]))
                self.assertFalse(self.apply(n, i, [1025, 2048]))

    def test_finite_budget(self):
        for i in range(CEILING, 500):
            self.assertFalse(self.apply(258971, i, [42] * 20))

    def test_bound_total(self):
        for n, waiting, permitted in [(2000, [60], 2), (65535, [60], 2), (65536, [60], CEILING), (262144, [1025], 2), (262144, [42], CEILING)]:
            self.assertEqual(sum((self.apply(n, i, waiting) for i in range(80))), permitted)
if __name__ == '__main__':
    unittest.main()
