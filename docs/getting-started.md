# Getting Started

A first hour with the editor: a tour of the Scene view's tools, moving things, the sky and the camera's
look, a terrain, a playable first-person player with a pause menu, a prefab of your own, and the sample
materials. Each step names where to read more. The shortcuts are gathered at the end.

**On a Mac**, RayEngine needs an M3 chip or newer and macOS 26 or later. macOS stops the first start, because RayEngine isn't registered with Apple (that takes a paid account):
1. Unzip the download and move **RayEngine** to your **Applications** folder.
2. Open it. macOS says it can't check it: press **Done**.
3. Open **System Settings > Privacy & Security**, scroll down to the message about RayEngine, press **Open Anyway**, and
   confirm. It opens normally from then on; each new version you download asks once more.

## 1. A new project

**File > New Project...** (or New Project on the start screen): a name and a folder, then **Create**. The
project opens on its sample scene, `SampleScene`: a glass sphere on a sea at sunset. Five objects are in
the **Hierarchy** (left):
- **Atmosphere**: the sky, the clouds, the fog and the wind (and a Surface Effect: rain-wet ground and
  snow, both at none);
- **Post Processing**: how the camera sees it (exposure, tone mapping, bloom);
- **Sphere**: the engine's sphere with the `M_Glass` material;
- **Sun**: a Directional Light;
- **Water**: the sea.

The **Explorer** (below the Scene) holds the project's files: `Materials` and `Scenes` under Assets, and
the engine's own meshes and shaders. The **Inspector** (right) shows whatever is selected.
More: [The editor](editor.md), "Layout".

## 2. The Scene view's tools

The Scene panel's toolbar, left to right:

| Button | Key | What it does |
| --- | --- | --- |
| **View** | Q | Look only: clicking selects, no handles |
| **Move** | W | Arrows to drag the selection along an axis, squares for two at once |
| **Rotate** | E | Rings to turn it |
| **Scale** | R | Handles to size it (the centre cube: evenly) |
| **Fly** | G | Fly the camera with the mouse and W, A, S, D (Space up, Ctrl down, Shift faster); G or Esc stops |
| **Scatter** | B | A brush that paints prefabs (rocks, plants) onto surfaces; its settings open beside the Inspector |
| **UI** | U | The game's screens (menus, a HUD) laid out over the view |
| **Pivot** / **Center** | Z | The handles at the selected object's own origin, or the middle of the selection |
| **Local** / **Global** | X | The handles along the object's own axes, or the world's |
| **Play** | Ctrl+P | Play the scene: the project's code runs, the game looks through its Camera. Again to stop: everything goes back |
| **Mute** | | Silence the editor's sound |
| **Stats** | | Timings, memory and the scene's numbers over the view's corner: what each part of the frame costs |

The camera itself, in any tool: hold the **right mouse button** and move to look around; **middle drag**
pans; **Alt + left drag** orbits; the **scroll wheel** zooms; **F** frames the selection (or
everything). **1**, **2**, **3** and **4** look from the top, the front, the right and an isometric angle;
**5** switches to a view without perspective. Double-click the Scene tab to fill the window with it
(Shift+Space or Esc puts it back).

Try it: open **Stats**, fly around the sphere with **G**, and watch the frame time. More: [The
editor](editor.md), "Scene panel controls" and "Fly tool"; [How a path tracer spends its
time](path-tracing.md).

## 3. Move something, add a component

- Click the **Sphere** (in the Scene or the Hierarchy). Press **W** and drag an arrow: it moves. **E**
  turns it, **R** sizes it; hold **Ctrl** while dragging to snap. **Ctrl+Z** undoes anything, Ctrl+Y redoes.
- In the Inspector, type numbers into its **Transform** instead: Position, Rotation, Scale.
- At the bottom of the Inspector, **Add Component** lists everything an object can have, in groups
  (Rendering, Lights, Atmosphere, Effects, Audio, Physics and more), with a search box. Add a **Point
  Light** to the sphere: the sphere now glows from inside, and the light it gives bends through its own
  glass. Right-click a component's header to remove it.
- **Hierarchy > right-click > Create** makes new objects: an Empty, a Cube, a
  Sphere, a Plane, lights, a Camera, Water, a Terrain, a Particle Emitter and more. Drag one row onto
  another to put it inside it.

More: [The editor](editor.md), "Hierarchy" and "Inspector".

## 4. The sky and the camera's look

- Select **Atmosphere**. Its **Clouds** have a **Preset** list under the Shader field (Fair Weather,
  Broken Deck, Overcast and more): pick one and the sky changes within a few frames. Its **Fog**
  thickens the air; **Wind** moves the grass, the water and the particles.
- Select **Sun** and turn it (**E**): the time of day follows its angle, the sky and the sea with it.
  Its **Temperature** warms or cools its colour.
- Select **Post Processing**: **Exposure** (Automatic adjusts to the scene, as an eye does), **Tone
  Mapping** and **Bloom**. Add Component > Post Processing has the rest, in the order they run: White
  Balance, Colour Adjustments, a Colour Lookup, Vignette, Film Grain, Depth of Field, Lens Flare and more.

More: [Assets](assets.md), "Post effects"; the **Components** reference (on the reference page, Help > Documentation, after the code's) lists every field.

## 5. A terrain

**Hierarchy > Create > Terrain** makes a flat kilometre of ground, centred on the world's origin (a
terrain's position is its corner, so it starts at -500, 0, -500). In its Inspector:
- **Height Steps** shape it: add a **Noise** step for hills (its **Seed** button rolls new ones), or a
  heightmap from another terrain tool;
- **Layers** are its ground's materials (grass, rock, sand), each with rules for where it shows (by
  height, slope and more);
- the row of modes at the top of its Inspector, **Sculpt**, **Paint**, **Grass** and **Trees**, switches
  on a brush: raise, lower, smooth and flatten the ground, paint a layer by hand, paint grass, place
  trees. Q, W, E or R switch it off.

More: [The editor](editor.md), "Sculpting a terrain", "Trees", "Grass and Detail Distance"; [Assets](assets.md),
"Terrain".

## 6. A first-person player and a pause menu

The engine writes these for you from its recipes:
- **Hierarchy > Create > Recipes > First Person Player** puts the code into `Assets/Code` as
  `FirstPerson.cpp`, builds it, and makes the player where the Scene view looks (with a Character and a
  Head with a Camera). Press **Play**: W, A, S, D walk, Shift runs, Space jumps, the mouse looks. Esc
  gives the mouse back to the editor.
- **Hierarchy > Create > Recipes > Pause Menu** adds a pause menu (Esc while playing), with a settings
  page for the game's graphics and volume.

Both are ordinary code in your project: open them in your editor (or ask a coding agent) and change
anything. More: [Writing a project's code](code.md), "A first-person player", "A pause menu" and "A
settings menu".

## 7. A prefab of your own

1. **Hierarchy > Create > Cube**. Give it a material (step 8) and maybe a light inside it.
2. **Drag its row from the Hierarchy into the Explorer** (onto `Assets`, or a folder): `Cube.prefab`
   appears, and the cube in the scene becomes an instance of it (its name and icon turn blue).
3. **Drag the prefab from the Explorer into the Scene**, as many times as you like: each lands on the
   surface under the cursor.
4. Change one of them (its material, say): that's an override, marked in the Inspector by a blue bar and
   a bold label. Its
   **Overrides** button (beside Open Prefab) applies the change to the prefab, so every copy has it, or
   reverts it. **Open Prefab** edits the prefab itself.

More: [Assets](assets.md), "Prefabs and scenes"; [The editor](editor.md), "Prefab edit mode".

## 8. The sample materials

A new project's `Materials` folder holds a few to try. **Drag a material from the Explorer onto an object
in the Scene**: the part under the cursor takes it.
- **M_Standard**: the everyday material (colour, roughness, metal, maps);
- **M_Glass**: clear glass that bends what's behind it;
- **M_Mirror**: a perfect mirror;
- **M_Emissive**: a surface that glows and lights what's around it, with no light component at all;
- **M_Translucent**: light passing through, as through leaves or paper;
- **M_Cloth**: fabric, a pale curtain that lets some light through;
- **M_Eye**: a hazel eye: put it on the engine's Sphere (for an eye model, turn its Sphere Mapping off);
- also **M_Grass** (for grass) and **M_Decal** (for decals).

Put M_Emissive on a cube in a dark corner and watch it light the walls; put a mirror and a glass sphere
side by side and look at each through the other. Select a material in the Explorer to change it in the
Inspector. More: [Assets](assets.md), "Materials"; [Shaders](shaders.md).

## 9. When something looks wrong, or slow

- **View > Reference Path Tracer** shows the slow, exact picture (it settles over a few seconds): the
  answer the real-time renderer aims for. Untick it to go back.
- **Stats** shows what each part of the frame costs; **Edit > Graphics Settings** trades speed for
  quality on this computer, each setting's cost beside it.
- **F9** saves a screenshot of the Scene view to your Pictures folder, under `RayEngine`. **Shift+F9**
  takes a photo: the same at the highest quality, after the light settles for about a second.
- The **Console** (beside the Explorer) says what the engine did and why something didn't work.

## Keyboard shortcuts

On a Mac, press **Cmd** for Ctrl and **Option** for Alt (to fly straight down, Ctrl is the Control key).

**The Scene view**

| Keys | What they do |
| --- | --- |
| Q, W, E, R | View, Move, Rotate, Scale |
| G | Fly (again or Esc: stop) |
| B | Scatter brush |
| U | The UI view |
| Z | Handles at the pivot, or the selection's centre |
| X | Handles along local or global axes |
| F | Frame the selection (or everything) |
| 1, 2, 3, 4 | Top, Front, Right, isometric views |
| 5 | Isometric: no perspective |
| 6 | Look through the selected Camera (or the game's) |
| Ctrl+Shift+F | Align the selected object with the view |
| Hold Ctrl while dragging a handle | Snap: 0.25 m, 15 degrees, 0.1 scale |
| Right mouse + move | Look around |
| Middle drag | Pan |
| Alt + left drag | Orbit |
| Scroll, or Alt + right drag | Zoom |
| Shift+Space, or double-click the Scene tab | Fill the window with the Scene (Esc: back) |

**Editing**

| Keys | What they do |
| --- | --- |
| Ctrl+Z, Ctrl+Y (or Ctrl+Shift+Z) | Undo, redo |
| Ctrl+S | Save |
| Ctrl+P | Play, Stop |
| Delete | Delete the selection (the Scene or Hierarchy focused) |
| Ctrl+D | Duplicate |
| Ctrl+C, Ctrl+V | Copy, paste |
| Ctrl+A | Select everything |
| Ctrl+Shift+N | Create an Empty |
| Alt+Shift+A | Switch the selection off or on |
| F2 | Rename (in the Hierarchy or the Explorer) |
| F9 | Take a screenshot |
| Shift+F9 | Take a photo (the highest quality) |
| Up, Down, Enter | In a picker or dropdown: move through its list, pick |

**Flying (G)**

| Keys | What they do |
| --- | --- |
| Mouse | Look |
| W, A, S, D (or the arrows) | Forward, left, back, right (forward follows the view) |
| Space or E; Ctrl or Q | Straight up; straight down |
| Shift | Four times as fast |

Menus without keys: **View > Reference Path Tracer** (the exact picture), **View > Take Screenshot**,
**View > Audio Mixer**, **File > Build Settings** (the game's scenes and building it), **Edit > Graphics
Settings**, **Help > Documentation** (this page).
