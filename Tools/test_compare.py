from fractions import Fraction
import unittest

from .compare import classify, tally


class ComparisonTests(unittest.TestCase):
    def test_boundary(self):
        for a, b in [(100, 103), (103, 100), (100, 100)]:
            self.assertEqual(classify(a, b, 3), 1)
        self.assertEqual(classify(100, 104, 3), 0)
        self.assertEqual(classify(104, 100, 3), 2)

    def test_exact(self):
        self.assertEqual(tally([(100, 101, 1), (100, 100, 1), (101, 100, 1)], 0), [1, 1, 1])

    def test_fractional(self):
        self.assertEqual(classify(200, 201, Fraction('0.5')), 1)
        self.assertEqual(classify(200, 201, Fraction('0.49')), 0)
