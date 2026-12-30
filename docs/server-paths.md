# Fixed NPC routes

Store a fixed route in `data/bnpcs/<zone>/<zone>_paths.json`. IDs are local to
the territory. Each waypoint is the route's `position` plus the corresponding
`controlPoints[].position`, in array order. Use the same ID for nearby pack
members following the same route. Check the floor and intervening walls before
reusing a route.

* Set `Behaviour.serverPathId` for a patrol. It joins at the nearest waypoint,
  reverses at the ends and resumes the interrupted leg after combat.
* Use `followServerPath` for a commanded journey starting at the first point.
  Timeline movement accepts `pathType` set to `serverPath` and a `serverPathId`.
  For timed attacks or passive actors, use `getServerPathPoints` to sample the
  same data while keeping encounter timing in the script.
* For an escort FATE, set `completion.escortPathId`. Only the contiguous
  in-bounds portion from the start is used. Kills unlock the trip and a live
  arrival is required for the last point of progress.
* Keep pursuit, player-directed movement, random roaming and knockback dynamic.

## Route provenance

The Darkhold corridor Eye uses existing route 4235920 from layout 4000401.
The Demon Wall uses 4246719. The ten escort bindings are inferred from
existing same-zone routes, spawn locations and FATE bounds.

The following paths fill gaps in the export. Their geometry is estimated from
the local spawns, headings and navigable terrain. Replace these estimates if
original route data becomes available.

| Zone | Local patrol routes |
| --- | --- |
| f1b1 and f1b1_2 | 4619735–4619737 |
| f1b2 and f1b2_2 | 4629397 |
| f1f1 | 4302234, 4302260, 4302268 |
| f1f3 | 4329477, 4333061 |
| l1f1 | 4296333 |
| r1r1 | 4329619, 4329785, 84333802, 84333943 |
| s1d1 | 4138183, 4138355, 4138399 |
| w1f4 | 4329909, 4515617, 4515619, 4515622, 4515626, 4515627, 84333133 |

Routes 85001001–2 (Gyges and servants), 85011001 and 85011010–21
(Stone Vigil), 85017001 (Siren), 85018001–2 (Ouranos) and 85019001
(Death Scythe) preserve existing scripted geometry.

## Checks

From the Sapphire root run `python -B tests/xiv_offline/server_paths.py`.
It checks the data without launching the server. With a built, isolated smoke
installation, set `XIV_SERVER_PATH_TEST_ONLY=1` for the encounter and FATE
tests. Check reconstructed patrols in the client for clipping and odd turns.
