# Moscow • Revolution Square

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright).
The derived map database in this folder (`map.json` and `extra.json`) is distributed under the
[Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
The source is the OpenStreetMap API v0.6 map endpoint, downloaded on 13 December 2026 as adjacent
extracts with a small margin.
The origin is at 55.757° N, 37.62° E, by Revolution Square.

The playable square extends 2,000 metres in each direction. Coordinates are
azimuthal equidistant metres, with X east and Z south. Buildings intersecting
the edge retain their outlines. The ground is flat and stacked road decks are
simplified. Heights and uses are inferred where tags are incomplete. The
doorways, floor plans, furniture and signs are game approximations. This data
is unsuitable for navigation.

`extra.json` lists buildings that lie wholly underground, which the Unreal game leaves out. The Moskva comes from the same extract (`extra.json`); the browser game's map leaves it out.
The packaged game carries both files, and needs no map service.
