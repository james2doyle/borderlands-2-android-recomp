#!/usr/bin/env python3
"""Offline tests for Perfetto MAIN MENU trace summarization."""

import unittest

from summarize_menu_trace import _csv_rows, _typed, build_queries


class MenuTraceSummaryTests(unittest.TestCase):
    def test_queries_are_scoped_to_app_and_requested_window(self):
        queries = build_queries(21014, 30.0)
        self.assertIn("30000000000", queries["app_cpu"])
        self.assertIn("p.pid = 21014", queries["app_cpu"])
        self.assertIn("p.pid = 21014", queries["thread_cpu"])
        self.assertIn("p.pid = 21014", queries["heap_dumps"])
        self.assertIn("s.ts < b.win_end", queries["leaf_symbols"])

    def test_csv_rows_preserve_empty_thread_names_and_convert_numbers(self):
        rows = _typed(_csv_rows("tid,thread_name,cpu_s\n13132,,29.77\n"))
        self.assertEqual(rows, [{"tid": 13132, "thread_name": None, "cpu_s": 29.77}])


if __name__ == "__main__":
    unittest.main()
