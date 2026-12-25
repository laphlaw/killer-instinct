#!/usr/bin/env python3
"""Package the modern stage pack without changing its runtime asset bytes."""

import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.presentation.stages import package_stages

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--content-root", type=Path, default=ROOT / "content")
p.add_argument("--output", type=Path)
p.add_argument("--catalog", type=Path)
a = p.parse_args()
if a.output is None and a.catalog is None:
    p.error("Provide --output and/or --catalog")
package_stages(a.content_root, a.output, a.catalog)
