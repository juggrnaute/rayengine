# Decision 0017: objects face +Z

Status: **accepted** by the author, 2026-10-28 ("its not acceptable to have models import and
require all of them to be set to have a 180 flip ... they should export cleanly from blender and just
work"; "yeah, lets do it").

## Context

Until now an object's front was its **-Z**: `ray::Vec3::Forward()`, a Camera's view, a Directional
or Spot Light's beam. That is the usual convention of right-handed graphics code (a camera looks down
-Z), but not of the files art comes in: glTF says an asset's front is **+Z**, Blender's exporters land
a model's front (Blender's -Y) on +Z, and Mixamo's and most stores' characters face +Z. So every
imported character ran backwards under a player until turned 180 degrees by hand (2026-10-28,
the third-person recipe: "any reason why the running is backward?"), and aiming the sun down took a
negative X angle ("it was really annoying to have to make its angle negative to go into the sky").

## Decision

1. **An object's front is +Z**: `Vec3::Forward()` is (0, 0, 1); a Camera looks along its +Z, a
   Directional Light and a Spot Light shine along it; an imported model faces where its object faces.
2. **The world stays right-handed** (Y up), as glTF, Blender and the renderer are. So an object's
   **right is -X** and its left +X (`Vec3::Right()` is (-1, 0, 0); `Transform::Right()` follows):
   a character's right hand is on its -X side, as in the files. A positive X tilt turns the front
   down (the sun at 40 degrees is 40 degrees down into the ground), as in Unity.
3. **Nothing in the world moves**: the editor's view, terrains and their maps (+X right, -Z up as seen
   from above), imported meshes, water and the sky keep their axes. Only what "front" and "right"
   mean on objects changes. The editor's own camera, the set views and picking are unchanged.
4. **A project from before is turned once, when it's opened** (`ProjectContent::TurnToFrontPlusZ`,
   `scene/FrontFix`): every Camera, Directional Light and Spot Light, wherever its turn is written
   (a scene's line; an entity in a prefab; a nested prefab's placement when its root has one; an
   override of a nested entity's turn; a Camera or light added to an object in a scene or prefab,
   given that object's turn), turned half round about its own up: Euler (x, y, z) becomes (-x,
   y + 180, -z), exactly the same direction along +Z with the same up. Then Project.json gets
   `"front": "+Z"` and it is never done again; new projects have it from the start. The Console
   lists what was turned. (A light or camera removed from a prefab's object by a scene isn't handled:
   rare, and it shows at once.)

## Consequences

- Imported characters, props and vehicles face forward with no fix-ups; the recipes need no 180
  degree step.
- Game code: `Forward()` and `Right()` keep meaning front and right; hand-written `{ 0, 0, -1 }` for
  "forward" in a project's code must become `{ 0, 0, 1 }`, and a mouse look's pitch sign flips (a
  positive pitch now looks down: the guide's recipes are updated).
- The renderer's own camera math (looking down -Z in view space) is untouched: a Camera object's
  view is built from its +Z.
- Hard to reverse: going back would turn every camera and light again, and a project's code with it.

## Amended 2026-11-03: the editor's views face +Z too

the author (2026-11-03): "if I press 1 to see top down view, I'd expect a camera to face forward, but its
blue arrow (forward?) faces backward"; then "fine to change terrains too, I dont care about any of the
existing scenes that much. I would also like to change the view called 'Back' to look forwards
'Front'". Point 3's "the editor's own camera, the set views ... are unchanged" no longer holds:
- A scene opens with the camera behind its content looking along +Z; Top (1) has +Z up the screen
  (so, right-handed, +X to the left: an object's right, -X, on the right); 2 is **Front**, looking
  along +Z; 3 Right looks at objects' right side (-X) along +X; 4 is from behind and to the right.
- Imported terrain images (heightmaps, Map rule images, weight maps) lie as seen in that Top view:
  their top edge along +Z, their left along +X (`TerrainImageUv`). Existing terrains built from
  images turn half round (their sculpting and painting stay where they are in the world). A new
  scene's sun turns half round too (`kDefaultSunRotation`), to stay in view.
- Not changed: the Direction rule input's angles (0 still towards -Z), sample scenes made before (they
  open seen from their other side: a set view or a turn of the camera shows them as before).

Kept knowingly (2026-11-03, after the comparison: glTF right-handed +Y up +Z forward -X right,
the same as here; Blender right-handed +Z up -Y front; Unity left-handed +Y up +Z forward +X right;
Unreal left-handed +Z up +X forward +Y right; Godot right-handed +Y up, -Z forward for cameras and
nodes, +Z for models' fronts): looking forwards (the Front view, the Top view), +X, the gizmo's red
arrow, points left, and dragging a Position X field right moves the object left on screen. "honestly
i think it might be ok for now. its annoying". Within a right-handed world, +Y up and +Z forward put
+X on the left; red pointing right needs forward -Z (the problem this decision fixed) or a
left-handed world (every import mirrored). If it keeps biting: Position X's drag could follow the
Scene view (right moves right on screen, lowering X while +X points left), offered and not built.

