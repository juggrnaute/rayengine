# RayEngine - writes nested prefab test content into a project made with --new-project, so the
# step 7 cases can be tried before prefab edit mode exists (step 8). Works in Windows PowerShell 5.1
# and PowerShell 7.
#
#   powershell -ExecutionPolicy Bypass -File tools\make-nested-sample.ps1 -Project C:\Users\you\dev\NestedTest
#
# It adds (and never overwrites; it stops if any of these exist):
#   Materials/M_Brick, M_Flame, M_FlameBlue        brick red, an orange and a blue emissive material
#   Prefabs/Torch.prefab        a stick with a Flame child (the flame is what lights the scene)
#   Prefabs/Torch Blue.prefab   a variant of Torch: blue, bigger flame
#   Prefabs/Wall.prefab         a brick wall with a Torch nested in it; the Wall makes its torch's flame smaller
#   Prefabs/Floor.prefab        a 30 m slab to stand things on
#   Scenes/NestedTest.scene     a floor, a wall, a torch, a Torch Blue, a wall whose torch the scene
#                               made blue, and a Group "Walls" holding two walls
# All of them use the project's starter cube (Models/Model_Cube.fbx) and M_Standard.
# Format: docs/decisions/0003-scene-and-prefab-files.md ("Extension for step 7").
param([Parameter(Mandatory = $true)][string]$Project)

$ErrorActionPreference = "Stop"
$Assets = Join-Path $Project "Assets"
if (-not (Test-Path (Join-Path $Assets "Models/Model_Cube.fbx.meta"))) {
    throw "No starter cube in $Assets. Make the project first: RayEngine.exe --new-project $Project"
}

function Get-AssetGuid([string]$file) {
    (Get-Content -Raw (Join-Path $Assets "$file.meta") | ConvertFrom-Json).guid
}
function New-Guid32 { [guid]::NewGuid().ToString("N") }

$files = @("Materials/M_Brick.material", "Materials/M_Flame.material", "Materials/M_FlameBlue.material",
    "Prefabs/Torch.prefab", "Prefabs/Torch Blue.prefab", "Prefabs/Wall.prefab", "Prefabs/Floor.prefab",
    "Scenes/NestedTest.scene")
foreach ($file in $files) {
    if (Test-Path (Join-Path $Assets $file)) { throw "Assets/$file exists already; nothing was written." }
}

# The sidecar first, then the file: if the engine is open, it finds the GUID already there.
function Write-Asset([string]$file, [string]$guid, [string]$text) {
    $path = Join-Path $Assets $file
    New-Item -ItemType Directory -Force -Path (Split-Path $path) | Out-Null
    [IO.File]::WriteAllText("$path.meta", "{`n  `"guid`" : `"$guid`",`n  `"version`" : 1`n}`n")
    [IO.File]::WriteAllText($path, $text.Replace("`r`n", "`n"))
    Write-Host "Wrote Assets/$file"
}

$guids = @{
    CUBE = Get-AssetGuid "Models/Model_Cube.fbx"; STANDARD = Get-AssetGuid "Materials/M_Standard.material"
    BRICK = New-Guid32; FLAME = New-Guid32; FLAMEBLUE = New-Guid32
    TORCH = New-Guid32; TORCHBLUE = New-Guid32; WALL = New-Guid32; FLOOR = New-Guid32
}
function Fill([string]$text) {
    foreach ($key in $guids.Keys) { $text = $text.Replace("__${key}__", $guids[$key]) }
    $text
}

function Material([float[]]$base, [float[]]$emissive, [float]$strength) {
    $f = [Globalization.CultureInfo]::InvariantCulture
    $b = ($base | ForEach-Object { $_.ToString($f) }) -join ", "
    $e = ($emissive | ForEach-Object { $_.ToString($f) }) -join ", "
    "{`n  `"baseColor`" : [ $b ],`n  `"baseColorTexture`" : `"`",`n  `"emissive`" : [ $e ],`n  `"emissiveStrength`" : $($strength.ToString($f)),`n" +
    "  `"emissiveTexture`" : `"`",`n  `"metallic`" : 0.0,`n  `"normalTexture`" : `"`",`n  `"ormTexture`" : `"`",`n  `"roughness`" : 0.7,`n" +
    "  `"shader`" : `"standard`",`n  `"version`" : 1`n}`n"
}
Write-Asset "Materials/M_Brick.material" $guids.BRICK (Material @(0.55, 0.25, 0.2) @(0, 0, 0) 1)
Write-Asset "Materials/M_Flame.material" $guids.FLAME (Material @(1, 0.6, 0.2) @(1, 0.45, 0.1) 40)
Write-Asset "Materials/M_FlameBlue.material" $guids.FLAMEBLUE (Material @(0.3, 0.5, 1) @(0.2, 0.45, 1) 40)

Write-Asset "Prefabs/Torch.prefab" $guids.TORCH (Fill @'
{
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "7b20c4e1",
      "name" : "Torch",
      "components" : {}
    },
    {
      "id" : "a1000001",
      "name" : "Stick",
      "parent" : "7b20c4e1",
      "scale" : [ 0.08, 0.5, 0.08 ],
      "components" : {
        "MaterialSlots#5102" : { "Cube" : "__STANDARD__" },
        "StaticMesh#5101" : { "mesh" : "__CUBE__" }
      }
    },
    {
      "id" : "c93d0a5f",
      "name" : "Flame",
      "parent" : "7b20c4e1",
      "position" : [ 0, 0.5, 0 ],
      "scale" : 0.14,
      "components" : {
        "MaterialSlots#88c0" : { "Cube" : "__FLAME__" },
        "StaticMesh#a7d2" : { "mesh" : "__CUBE__" }
      }
    }
  ]
}
'@)

# A variant: its root is an instance of Torch, changing the flame's material and size.
Write-Asset "Prefabs/Torch Blue.prefab" $guids.TORCHBLUE (Fill @'
{
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "0f6b2d93",
      "name" : "Torch Blue",
      "prefab" : "__TORCH__",
      "prefabPath" : "Prefabs/Torch.prefab",
      "overrides" : { "MaterialSlots#88c0" : { "Cube" : "__FLAMEBLUE__" }, "c93d0a5f" : { "scale" : 0.2 } }
    }
  ]
}
'@)

# A wall with a Torch nested in it; the Wall overrides its torch's flame size (spec case B).
Write-Asset "Prefabs/Wall.prefab" $guids.WALL (Fill @'
{
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "a3c51e09",
      "name" : "Wall",
      "components" : {}
    },
    {
      "id" : "b2000001",
      "name" : "Bricks",
      "parent" : "a3c51e09",
      "position" : [ 0, 0, -0.15 ],
      "scale" : [ 4, 3, 0.3 ],
      "components" : {
        "MaterialSlots#5b1e" : { "Cube" : "__BRICK__" },
        "StaticMesh#5b1d" : { "mesh" : "__CUBE__" }
      }
    },
    {
      "id" : "5e7a91c0",
      "parent" : "a3c51e09",
      "prefab" : "__TORCH__",
      "prefabPath" : "Prefabs/Torch.prefab",
      "position" : [ 1.2, 1.4, 0.05 ],
      "overrides" : { "c93d0a5f" : { "scale" : 0.1 } }
    }
  ]
}
'@)

Write-Asset "Prefabs/Floor.prefab" $guids.FLOOR (Fill @'
{
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "f1000000",
      "name" : "Floor",
      "components" : {}
    },
    {
      "id" : "f1000001",
      "name" : "Slab",
      "parent" : "f1000000",
      "position" : [ 0, -0.1, 0 ],
      "scale" : [ 30, 0.1, 30 ],
      "components" : {
        "MaterialSlots#f102" : { "Cube" : "__STANDARD__" },
        "StaticMesh#f101" : { "mesh" : "__CUBE__" }
      }
    }
  ]
}
'@)

# The scene: one line per instance. The fifth wall's torch flame is blue (a scene override of a
# nested prefab, spec case C); the last two walls are inside the Group "Walls".
Write-Asset "Scenes/NestedTest.scene" (New-Guid32) (Fill @'
{
  "type" : "scene",
  "version" : 2,
  "instances" : [
    { "id" : "00000001", "prefab" : "__FLOOR__", "prefabPath" : "Prefabs/Floor.prefab" },
    { "id" : "00000002", "prefab" : "__WALL__", "prefabPath" : "Prefabs/Wall.prefab" },
    { "id" : "00000003", "prefab" : "__TORCH__", "prefabPath" : "Prefabs/Torch.prefab", "position" : [ -4, 0, 2 ] },
    { "id" : "00000004", "prefab" : "__TORCHBLUE__", "prefabPath" : "Prefabs/Torch Blue.prefab", "position" : [ 4, 0, 2 ] },
    { "id" : "00000005", "prefab" : "__WALL__", "prefabPath" : "Prefabs/Wall.prefab", "name" : "Wall with a blue torch", "position" : [ 6, 0, -2 ], "rotation" : [ 0, -45, 0 ], "overrides" : { "5e7a91c0/MaterialSlots#88c0" : { "Cube" : "__FLAMEBLUE__" } } },
    { "id" : "00000006", "prefab" : "builtin:Group", "name" : "Walls", "position" : [ 0, 0, -6 ] },
    { "id" : "00000007", "prefab" : "__WALL__", "prefabPath" : "Prefabs/Wall.prefab", "parent" : "00000006", "position" : [ -4.5, 0, 0 ] },
    { "id" : "00000008", "prefab" : "__WALL__", "prefabPath" : "Prefabs/Wall.prefab", "parent" : "00000006", "position" : [ 4.5, 0, 0 ] }
  ]
}
'@)

Write-Host ""
Write-Host "Done. Open the project and double-click Scenes/NestedTest.scene in the Explorer."
