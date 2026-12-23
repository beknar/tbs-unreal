"""The mapped cities, and what differs between them. Plain Python: the layout, the editor scripts and the drawings all read this.

Choose one with the environment variable TBS_CITY, or as the first argument of a script run by hand.
Units are metres, with y pointing south.
"""
import os
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SQUARE = 128                # the streaming squares; buildings are grouped by them

# How often each wall family appears, by height: up to 9.5 m, up to 25, up to 70, and above.
SEATTLE = None              # the first city keeps the rule it was built with
PARIS = (["pale", "stone", "creative", "pale"], ["pale"] * 5 + ["stone"] * 3 + ["civic"] * 2 + ["homes"], ["pale", "stone", "civic", "pale", "grid", "homes"], ["grid", "stone", "blue"])
BERLIN = (["creative", "hotel", "pale"], ["pale"] * 3 + ["homes"] * 3 + ["civic"] * 2 + ["stone"] * 2 + ["hotel", "brick", "grid"], ["grid", "stone", "civic", "homes", "green", "pale"], ["grid", "blue", "stone", "brick"])
WARSAW = (["creative", "pale", "hotel"], ["homes"] * 3 + ["pale"] * 3 + ["civic"] * 2 + ["hotel", "green", "stone"], ["homes", "civic", "grid", "green", "stone", "pale"], ["blue", "grid", "green", "blue"])
MOSCOW = (["creative", "pale", "stone"], ["pale"] * 4 + ["stone"] * 3 + ["civic"] * 2 + ["brick"] * 2 + ["hotel"], ["stone", "civic", "brick", "pale", "grid", "homes"], ["stone", "blue", "pale", "grid"])
MIDTOWN = (["brick", "stone", "hotel", "creative"], ["brick"] * 4 + ["stone"] * 2 + ["hotel", "pale", "civic"], ["stone", "brick", "civic", "brick", "hotel", "grid", "pale", "green"], ["blue", "grid", "stone", "blue", "green", "grid", "stone"])

PLACES = {
    # tanks: wooden water tanks on the roofs, as in America.
    # walk: metres around the start where enemies know their way, 130 unless a large square needs more.
    # half: how far the map reaches; hills: how high the land beyond rises; woods: square metres of park for each tree of ours.
    "seattle": dict(level="L_Seattle", tanks=True, name="Seattle", half=1000, tile=200, start=(0, 11), plaza="Westlake Park", looks=SEATTLE, hills=1.0),
    "warsaw": dict(level="L_Warsaw", walk=200, name="Warsaw", half=2000, tile=400, start=(0, 11), looks=WARSAW, hills=0.16),
    "moscow": dict(level="L_Moscow", name="Moscow", half=2000, tile=400, start=(0, 11), looks=MOSCOW, hills=0.2, woods=260),
    "berlin": dict(level="L_Berlin", name="Berlin", half=2000, tile=400, start=(-10, 39), looks=BERLIN, hills=0.14, woods=260),
    "paris": dict(level="L_Paris", walk=200, name="Paris", half=2000, tile=400, start=(14, 17), looks=PARIS, hills=0.28, mansards=True),
    "midtown": dict(level="L_Midtown", tanks=True, name="New York", half=2000, tile=400, start=(0, 11), looks=MIDTOWN, hills=0.2, woods=260),
}


def chosen():
    """The id of the city this process works on."""
    words = [a for a in sys.argv[1:] if a.isalpha()] if Path(sys.argv[0]).suffix == ".py" else []
    name = os.environ.get("TBS_CITY") or (words[0] if words else "seattle")
    if name not in PLACES:
        raise SystemExit(f"no city called {name}: {', '.join(PLACES)}")
    return name


def folder(name):
    """Where a city's layout goes."""
    return REPO / "Saved/cities" / name
