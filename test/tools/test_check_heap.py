from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import check_heap  # noqa: E402

LOG = """BASALT APP MEMORY USAGE
Total footprint in RAM:         57636 bytes / 64.0KB
Free RAM available (heap):      7900 bytes
-------------------------------------------------------
FLINT APP MEMORY USAGE
Total footprint in RAM:         57776 bytes / 64.0KB
Free RAM available (heap):      7760 bytes
"""


class CheckHeapTest(unittest.TestCase):
    def test_threshold_is_startup_allocation_plus_margin(self):
        self.assertEqual(check_heap.MIN_FREE_HEAP_BYTES,
                         check_heap.STARTUP_ALLOCATION_BYTES + check_heap.MARGIN_BYTES)

    def test_verdicts(self):
        limit = check_heap.MIN_FREE_HEAP_BYTES
        self.assertEqual(check_heap.evaluate(limit - 1), "fail")
        self.assertEqual(check_heap.evaluate(limit), "warn")
        self.assertEqual(check_heap.evaluate(limit + check_heap.WARN_WITHIN_BYTES - 1), "warn")
        self.assertEqual(check_heap.evaluate(limit + check_heap.WARN_WITHIN_BYTES), "ok")

    def test_reads_the_sdk_report_for_one_platform(self):
        self.assertEqual(check_heap.report_free_heap(LOG, "flint"), 7760)
        self.assertEqual(check_heap.report_free_heap(LOG, "basalt"), 7900)
        self.assertIsNone(check_heap.report_free_heap(LOG, "emery"))


if __name__ == "__main__":
    unittest.main()
