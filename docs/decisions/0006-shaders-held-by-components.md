# Decision 0006: the Sky and Water components hold their shader and its settings

Status: **accepted** by the author, 2026-10-17 (proposed by Claude the same day).

## Context

Lights and sky K3 gave the Sky component a Material slot (a material asset on a Sky shader), and
water W3 gave the Water component one too (a material on the Water shader), as Unity's skybox
material. 2026-10-17: "Materials inside Sky/Water, this seems problematic because a user
could accidentally use M_Sky_Atmosphere in two scenes, edit it and unintentionally change the
inactive scene. same with water, requires a unique material for each water component. I think we
should just fold those settings into the components." He wanted to keep shaders configurable:
"suppose i select gradient sky shader from the dropdown, does the component automatically adjust
to accommodate that shader's parameters?" Sharing is the point of a mesh's material (every rock
changes together); a sky or a body of water is one of a kind, so a shared asset only invites
changing another scene by accident.

## Decision

- The Sky and Water components have a **Shader** field (a dropdown of the shaders that fit: Sky
  shaders for the Sky, the Water shader and copies of it for Water; empty means the component's
  own, Sky Atmosphere or Water) and hold **that shader's settings themselves**, shown under it in
  the Inspector, built from the shader's `[Property]` lines as a material's Inspector is.
- In files each setting is a field of the component named `shader.<Property>` (`"shader.Haze" :
  0.8`), beside `"shader" : "<the shader's GUID>"`; only the settings that were set are written.
  So every setting is an ordinary component field: overridable per instance (a scene's sky tinted
  differently from the Settings prefab's), shown highlighted when overridden, reverted, undone.
- Switching shader keeps every value: the settings the shaders share by name carry over; the rest
  stay in the file (hidden) for switching back. A setting never set uses the shader's default.
- Older files are upgraded when read: a Sky's or Water's `material` becomes its material's shader
  and values (an override of None, its own shader), and the file is written back in the new form
  at once (the Console says so), so nothing leans on the old material any more. New projects no
  longer get M_Sky_Atmosphere; M_Water stays, for water on a mesh of one's own.
- Meshes keep material assets.

## Consequences

Each sky and water is its own; a look shared on purpose is shared the prefab way (the Settings
prefab, a Water prefab), with per-instance overrides. Textures are settings like any other, so an
HDRI sky later is a sky shader with a texture setting.
