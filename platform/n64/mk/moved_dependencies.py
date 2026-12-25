"""Print GCC dependency files whose first input has moved."""

import sys
from pathlib import Path


for dependency in map(Path, sys.argv[1:]):
    with dependency.open() as f:
        rule = next(f, "").rstrip()
        while rule.endswith("\\"):
            rule = rule[:-1] + next(f, "").rstrip()
            if rule.partition(":")[2].split():
                break
    inputs = rule.partition(":")[2].split()
    if inputs and not Path(inputs[0]).is_file():
        print(dependency)
