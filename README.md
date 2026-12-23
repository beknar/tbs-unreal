# The Beautiful Syndicate (Unreal Engine 5.9)

The Unreal version of the browser game in `E:\code\tbs-threejs`. The plan, targets and
decisions are in that repository's `unreal-plan.md`.

## Rules

- **The engine is shared.** It is UE 5.9.0, changelist 60738873, at
  `E:\Program Files\Epic Games\UE_5.9`. Other projects in development use it. Do not update
  it, edit it or install plugins into it. Plugins go in this project's `Plugins` folder.
- **`E:\code\claude-ue5` is read-only from here.** Copy from it; never move or save into it.
- **The goal is 30 fps with everything on:** Nanite, Lumen with hardware ray tracing, virtual
  shadow maps, MegaLights and Substrate, with Lumen and shadows at Epic, at 1440p upscaled
  on an RTX 3060. Turning a feature off needs the user's approval. When a frame runs long, only
  the internal resolution drops, from 67 % to no less than 50 % (`Config/DefaultEngine.ini`).
- **Licensed packs stay out of git,** so a fresh clone does not run until the packs are copied in and the maps built.
  Only `Content/TBS` is ours. `builds/` holds cooked
  pack content, so it stays out too.

## Commands

Close this project's editor before building or packaging. Other projects' editors can stay
open, though they lower measured frame rates.

| Command | What it does |
|---|---|
| `python pipeline/copy_packs.py` | Copies the packs in `pipeline/packs.json` and everything they reference, checked by hash. Safe to run again |
| `pipeline\build.ps1` | Builds the editor module |
| `pipeline\editor_script.ps1 <script.py>` | Runs an editor Python script without a window |
| `python pipeline/building_kit.py` | Checks every building layout for gaps, without Unreal |
| `pipeline\preview.ps1 -Map L_Buildings` | Pictures of a map without packaging. Ignore its frame rates. `-Rooms` visits one building of each kind |
| `pipeline\test.ps1` | Every check that needs no playing: 204 seeded cities, all 62 powers and stamina against the browser game's own code, plus signals, pavements, routes, rooms, map data and the rendering features (`-Only Seeds` for one) |
| `pipeline\package.ps1` | Builds, cooks and packages to `builds\Shipping` |
| `pipeline\perf.ps1 -Map L_Packs` | Measures a packaged map into `docs\perf` |
| `pipeline\playtest.ps1 -Hands keys` | Plays by itself: the classes, both contracts, free roam with its people and traffic, the map, the options, buildings, lifts and a trip to each city (`-Hands pad` for a controller, `-Packaged` for the packaged game, `-Map L_Seeds -Seed delta-23` for a seeded city, `-From "free roam"` to start part-way, `-Script powers` to cast all 62 powers instead) |
| `pipeline\editor_script.ps1 pipeline\check_references.py` | Lists assets that something needs but that are not on disk (`Saved\missing.json`) |

## Measuring

Start the packaged game with `-TBSPerf=<report.json>` (`perf.ps1` does this). It visits each
actor tagged `TBSPerf` (the second tag is the place's name), settles, measures, takes a
picture and quits. The report includes the feature settings read back from the running game,
so check them before trusting a frame rate.

It also counts buildings that are missing, or drawn twice while the map streams. Both must be 0.
`b_flight` flies 2.5 km across Seattle at 60 m/s and `a_long_sprint` runs down its longest street.

## Maps

- `L_Empty`: a lit ground plane, the cost of the renderer alone.
- `L_Packs`: pieces of every pack and each hero, to prove the content loads and cooks.

- `L_Buildings`: a 176 m street of ten common buildings.
- `L_Seattle`: all of Seattle's 1,203 buildings, with the first contract in Westlake Park. The default map.
- `L_Seeds`: the classic district and every typed seed. The city grows when the map opens.

`pipeline/make_setup_maps.py` rebuilds the first two and `pipeline/make_buildings.py` the third.

### How the cities work

- **Seattle streams.** Each building is one actor, loaded within 320 m in squares of 128 m, and has a
  plain stand-in that is always there. A building hides its stand-in when it arrives (`UTBSInteriors`).
  The ground and the trees never unload.
- **Beyond Seattle's edge** the streets carry on for 1.7 km past about 7,500 plain buildings, repeated from the
  stand-ins, with the bay to the south-west and hills behind (`pipeline/seattle_edge.py`). Nobody can walk there.
- **The hero is our copy of the pack's model** with one build setting changed, so it keeps the normals in its file.
  Without that, lamps show up flat patches on the hair and arms.
- **Seeded cities are built in the game.** `TBSSeedPlan` works out the plan exactly as the browser game
  does, and `TBSSeedCity` raises it from the same wall pieces. A change to the browser's generator
  must be repeated there; `test.ps1` shows whether it was.
- **Rooms are furnished as you come near,** in both: the storey you are on, the ground floors behind the
  nearest doors, and the next storey while you are on the stairs. `TBSSite` holds the rules.
  Century Square and Urban Outfitters are furnished by hand in the pipeline instead.

- **People and traffic** follow lines worked out with the streets: pavements for people, lanes for cars, and the
  junctions whose lights they obey (`TBSCrowd`, `TBSTraffic`). Only those near the player exist.
- **Powers** are one table in `TBSPowers.cpp`, checked against the browser game's by `test.ps1`.

### Rebuilding Seattle

`data/seattle/map.json` comes from OpenStreetMap (ODbL, see its README). The game shows the credit.

    python -m venv .venv
    .venv\Scripts\pip install shapely pillow
    .venv\Scripts\python pipeline/seattle_layout.py             streets, buildings, props: Saved/seattle.json
    .venv\Scripts\python pipeline/draw_layout.py 110            a picture of the layout from above
    python pipeline/make_audio.py                               sounds, needs FFmpeg and the browser game
    pipeline\editor_script.ps1 pipeline\make_characters.py      animations fitted to the hero
    .venv\Scripts\python pipeline/stand_medic.py               the Medic, 1.70 m tall: Saved/medic.glb
    pipeline\editor_script.ps1 pipeline\make_classes.py        the same for the other three classes
    pipeline\editor_script.ps1 pipeline\bright_effects.py      makes the packs' effects visible in sunlight; repeat after copy_packs.py
    pipeline\editor_script.ps1 pipeline\probe_props.py          sizes of props and parts of cars
    pipeline\editor_script.ps1 pipeline\make_seattle.py         the map itself, about 3 minutes
    .venv\Scripts\python pipeline/export_families.py           wall families for the seeded cities
    pipeline\editor_script.ps1 pipeline\make_seeds.py           the map for seeded cities, after Seattle

If most meshes change, delete `Content/Derived/Seattle` first: making them afresh is much faster than
replacing them. The map's actors are in `Content/__ExternalActors__`, which git ignores as well.

What these make from licensed packs goes to `Content/Derived`, which git ignores.

## Buildings

`pipeline/building_kit.py` wraps the `City` pack's pieces around a rectangular footprint: panels
every 4 m and 1 m corners, so a side is 4n + 2 m long. To add a type, write a function like
`glass_tower` and add it to `NORTH` or `SOUTH`. `ATBSBuilding` holds the result as instances.
The blue reflective glass is ours (`Content/TBS/Materials/MI_Glass_Blue_*`).
