# Rotate Turret

Copy [rotate_turret_patch.pak](rotate_turret_patch.pak) into the updated game's
`Data` directory. Leave the archive packed. The game uses a 42 x 42 DDS made
from [rotate_turret.tga](rotate_turret.tga). Only the archive is needed at runtime.
Use the same build and unit action data on every multiplayer client.

Select one or more mechanical units, click **Rotate Turret** in slot 7 or press
**D**, then click a point as you would for **Rotate**. Shift queues the order.
The hull keeps its facing. Each movable turret turns from its own pivot at its
normal speed and stops at the closest direction it can reach. Deployed artillery
stays deployed. Units without a movable turret keep their previous orders.

Once the last turret arrives, the unit holds that facing for 500 ms before
normal idle return or the next queued order. A new direct order can interrupt
the hold immediately.

## Adjusting the hold

Set `RotateTurretHoldTime` in the existing `AIGameConsts` record referenced by
`GameConsts.AI` (by default, `Data/Consts/All/AIConstsTest_AIGameConsts.xdb`).
The value is in milliseconds of simulation time. Omit it for the default or
set it to `0` to skip the hold. Use the same value on all multiplayer clients.

```xml
<RotateTurretHoldTime>500</RotateTurretHoldTime>
```

## Choosing which units show the button

Open the unit's **Actions** record in the map editor and check **RotateTurret**
in `SUnitActions.availCommands`. Clear it to hide the button. Every mechanical
unit sharing that record shows the button when checked. A unit with only fixed
or locked turrets shows it disabled.

The sample enables this option in 38 stock action lists used by units with
movable turrets. It leaves the empty `dummy.xdb` fallback unchanged. To use
different defaults, edit the corresponding records under
`Other/UnitActions/Game/Units/` in your patch. The flag is bit 119, or
`0x80` in the fifteenth byte of the 16-byte `availCommands` field.

The checkbox is defined in [AIActions.xml](../../Versions/Current/Editor/BitFields/AIActions.xml).
The editor copies its defaults to a per-user `Editor` folder next to `Profiles`
on first launch. If the checkbox is missing from an older installation, merge
the `RotateTurret` item into that folder's `BitFields/AIActions.xml`.

## Shortcut

An enabled contextual command such as Load, Repair or Deploy takes priority on
**D**. Click **Rotate Turret** in that case. If another button shares slot 7,
the game moves that button to a free slot for the current selection. A full
panel keeps the existing buttons.

The default shortcut is built in. To change it, add a binding in the active
`mission_buttons_original` or `mission_buttons_classic` section of `input.cfg`.
For example, to use **T**, add `bind user_action_rotate_turret 'T'` before
starting the game. A binding in that section or a global binding takes
precedence over the built-in default.

## Combining with another UI patch

The game loads one copy of each resource. If another patch such as
`ReverseButtonImpl` supplies the same files, merge the following entries into
that patch's copies. Keep the four button, text and texture files. For custom
unit action lists, enable bit 119 in your own records and omit the sample's
stock `Other/UnitActions/` overrides.

- In `Consts/Game/Game_UIConstsB2.xdb`, copy the `ActionButtonInfos` item
  referencing `Other/ActionButtonInfo/Game/Mission/Actions/rotate_turret.xdb`.
- In `Consts/Game/GameConsts_ClientGameConsts.xdb`, copy the `Cursors` item
  for `USER_ACTION_ROTATE_TURRET`. It reuses `/Cursors/rotate.cur`.
