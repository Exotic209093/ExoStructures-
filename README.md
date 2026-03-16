# ExoStructures

ArkApi plugin for ARK: Survival Evolved that applies JSON-driven structure overrides to newly placed structures.

## What the plugin supports

- Exact blueprint-path matching after normalization.
- Placements-only overrides; existing world structures are not rescanned or patched.
- Atomic config reloads that keep the last known-good registry on validation failure.
- Deferred one-tick retry for inventory-backed fields when the inventory component is not ready on the initial placement callback.
- Console and RCON commands:
  - `ExoStructures.Reload`
  - `ExoStructures.Validate`
  - `ExoStructures.List [filter] [page]`
  - `ExoStructures.Resolve <blueprint>`

## Project layout

- `ExoStructures.vcxproj`: Visual Studio project.
- `ArkApi.props`: ArkApi include/library path configuration.
- `ArkApi/Plugins/ExoStructures/config.json`: deployed config file.
- `ArkApi/Plugins/ExoStructures/config.example.jsonc`: commented reference config.
- `ArkApi/Plugins/ExoStructures/PluginInfo.json`: ArkApi plugin metadata.

## Build notes

1. Open `ExoStructures.vcxproj` in Visual Studio 2022.
2. If your ArkApi SDK is not at the default path in `ArkApi.props`, update `ArkApiRoot` or set an `ARKAPI_ROOT` environment variable.
3. Build `Release|x64`.
4. The DLL output goes directly to `ArkApi/Plugins/ExoStructures`.

## Config schema

```json
{
  "version": 1,
  "overrides": [
    {
      "blueprint": "/Game/Mods/MyMod/Structures/MyStorage.MyStorage_C",
      "hp": 15000,
      "slots": 250
    }
  ]
}
```

Each override must contain `blueprint` plus at least one modifier field.

## Commented example

The live [config.json](ArkApi/Plugins/ExoStructures/config.json) must stay valid JSON, so it cannot contain comments.
Use [config.example.jsonc](ArkApi/Plugins/ExoStructures/config.example.jsonc) as the commented reference for what each flag means.

## Supported fields

- General structure fields: `hp`, `decay_seconds`, `decay_multiplier`, `repair_interval_seconds`, `repair_percent_per_interval`, `demolish_resource_return_percent`, `placement_max_range`, `max_snap_range`
- Inventory and crafting fields: `slots`, `max_inventory_weight`, `crafting_speed`, `max_craft_queue`, `remote_view_distance`, `inventory_name_override`
- Powered and crop fields: `fuel_consumption_multiplier`, `powered_range`, `solar_refresh_interval_seconds`, `crop_refresh_interval_seconds`, `fertilizer_consumption_multiplier`

## Field reference

- `version`: config schema version; keep this set to `1`.
- `overrides`: list of per-blueprint override entries.
- `blueprint`: exact normalized structure class path to match on placement.
- `hp`: sets both current and maximum health for the placed structure.
- `slots`: sets inventory slot count for inventory-capable structures.
- `max_inventory_weight`: sets the inventory weight cap.
- `crafting_speed`: crafting speed multiplier for structures with crafting inventories.
- `max_craft_queue`: maximum queued crafts for structures with crafting inventories.
- `remote_view_distance`: maximum remote access distance in Unreal units.
- `inventory_name_override`: displayed inventory/container name.
- `decay_seconds`: base decay timer in seconds.
- `decay_multiplier`: decay multiplier; `1` is default and lower values slow decay.
- `repair_interval_seconds`: delay between repair ticks in seconds.
- `repair_percent_per_interval`: repair amount per tick as `0-100`.
- `demolish_resource_return_percent`: demolish refund amount as `0-100`.
- `fuel_consumption_multiplier`: fuel burn multiplier; lower values use fuel more slowly.
- `powered_range`: nearby powered structure range in Unreal units.
- `solar_refresh_interval_seconds`: exact solar refresh interval in seconds.
- `crop_refresh_interval_seconds`: exact crop refresh interval in seconds.
- `fertilizer_consumption_multiplier`: fertilizer drain multiplier; lower values consume less fertilizer.
- `placement_max_range`: maximum placement distance in Unreal units.
- `max_snap_range`: maximum snap search distance in Unreal units.

## Config notes

- `blueprint` paths are normalized before matching.
- `Blueprint'...Object.Object'`, `Class'...Object.Object_C'`, and raw `/Game/.../Object.Object_C` inputs are accepted.
- Matching is exact after normalization.
- Unknown fields, duplicate normalized blueprint paths, malformed JSON, and entries with no modifiers are rejected.
- `repair_percent_per_interval` and `demolish_resource_return_percent` use `0-100` input in the config and are converted to the runtime fraction values applied to the structure.
- `ExoStructures.List` filters by normalized blueprint substring.
