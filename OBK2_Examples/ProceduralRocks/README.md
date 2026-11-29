# Procedural rocks

## Paint a rock field

The **ProceduralRocks** field scatters seven placeable rock types inside a polygon. Small stones follow the border, a band of boulders sits just inside them, and pebbles and chips fill the center.

1. Copy the contents of this example's `Data` folder into your mod's data root, keeping the `Objects` and `Other` directories side by side. [Example data](Data)
2. Open the mod in the current OpenBK2 Map Editor. Use **File > Register XDB** to register `Other/Field/All/Summer/ProceduralRocks.xdb`. Registering this one file is enough to paint the field. [Field preset](Data/Other/Field/All/Summer/ProceduralRocks.xdb)
3. Open a map that uses `Summer_TGTerraSet`, such as `Maps/Multiplayer/Summer_Europe_2players_8x8/MapInfo.xdb`. In **Terrain > Fields**, choose the entry ending in `ProceduralRocks.xdb` under **Available fields**. Enable **Place Objects**. For an object-only field with the outline you draw, clear **Fill Terrain**, **Modify Terrain Heights**, and **Randomize Polygon**.
4. On clear ground, click the corners of a square about 32 AI tiles across (16 terrain tiles). Press **Enter** to close the polygon. Adjust the outline if needed, then press **Enter** again to place the rocks.

The field measures distance inward from the nearest edge of the polygon. A narrow strip needs to be more than 12 AI tiles wide to have room for the small center rocks.

| Distance from the edge | Rock types |
| --- | --- |
| First 2 AI tiles | FlatShingle and FieldCobble |
| Next 4 AI tiles | BroadBoulder, HighBoulder, and CraggyBoulder |
| Remaining interior | WornPebble and SplitChip |

![The seven generated rocks at seed 42 and the same scale, grouped by their position in the field.](RockFieldRecipes.png)

The preview shows the generated meshes rendered offline with their Summer materials. Each time you paint a field, the editor chooses a position, a direction, and a `ProceduralSeed` for each rock. Saving the map preserves the group. To change just one rock's shape, edit its seed in the placement properties.

FlatShingle and SplitChip use the same `BigStone05` boulder artwork as CraggyBoulder. Their copy preserves the original pixels sampled by the mesh and extends the edge colors before building the smaller mip levels. This keeps black atlas padding off the rocks when you zoom out. [Small stone texture](Data/Objects/SimpleObjects/RockField/SmallStone/Texture.xdb)

Each rock folder contains a `Rock.xdb` recipe and a placeable `ObjectRPGStats.xdb`. For direct placement from a fresh editor session, register the rock's stats file and select it from the `ObjectRPGStats` tree under `Objects/SimpleObjects/RockField`. [Rock records](Data/Objects/SimpleObjects/RockField)

To tune a band, change its `Width` in AI tiles or lower its `Ratio` to scatter fewer rocks. To use the field on another terrain set, copy the field XDB, change its `TerraSet` reference to match the map, and register the copy.

## Compare four placements

The examples use the procedural recipe type from the current OpenBK2 database schema. If your editor uses a separate game-data installation, it needs the matching `types.xml` and the Rounded and Flat records. [Database schema](../../Versions/Current/Data/types.xml) · [Bundled rock records](../../Versions/Current/Data/Objects/SimpleObjects/ProceduralRocks)

Open a map with the current OpenBK2 Map Editor and game data. In the `ObjectRPGStats` tree, open `Objects/SimpleObjects/ProceduralRocks`. Place three **Rounded** rocks and one **Flat** rock in a row on level ground. Give them the same direction, then set each object's `ProceduralSeed` in its placement properties.

| Placement | Object | Seed | What to look for |
| --- | --- | ---: | --- |
| 1 | Rounded | 7 | Use this silhouette as the reference. |
| 2 | Rounded | 7 | The outline and facets match the first rock at a different position. |
| 3 | Rounded | 42 | Changing the seed gives the same recipe a different outline. |
| 4 | Flat | 42 | Keeping the seed and changing the recipe produces a lower rock. |

To use the same arrangement directly in map XML, append the four `<Item>` elements to your map's existing `<MapInfo><Objects>` list. Adjust their `<Pos>` values to put the row on clear ground near the starting camera. Save and reopen the map, or launch the mission, to see the same four shapes. [Map placement fragment](MapInfo.objects.fragment.xml)

![The Rounded and Flat meshes at three seeds, with summer and winter materials compared on the same seed.](Preview.png)

The preview uses the engine's generated mesh data with the BigStone textures, rendered offline.

## Add the LowSlab example to a mod

1. Copy the [LowSlab folder](LowSlab) to `Objects/SimpleObjects/LowSlab/` under your mod's data root.
2. Open that mod in the Map Editor. Use **File > Register XDB** to register `Rock.xdb`, then `ObjectRPGStats.xdb`.
3. Select `Objects/SimpleObjects/LowSlab/ObjectRPGStats.xdb` in the `ObjectRPGStats` tree and place it next to a Flat rock. Set both seeds to `42` to compare the recipes.

LowSlab keeps Flat's nominal width and depth. It lowers the height from `0.88` to `0.60` scene units and raises `Roughness` from `0.75` to `0.90`. Edit `Size` and `Roughness` to change the whole family of rocks. Roughness ranges from `0` to `1`. [LowSlab recipe](LowSlab/Rock.xdb)

The placeable stats record links the recipe through `ProceduralRecipe`. Its `visualObject` supplies BigStone02's seasonal materials and picking hull. The passability profile in the stats defines the blocked ground, so adjusting the recipe changes the visible rock while preserving that footprint. [LowSlab object stats](LowSlab/ObjectRPGStats.xdb)
