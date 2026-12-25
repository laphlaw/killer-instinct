"""Compare two sets of build results and describe the difference.

A result is {part: {'artifacts': {name: hash}, 'objects': {name: hash}}}.
Artifacts decide the verdict. Objects only show where a difference came from.
"""

SAME, DIFFERENT = "SAME", "DIFFERENT"
OBJECTS_LISTED = 12


class CannotCompare(Exception):
    """The builds do not support a verdict."""


def changed(base, head):
    """Return the names whose hash differs or exists on one side only."""
    return sorted(name for name in {*base, *head} if base.get(name) != head.get(name))


def check(results, label):
    """Reject results that could produce a SAME without proving anything."""
    for part, result in results.items():
        if not result["artifacts"]:
            raise CannotCompare(f"{label}: {part} built nothing")
    # A build setting that no longer exists silently builds the normal game.
    seen = {}
    for part in ("game", "profiles"):
        for name, value in results.get(part, {"artifacts": {}})["artifacts"].items():
            if not name.endswith(".stripped"):
                continue
            if value in seen:
                raise CannotCompare(
                    f"{label}: {name} equals {seen[value]}; a profile setting may be gone"
                )
            seen[value] = name


def describe(base, head, name):
    if name not in base:
        return f"{name}: only in head"
    if name not in head:
        return f"{name}: only in base"
    return f"{name}: {base[name][:12]} -> {head[name][:12]}"


def compare(base, head):
    """Return (verdict, report lines) for two results with the same parts."""
    if set(base) != set(head) or not base:
        raise CannotCompare("The two sides built different parts")
    check(base, "base")
    check(head, "head")
    lines, verdict = [], SAME
    for part in base:
        before, after = base[part], head[part]
        names = changed(before["artifacts"], after["artifacts"])
        lines.append(
            f"{part:<11} {len(after['artifacts']):>3} compared  "
            f"{f'{DIFFERENT} ({len(names)})' if names else SAME}"
        )
        if not names:
            continue
        verdict = DIFFERENT
        lines += [
            f"    {describe(before['artifacts'], after['artifacts'], name)}" for name in names
        ]
        objects = changed(before["objects"], after["objects"])
        if objects:
            more = len(objects) - OBJECTS_LISTED
            lines.append(
                "    objects that differ: "
                + ", ".join(objects[:OBJECTS_LISTED])
                + (f" and {more} more" if more > 0 else "")
            )
    return verdict, lines
