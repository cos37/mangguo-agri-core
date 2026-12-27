# -*- coding: utf-8 -*-
"""运行 SerialShell 的全部 Python 测试（可选 C 主机测试：需 gcc）。"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
for path in (ROOT, HERE, os.path.join(ROOT, "vendor")):
    if path not in sys.path:
        sys.path.insert(0, path)


def main():
    loader = unittest.TestLoader()
    suite = loader.discover(HERE, pattern="test_*.py", top_level_dir=HERE)
    runner = unittest.TextTestRunner(verbosity=2)
    result = runner.run(suite)
    print("")
    print("SUMMARY: run=%d failures=%d errors=%d skipped=%d" % (
        result.testsRun, len(result.failures), len(result.errors),
        len(result.skipped)))
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
