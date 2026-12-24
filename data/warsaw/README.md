# Warsaw • Piłsudski Square

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright).
The derived map database in this folder (`map.json` and `extra.json`) is distributed under the
[Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
The source is the Warsaw regional extract from [BBBike](https://download.bbbike.org/osm/bbbike/), downloaded on
14 December 2026 and clipped with a margin.
The origin is at 52.2415° N, 21.0126° E, on the edge of Piłsudski Square.

The playable square extends 2,000 metres in each direction. Coordinates are
azimuthal equidistant metres, with X east and Z south. Buildings intersecting
the edge retain their outlines. The ground is flat and stacked road decks are
simplified. Heights and uses are inferred where tags are incomplete. The
doorways, floor plans, furniture and signs are game approximations. This data
is unsuitable for navigation.

`extra.json` lists buildings that lie wholly underground, which the Unreal game leaves out.
The packaged game carries both files, and needs no map service.
