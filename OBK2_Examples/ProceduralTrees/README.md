# Procedural broadleaf trees

Broadleaf uses a placement's `ProceduralSeed` to choose its height, crown, trunk, branches and foliage from the recipe's ranges. It grows a trunk and forked boughs, then attaches leaf clusters to their tips. The bark, root flare and three leaf shapes come from the seasonal atlases for `Complete/Objects/Flora/Common/Tree`.

![The stock tree and three Broadleaf silhouettes in summer, with seed 42 shown in all four seasons below.](Preview.png)

The game renderer captured all eight views with the same camera and scale. On the top row, seed `36` is short and spreading, `7` has a fuller crown, and `42` is tall and open. The lower row shows seed `42` through the seasons.

## Place a tree

1. Copy the contents of this example's [Data folder](Data) into your mod's data root. Use the current OpenBK2 Map Editor and its matching [database schema](../../Versions/Current/Data/types.xml).
2. Open the mod in the editor. Under **File > Register XDB**, register `Objects/Flora/ProceduralTrees/Broadleaf/ObjectRPGStats.xdb`.
3. Select Broadleaf under `Objects/Flora/ProceduralTrees` in the `ObjectRPGStats` tree and place it on a map. To reproduce the summer comparison, place three trees with the same direction and set their `ProceduralSeed` values to `36`, `7` and `42`.

The map stores the seed. Reopening the map reproduces the same tree, and changing season gives that shape the corresponding stock material. A map editor field that places Broadleaf will assign a seed to each tree automatically.

## Tune the shape

Edit [Tree.xdb](Data/Objects/Flora/ProceduralTrees/Broadleaf/Tree.xdb) to change the family of trees. Each placement samples each pair once, before it grows its branches. For example, `HeightMin` of `10.5` and `HeightMax` of `17` produce trunks in that height range. Set both endpoints to the same value to fix a property for every placement. Height and both radii use scene units.

| Field pair | Broadleaf min | Broadleaf max | Effect |
| --- | ---: | ---: | --- |
| `HeightMin`, `HeightMax` | 10.5 | 17.0 | Height of the trunk tip above the ground, from 0.1 to 256. |
| `CrownRadiusMin`, `CrownRadiusMax` | 4.2 | 6.4 | Horizontal reach of the boughs and size of the leaf clusters, from 0.1 to 256. |
| `TrunkRadiusMin`, `TrunkRadiusMax` | 0.36 | 0.61 | Radius above the root flare. Use at least 0.01 and keep the maximum below both `CrownRadiusMin` and one fifth of `HeightMin`. |
| `CrownBaseMin`, `CrownBaseMax` | 0.23 | 0.40 | Fraction of trunk height where the first boughs begin, from 0.12 to 0.75. Raise it for a longer clear trunk. |
| `BranchCountMin`, `BranchCountMax` | 9 | 15 | Whole number of main boughs, each with a smaller fork. Both endpoints are possible, from 4 to 24. |
| `BranchLiftMin`, `BranchLiftMax` | 0.25 | 0.66 | How steeply branches rise toward their tips, from 0 (spreading) to 1 (upright). |
| `TrunkBendMin`, `TrunkBendMax` | 0.025 | 0.095 | Lean and curvature relative to trunk height, from 0 to 0.25. Zero gives a straight trunk. |
| `FoliageScaleMin`, `FoliageScaleMax` | 0.85 | 1.12 | Size multiplier for each leaf cluster, from 0.4 to 1.6. Smaller values open gaps between branches. |

Existing recipes with single values keep their original seeded shapes. You can migrate one property at a time. For instance, an older recipe with `Height` set to `12` needs only `HeightMax` set to `16` to produce trunks from 12 to 16. Updating a recipe also changes trees already placed with it, including earlier placements of this Broadleaf example.

The [placeable object](Data/Objects/Flora/ProceduralTrees/Broadleaf/ObjectRPGStats.xdb) uses the original Tree's picking hull, passability and fall effects. If you make a much larger or smaller species, adjust its gameplay footprint to suit.

Broadleaf generates a twig joint for each leaf spray. Each main bough has two, one at its tip and one on its fork, and the crown has one at the top. A tree with 12 boughs therefore has 25 joints named `Twig01` through `Twig25`, plus the `Root` joint that tips the trunk. Wind and falls use this placement's generated joints automatically. You can leave `SpecificJoints` empty in the object stats. The fall effect follows the height of that tree.
