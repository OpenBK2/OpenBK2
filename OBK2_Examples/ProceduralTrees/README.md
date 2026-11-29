# Procedural broadleaf trees

Broadleaf grows a bent trunk, tapered boughs and smaller forks from a placement's `ProceduralSeed`. Leaf clusters attach to the tips. The bark, root flare and three leaf shapes come from the seasonal atlases for `Complete/Objects/Flora/Common/Tree`.

![The stock tree beside two Broadleaf trees in summer, with the same Broadleaf shown in spring, autumn and winter.](Preview.png)

The game renderer captured all six views with the same camera and scale. The lower row shows how seed `42` looks as the season changes.

## Place a tree

1. Copy the contents of this example's [Data folder](Data) into your mod's data root. Use the current OpenBK2 Map Editor and its matching [database schema](../../Versions/Current/Data/types.xml).
2. Open the mod in the editor. Under **File > Register XDB**, register `Objects/Flora/ProceduralTrees/Broadleaf/ObjectRPGStats.xdb`.
3. Select Broadleaf under `Objects/Flora/ProceduralTrees` in the `ObjectRPGStats` tree and place it on a map. To compare the two summer silhouettes above, place two trees with the same direction and set their `ProceduralSeed` values to `7` and `42`.

The map stores the seed. Reopening the map reproduces the same tree, and changing season gives that shape the corresponding stock material. A map editor field that places Broadleaf will assign a seed to each tree automatically.

## Tune the shape

Edit [Tree.xdb](Data/Objects/Flora/ProceduralTrees/Broadleaf/Tree.xdb) to change the family of trees. Height, crown radius and trunk radius use scene units.

| Parameter | Broadleaf | Effect |
| --- | ---: | --- |
| `Height` | 13.8 | Height of the trunk tip above the ground, from 0.1 to 256. |
| `CrownRadius` | 5.5 | Sets the horizontal reach of the boughs and size of the leaf clusters, from 0.1 to 256. |
| `TrunkRadius` | 0.48 | Radius of the lower trunk above the root flare. Use at least 0.01 and keep it below both the crown radius and one fifth of the height. |
| `CrownBase` | 0.30 | Fraction of trunk height where the first boughs begin, from 0.12 to 0.75. Raise it for a longer clear trunk. |
| `BranchCount` | 12 | Number of main boughs, each with a smaller fork. Accepts 4 to 24. |
| `BranchLift` | 0.45 | How steeply branches rise toward their tips, from 0 (spreading) to 1 (upright). |
| `TrunkBend` | 0.06 | Amount of lean and curvature relative to trunk height, from 0 to 0.25. Zero gives a straight trunk. |
| `FoliageScale` | 1.0 | Size multiplier for each leaf cluster, from 0.4 to 1.6. Smaller values open gaps between branches. |

The [placeable object](Data/Objects/Flora/ProceduralTrees/Broadleaf/ObjectRPGStats.xdb) uses the original Tree's picking hull, passability and fall effects. If you make a much larger or smaller species, adjust its gameplay footprint to suit.
