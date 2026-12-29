# Personal veterancy

Copy `personal_veterancy.pak` into the game's `Data` folder. Use the matching game build and `Data/types.xml`. The package provides the UI and English tooltips. Your mod defines which units can earn XP and what each rank grants.

**Personal veterancy is optional.** Leave `PersonalExpLevels` unset in the editor to keep a unit's existing behavior. It earns no personal XP and shows no rank stars or XP bar, even with the package installed.

## Set up ranks

Vehicles and guns earn XP from enemy kills. Soldiers share their squad's progress, including replacements. A captured gun keeps its rank when the crew changes. Weapons that crews carry and redeploy are excluded.

Add this field to a vehicle or gun's `MechUnitRPGStats`, or to a squad's `SquadRPGStats`:

```xml
<PersonalExpLevels href="/Other/MyMod/Levels.xdb#xpointer(/PersonalExpLevels)" />
```

Create `Data/Other/MyMod/Levels.xdb` and put your `UnitStatsModifier` record in `Rank1.xdb` beside it.

```xml
<PersonalExpLevels>
	<Levels>
		<Item>
			<Experience>5</Experience>
			<StatsBonus href="Rank1.xdb#xpointer(/UnitStatsModifier)" />
		</Item>
	</Levels>
</PersonalExpLevels>
```

Add one `Item` per rank in ascending order. `Experience` is the total XP required. With thresholds of 5 and 12, a unit needs 7 more XP after its first promotion. Each rank replaces the previous personal bonus and stacks with reinforcement bonuses.

The XP calculation and map stars have no four-rank cap. The current editor schema specifies 1 to 4 entries, and the unit panel has four star and tooltip slots. Use up to four ranks for full editor and UI support.

## Customize the UI

Paths below are relative to the root of `personal_veterancy.pak`. Keep the same paths when repacking your changes.

### Stars above the health bar

In `Consts/All/VisObjIconsSet.xdb`, set `PersonalVeterancyStarSize` (14 pixels), `PersonalVeterancyStarGapX` (0 pixels between stars) and `PersonalVeterancyStarGapY` (1 pixel above the bar). Set the size to 0 to hide only the map stars.

Replace `Consts/All/PersonalVeterancyMapStar_Texture.dds` to change the artwork. For a different texture or tint, edit `Texture` or `Color` in `PersonalVeterancyMapStar_BackgroundSimpleTexture.xdb`. The background takes precedence over `PersonalVeterancyStarTexture`.

### Unit panel

In `UI/Game/Mission/UnitFullInfo3/`, replace `PersonalVeterancyStar_Texture.dds` to change the artwork for both earned and upcoming ranks. Their tints are set separately in `PersonalVeterancyStarActive_BackgroundSimpleTexture.xdb` and `PersonalVeterancyStarInactive_BackgroundSimpleTexture.xdb`.

In `PersonalVeterancyStar1_WindowSimple.xdb` through `PersonalVeterancyStar4_WindowSimple.xdb`, edit `Placement/Size/First` (16 × 16 pixels) and `Placement/Position/First` to space the stars. If you enlarge them, adjust the parent panel in `PersonalVeterancy_WindowSimple.xdb` and move the XP bar in `PersonalVeterancyXPBar_WindowProgressBar.xdb` to avoid overlap.

### Tooltip text

The game reads each rank's `StatsBonus` and fills in the templates under `Other/Text/Game/PersonalVeterancy/` automatically. Changing bonus values in the editor requires no text edits. When translating the UTF-16LE files, preserve placeholders such as `{0}` and `{0:+.4g}`.
