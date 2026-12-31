"""Generate the projects link's static thumbnail from real landmark coordinates."""

import sys
from collections import defaultdict
from pathlib import Path

groups = defaultdict(list)
for line in Path(sys.argv[1]).read_text().splitlines()[:1250]:
    word, x, y, group, *_ = line.split()
    groups[int(group)].append(f"M{round(int(x) / 328)} {round(int(y) / 655)}h.1")
palette = "#58d9c7 #c197ff #55c5ff #778eff #ff95bb #ec8dff #649cff #50e5c3 #ab91ff #ff947d #ffcc65 #72b3ff #46cfeb #a6df78".split()
print(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 100" fill="none" stroke-linecap="round">'
)
for i, paths in groups.items():
    print(f'<path stroke="{palette[i]}" d="{"".join(paths)}"/>')
print('<path d="M44 26Q64 33 92 77T130 50T160 80" stroke="#ffb358" opacity=".7"/>')
for x, y in [(44, 26), (92, 77), (130, 50), (160, 80)]:
    print(f'<circle cx="{x}" cy="{y}" r="2.6" stroke="#ffd791" fill="#f79042"/>')
print("</svg>")
