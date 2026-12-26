# The Anim Package editor

Double-click an animation package in the asset browser (or `OpenResourceEditor -Asset <guid>`): the clips the compiler found in the import
files, with the options of each, and a 3D view where the selected clip plays on the skeleton the package is bound to. Everything the window
changes goes through commands on the editor's own undo system.

```
source/Editor/xanim_package_editor.h     the editor (session), the playback commands, its registration
```

The 3D view is the shared skeleton scene (`plugins/xskeleton.plugin/source/Editor/xskeleton_editor_scene.h`: camera, ground grid, bone
lines). A host includes `xanim_package_editor.h`, which registers the editor for the `xAnimPackage` type and compiles the package's resource
loader into the host.

## Panels

| Panel | |
|---|---|
| AnimPackage Viewport | the skeleton in the pose of the clip at the current time (its root motion included); right drag turns, middle drag pans, the wheel zooms, Space plays / pauses |
| Map | the clips by what they are for, which way they go and how fast (below) |
| Clips | one row per clip: name (click previews, double-click renames), Delete, Loop, DS (down sample), In / Out (trim), RM (root motion) |
| Playback | play / pause, go to start / end, speed, and the timeline |
| Description | the descriptor: import sources and the skeleton reference |

A clip that is marked for delete, or whose name changed since the last compile, has no compiled clip to play.

## A character of another size: Pace

What is small steps quicker. A model scaled to 0.4 of its size, with its clips as they were, walks like a slow giant. **Pace** in the Description plays every clip of the package that much faster, before anything is worked out from it: the speeds of its walk and run,
its loops, how it turns. One over the root of the scale keeps the movement natural: 1.4 for half the size, 1.6 for 0.4, 0.7 for twice the size. 1 is as the clips were made.

Set it before you put marks on a clip's timeline: a mark stays at its second, not at its picture.

## Loops that do not close

A clip marked **Loop** is made to loop. Where that would change the movement too much, the compiler leaves the clip as it is, and says so in its loop report. A leg that snaps from the last picture to the first is still repaired there: the joints that snap are laid
anew over the seam, and the feet stay where they were everywhere else. The report says how many joints, and by how much ("SMOOTHED ACROSS").

A short single movement, a throw for one, has no smooth way back to its start. When it is played as a loop, it is closed as gently as it can be, as long as that is at most half as rough as its own snap. The report then says
"ROUGH", with the three numbers: the repair, the clip's own movement, and the snap it had. Such a clip is better played once, or drawn with a way back.

## The Map

Every clip is drawn as a small figure where its own motion puts it: forward is up, a ring is one of the speeds the set goes at (a walk, a run, or a
horse's four gaits), the middle is standing still. The pictures along the top choose what is shown: loops, starts, stops, pivots, turns, speed changes,
stands, jumps, climbs, aiming, and actions (what is played only when asked for: a blow, a roll, a wave). Nothing has to be typed or placed by hand.

A jump's picture shows how high it goes and the floor it leaves or comes down on, a climb's what it goes onto or over, and the aiming poses stand where they
point: straight ahead in the middle, up above it.

- **Add clips**: drag files or folders onto the map, from the Assets tab or straight from Windows Explorer. What comes from outside the project is copied into it,
  beside the package's other clips (`Assets\Animations` when it has none); a folder keeps its name and its subfolders, files that are no animations stay out, and an
  undo leaves the copies where they are. The retarget that fits each file's bones is found among the project's; after the
  first compile the motion of each clip says what it is, and its Loop switch, its `RootMotion` and its markers are set. Where two things move alike the name
  helps: a word like Punch or Roll makes it an action, and a high kick and a hurdle no hand touches are told apart by it. Two undo steps: what the clips are,
  then the files.
- **A new package needs nothing chosen first.** Drop clips on it and it takes the project's skeleton they were made for, and shows them on the model that wears
  it. When the project has none, the skeleton is made from the files; a model among them comes in too, at its true size. The files may be in other units than the
  skeleton's own (centimeters and meters): the clips are brought to the skeleton's.
- **Read the clips** (the wand): what each clip is, read again from its motion. For clips that came in without the Map: made by hand, or brought along by a model.
  It glows while nobody has said what any of them is. It replaces what was set by hand; undo brings that back.
- **Play**: click a figure. Where a number says there are several, click again for the next one.
- **Correct**: drag a figure onto the picture of what it is. It moves at once; the game has it after the next compile.
- **Gaps**: a dashed circle is a place without a clip; a picture with an orange dot has some. The character still goes there, with the nearest clip bent to fit.
  A faint figure is the other side's clip, mirrored.
- **Live**: while the game plays, the clip the character uses lights up, the last ones fade behind it, and a needle shows where it is asked to go and how fast.
  Dots are the other characters that use the set: click one to follow it. The round button at the end of the pictures leaves the live view and comes back to it.

## What the character does with them

A character that moves by its clips uses these by itself. Heights, speeds, moments and hands are measured from the clips.

| Clips | What to set | What he does |
|---|---|---|
| Jumps: taking off, stepping off an edge, falling, landing | nothing | leaves the floor on the foot that fits, falls as long as the fall lasts, lands by how far he fell, how fast he goes and where he wants to go next |
| Crouched idle, walk, starts, stops | nothing | uses the low clips while he is asked to go low |
| Reversals and direction changes facing one way | nothing | facing an opponent, goes back the way he came, or off to a side, with the clip made for it |
| Loops that go round a curve | nothing | runs or walks round a curve with them, as tightly as they do |
| Idle variations: clips that stand at both ends and do not loop | nothing | plays one now and then while nothing is asked of him (the character's `Animation/IdleVary`: about how many seconds between them, 0 never) |
| Climbs and vaults: over it, onto it, up a wall, over it with a drop behind (the clip ends falling) | nothing | takes the one that fits the height, the speed, the foot in front and what is behind, and begins it when his feet fit it best; a clip made off one foot serves the other one too, played left for right; into a drop, it falls on by the physics and lands with a landing clip |
| Aiming poses: left, middle and right, by up, level and down (three or more, dropped together) | nothing | points where he is told with a mix of them, when the character's `Aim/Poses` is 1 |

Speeds are the loops' own, by direction: with slower clips to the side and back he goes slower that way.

A set without some of them does without: the plain jump, no crouch, no climb.

Of several clips that stand the same way, dropped together, the calmest becomes how he stands and the others his idle variations. One that moves more than a
little needs a word like Idle, Bored, Wait or Stretch in its name: a wave stands at both ends too, and is asked for.

What a drop sets, for a clip that is set by hand: a jump has `RootMotion` = `XYZ` and an `Air` marker, a climb `XYZ` and a `Traverse` marker, an aiming pose an
`Aim` marker, a start, a stop or a change of speed an `OpenEnd` marker, an action a `NoMatch` marker. Where in the clip a marker is does not matter. Dragging a
clip onto a picture of the Map sets the same. A climb that must not be played left for right (something carried in one hand): turn its `Mirrorable` off.

## Commands

Run as `<resource name>\<Command>`. Paths and values are text, in quotes.

| Command | |
|---|---|
| `ListClips` | every clip: name, imported name, options, and whether a compiled clip exists |
| `ListProperties [-Filter text]`, `SetProperty -Path -Value [-Before]` | descriptor properties (undoable); a clip's fields are `AnimPackage/ImportSources[G:s]/Clips[G:c]/<Name, Delete, Loop, DownsampleFPS, TrimStartFrame, TrimEndFrame, RootMotion>`; `RootMotion` takes `None`, `XZ Only` or `XYZ`; a source's `AnimPackage/ImportSources[G:s]/RootMotionFrom` takes `Body (measured)` (the default: the travel and the facing are measured from the hips and shoulders) or `Root bone (authored)` (they are the animation's own root bone's, as clips made with root motion in Unreal have it) |
| `ListOp -Path -Op Insert\|Delete\|Move -Index n [-ToIndex n]` | inserts, deletes or moves an element in the middle of a 1D array property (undoable); ordinal keys only |
| `SelectClip -Source s -Clip c` | which clip plays (view state) |
| `AddClips -From "Assets\Folder\|Assets\File.fbx"` | what dropping them on the Map does: adds, saves and compiles (undoable); a path outside the project is copied in first |
| `ReadClips` | what the wand of the Map does: reads what every clip is from its motion (undoable) |
| `ClipUse -Clip name -As Loops\|Starts\|Stops\|Pivots\|Turns\|"Speed changes"\|Stands\|Jumps\|Climbs\|Aiming\|Actions` | what dragging a clip onto a picture of the Map does (undoable) |
| `ClipMap [-Show Loops] [-Low 0\|1]` | what the Map shows, and where each clip is |
| `Play`, `Pause`, `Seek -Time seconds`, `SetSpeed -Index step`, `PlaybackInfo` | the transport (view state) |
| `Save`, `Compile`, `Undo`, `Redo` | |
| `CompileStatus [-Lines n]` | how the last compile went: state, unsaved changes, validation errors, the end of the log |
| `SetCamera [-Yaw -Pitch -Distance -Target x,y,z]`, `GetCamera`, `FrameSubject` | the preview camera (degrees), read back, or refitted to the subject (view state, not undoable) |
