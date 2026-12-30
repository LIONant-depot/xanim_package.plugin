#ifndef XANIM_PACKAGE_EDITOR_H
#define XANIM_PACKAGE_EDITOR_H
#pragma once

// The Anim Package editor: opens an animation package from the asset browser in its own window. The clips the compiler found in the import
// files are listed with their options (name, delete, loop, down sample, trim, root motion), edited in the table or through commands, all
// undoable. A clip plays on the skeleton it is bound to, in a 3D view, with a transport bar and a timeline. Hosts include this header and open
// editors through xeditor::open_resource_editors.
#include <fstream>
#include "source/Tools/Editor/xeditor_descriptor_editor.h"
#include "source/Tools/Editor/xeditor_camera_toolbar.h"
#include "source/Tools/Editor/xeditor_frame_recorder.h"      // Render video: the preview, frame by frame, to a video
#include "dependencies/xeditor/include/xeditor/hint.h"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_inspector_pickers.h"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_resources.h"
#include "plugins/xskeleton.plugin/source/Editor/xskeleton_viewport.h"
#include "plugins/xgeom_skin.plugin/source/Editor/xgeom_skin_editor_under.h"     // the skin under the bones (shared with the Ragdoll editor)
#include "plugins/xgeom_skin.plugin/source/xgeom_skin_xgpu_runtime.h"
#include "plugins/xanim_package.plugin/source/xanim_package.h"
#include <commdlg.h>                                                    // (the video Browse... dialog)
#pragma comment( lib, "comdlg32.lib" )
#include "plugins/xanim_package.plugin/source/xanim_package_descriptor.h"
#include "plugins/xanim_package.plugin/source/xanim_package_xgpu_rsc_loader.h"
#include "plugins/xanim_package.plugin/source/xanim_package_xgpu_rsc_loader.cpp"        // the resource loader: compiled once, in the host's translation unit
#include "source/Tools/xgpu_imgui_timeline.h"
#include "plugins/xretarget.plugin/source/xretarget_descriptor.h"
#include "plugins/xretarget.plugin/source/xretarget_mapping.h"
#include "plugins/xragdoll.plugin/source/xragdoll_xgpu_rsc_loader.h"        // (the posing tool's solid body: the character's own ragdoll, its shapes fitted to the skin; the loader is compiled where the Ragdoll editor is)
#include "plugins/xragdoll.plugin/source/xragdoll_body_graph.h"
#include "dependencies/xAnimation/source/ik/xanimation_solid_bodies.h"
#include "dependencies/xAnimation/source/xanimation.h"
#include "dependencies/xAnimation/source/adapters/xanimation_resources.h"     // (KUX2: MakeSkeleton, SampleClip - the runtime's own sampling)
#include "dependencies/xAnimation/source/blend/xanimation_overlay.h"          // (KUX2: the runtime overlay slot's mix)
#include "plugins/xanim_package.plugin/source/Editor/xanim_package_kimodo.h"
#include "plugins/xanim_package.plugin/source/Editor/xanim_package_clip_map.h"
#include "plugins/xanim_package.plugin/source/Editor/xanim_package_add_clips.h"
#include "plugins/xanim_package.plugin/source/xanim_package_layers.h"
#include "plugins/xskeleton.plugin/source/xskeleton_joints.h"
#include "source/Tools/Editor/xeditor_timeline.h"
#include "plugins/xskeleton.plugin/source/Editor/xskeleton_posing_handles.h"
#include "dependencies/ImGuizmo/src/ImGuizmo.h"

#include <charconv>
#include <functional>
#include <map>
#include <unordered_map>

namespace xanim_package_editor
{
    // Segoe MDL2 trash can: the header of the Delete column
    inline constexpr const char* g_DeleteIcon = "\xEE\x9D\x8D";

    inline const char* RootMotionModeName(xanim_package::root_motion_mode Mode) noexcept
    {
        switch (Mode)
        {
        case xanim_package::root_motion_mode::NONE:    return "None";
        case xanim_package::root_motion_mode::XZ_ONLY: return "XZ Only";
        case xanim_package::root_motion_mode::XYZ:     return "XYZ";
        }
        return "?";
    }

    //--------------------------------------------------------------------------------------------
    // Playback commands: which clip plays, and where. Playing is view state, not part of the resource, so these are queries: not undoable and
    // they never dirty the descriptor.
    //--------------------------------------------------------------------------------------------
    struct session;

    struct playback_cmd : xundo::query_command_base
    {
        enum class kind { clip_map, clip_use, add_clips, read_clips, select_clip, play, pause, seek, set_speed, info, list_clips, kimodo_generate, kimodo_accept, kimodo_discard, kimodo_info, kimodo_settings, kimodo_inbetween, kimodo_inbetween_accept, kimodo_inbetween_discard, primitive_approach, anchor_move, interaction_validate, interaction_accept, interaction_list, space_weight, layer_add, layer_mask, layers_info, pose_key, suggest_pose, suggest_pose_accept, layer_timeline, layer_timeline_edit, layer_parent
                        , pose_tool, pose_drag, pose_pin, pose_mirror, pose_copy, pose_paste, pose_suggest, kimodo_layer_add, kimodo_regenerate, kimodo_accept_candidate, kimodo_show, bake_to_pose, kimodo_takes_to_layers, kimodo_take_check, pose_rotate, new_clip, ik_key, key_selected, auto_key, clip_event, detect_footsteps, ball_flight, render_video, preview_overlay, motion_paths, pose_settle };

        session&    m_Session;
        kind        m_Kind;
        const char* m_pHelp;

        playback_cmd(xundo::system& System, session& Session, kind Kind, const char* pName, const char* pHelp) noexcept
            : query_command_base(System, pName, nullptr), m_Session(Session), m_Kind(Kind), m_pHelp(pHelp) { RegisterArguments(); }

        const char* getCommandHelp() const noexcept override { return m_pHelp; }
        void RegisterArguments() noexcept override
        {
            switch (m_Kind)
            {
            case kind::select_clip: m_hA = m_Parser.addOption("Source", "Import source index",       false, 1); m_hB = m_Parser.addOption("Clip", "Clip index in that source", false, 1);
                                    m_hC = m_Parser.addOption("Name", "The clip's name, instead of -Source and -Clip (another editor opening this one at a clip)", false, 1); break;
            case kind::clip_map:    m_hA = m_Parser.addOption("Show", "Loops, Starts, Stops, Pivots, Turns, \"Speed changes\", Stands or Actions", false, 1); m_hB = m_Parser.addOption("Low", "1: the crouched ones, 0: the upright ones", false, 1); break;
            case kind::clip_use:    m_hA = m_Parser.addOption("Clip", "The clip's name", true, 1); m_hB = m_Parser.addOption("As", "Loops, Starts, Stops, Pivots, Turns, \"Speed changes\", Stands or Actions", true, 1); break;
            case kind::add_clips:   m_hA = m_Parser.addOption("From", "Files or folders under the project (Assets\\...), separated by |", true, 1); break;
            case kind::seek:        m_hA = m_Parser.addOption("Time",   "Seconds from the clip start", true, 1); break;
            case kind::set_speed:   m_hA = m_Parser.addOption("Index",  "Playback speed step (0.25x .. 3x)", true, 1); break;
            case kind::interaction_accept:
                m_hA = m_Parser.addOption("Interaction", "Its name (default Sit)", false, 1);
                m_hB = m_Parser.addOption("Prop", "The standing preview prop with the pivot", true, 1);
                m_hC = m_Parser.addOption("From", "\"x z yaw\": the approach's start in the pivot's frame", true, 1);
                break;
            case kind::space_weight:
                m_hA = m_Parser.addOption("Weight", "0..1: the selected loop (0) to its SpaceWith loop (1); -1: off", true, 1);
                break;
            case kind::interaction_validate:
                m_hA = m_Parser.addOption("Prop", "The standing preview prop with the pivot", true, 1);
                m_hB = m_Parser.addOption("From", "\"x z yaw\": the approach's start in the pivot's frame (as PrimitiveApproach -From)", true, 1);
                break;
            case kind::anchor_move:
                m_hA = m_Parser.addOption("Prop",   "The standing preview prop", true, 1);
                m_hB = m_Parser.addOption("Anchor", "Its anchor's name", true, 1);
                m_hC = m_Parser.addOption("Pos",    "\"x y z\" the anchor's new place in the prop's frame", true, 1);
                break;
            case kind::primitive_approach:
                m_hA = m_Parser.addOption("Prop",    "The preview prop with the pivot (and the interaction box)", true, 1);
                m_hB = m_Parser.addOption("From",    "\"x z yaw\": where the character starts, metres and degrees in the PIVOT's frame (+Z: the pivot's facing)", true, 1);
                m_hC = m_Parser.addOption("Seconds", "Length (default: the distance at 1 m/s + 0.6 s)", false, 1);
                m_hD = m_Parser.addOption("Seed",    "Seed (default 1)", false, 1);
                m_hE = m_Parser.addOption("Prompt",  "Words for the approach (default: a person walks over and stops)", false, 1);
                m_hF = m_Parser.addOption("Route",   "A file of rows \"t x z yaw\" in the START's frame (walk past, turn, back up); its last row is moved onto the entry", false, 1);
                m_hG = m_Parser.addOption("Seeds",   "\"1 2 3\": candidates, each through the gate (InteractionValidate), ranked; the best stays on preview", false, 1);
                break;
            case kind::kimodo_generate:
                m_hA = m_Parser.addOption("Prompt",  "What the motion is, in words (or -Video)", false, 1);
                m_hB = m_Parser.addOption("Seconds", "Length in seconds (default 5)", false, 1);
                m_hC = m_Parser.addOption("Seed",    "Seed (default 1): another seed, another take", false, 1);
                m_hD = m_Parser.addOption("Path",    "\"vx vz\" metres per second: the root goes straight at this velocity (+Z ahead, +X to the left) while facing ahead the whole take - strafes, a backward walk (Kimodo's root path + heading constraints)", false, 1);
                m_hE = m_Parser.addOption("Goal",    "\"x z from to\": the root stays where it starts until 'from' seconds and is at (x, z) metres (+Z ahead, +X to the left) from 'to' on, facing ahead the whole take - a step or a stagger that ends where it must (recovery clips, R68)", false, 1);
                m_hF = m_Parser.addOption("Video",   "A video file instead of a prompt: the motion of its main person (xmocap capture; -Start s, -Seconds s of it)", false, 1);
                m_hG = m_Parser.addOption("Start",   "With -Video: where in the video the take starts, seconds (default 0)", false, 1);
                m_hI = m_Parser.addOption("Loop",    "1 with -Path: generated as a closed loop (a first take, then again with its first frame pinned at both ends)", false, 1);
                m_hH = m_Parser.addOption("Track",   "A file of rows \"t x z yaw\" (seconds, metres +Z ahead +X to the left, degrees +toward +X): the root follows this path AND faces this way, interpolated per frame - a pivot, a turn on the spot, a curve with its own facing (C132)", false, 1);
                break;
            case kind::kimodo_inbetween:
                m_hA = m_Parser.addOption("Layer", "The Pose layer's index in the selected clip", true, 1);
                m_hB = m_Parser.addOption("From",  "Seconds: the span's start (a key, kept)", true, 1);
                m_hC = m_Parser.addOption("To",    "Seconds: the span's end (a key, kept)", true, 1);
                m_hD = m_Parser.addOption("Seed",  "Seed (default 1): another seed, another in-between", false, 1);
                m_hE = m_Parser.addOption("Seeds", "\"1 2 3\": CANDIDATES, nothing written - each with its seams; then KimodoInbetweenAccept -Candidate i", false, 1);
                break;
            case kind::kimodo_inbetween_accept:
                m_hA = m_Parser.addOption("Candidate", "Which candidate (default 0)", false, 1);
                break;
            case kind::kimodo_settings:
                m_hA = m_Parser.addOption("Steps",    "Denoising steps (more: slower, can be cleaner; 0 = Kimodo's default)", false, 1);
                m_hB = m_Parser.addOption("Guidance", "\"text constraint\": how strongly the take follows the prompt and the constraints (0 0 = Kimodo's default)", false, 1);
                m_hC = m_Parser.addOption("NoPost",   "1: skip Kimodo's post-processing (foot clean-up); 0: keep it (default)", false, 1);
                break;
            case kind::kimodo_accept:
                m_hA = m_Parser.addOption("Name",  "The clip's file name (default: from the prompt)", false, 1);
                m_hB = m_Parser.addOption("Layer", "1: the take becomes a layer of the selected clip at the playhead (a Kimodo layer whose take it is; one undo step) instead of a clip of its own", false, 1);
                break;
            case kind::layer_add:
                m_hA = m_Parser.addOption("Source", "The import source's key (its path, as ListClips shows it); not for -Kind Pose", false, 1);
                m_hB = m_Parser.addOption("Clip",   "The clip there (its original name); not for -Kind Pose", false, 1);
                m_hC = m_Parser.addOption("Name",   "The layer's name", false, 1);
                m_hD = m_Parser.addOption("Kind",   "Clip (default), Pose, Folder (organizes: pass-through) or Group (isolated: its children mix, then it blends with its weight and mask)", false, 1);
                break;
            case kind::pose_key:
                m_hA = m_Parser.addOption("Layer",  "The Pose layer's index in the selected clip", true, 1);
                m_hB = m_Parser.addOption("Bone",   "The bone (its name)", true, 1);
                m_hC = m_Parser.addOption("Time",   "Seconds", true, 1);
                m_hD = m_Parser.addOption("Turn",   "\"x y z\" degrees: the key's pose = this turn (parent side) applied to the layers below at that time (default 0 0 0: the pose below)", false, 1);
                m_hE = m_Parser.addOption("Offset", "1: store the turn itself as an offset key (additive layers) instead of the absolute pose", false, 1);
                m_hF = m_Parser.addOption("Move",   "\"x y z\" model units: also a position key - the position below moved by this (the hips' shift; any bone); with -Offset the move itself", false, 1);
                break;
            case kind::suggest_pose:
                m_hA = m_Parser.addOption("Time",   "Seconds: the key", true, 1);
                m_hB = m_Parser.addOption("Move",   "\"Bone dx dy dz\": a handle moved, centimetres in the model frame (Bone: a bone name or LeftHand/RightHand/LeftFoot/RightFoot)", false, 1);
                m_hC = m_Parser.addOption("Pin",    "Handles held where they are (default \"LeftFoot RightFoot\"; \"none\" for none)", false, 1);
                m_hD = m_Parser.addOption("Seeds",  "\"1 2 3\": one candidate per seed (default 1)", false, 1);
                m_hE = m_Parser.addOption("Prompt", "What the pose is, in words (default: none)", false, 1);
                break;
            case kind::suggest_pose_accept:
                m_hA = m_Parser.addOption("Layer",     "The Pose layer the keys go on (the top layer of the clip)", true, 1);
                m_hB = m_Parser.addOption("Candidate", "Which candidate (default 0)", false, 1);
                m_hC = m_Parser.addOption("Refine",    "0: no Refine Motion (Kimodo regenerating +-0.5 s around the key so it moves naturally); default 1", false, 1);
                m_hD = m_Parser.addOption("MaxWindow", "Seconds per Kimodo window (default 10, Kimodo's limit): a longer refine scope is generated as overlapping windows stitched together; a smaller value tests the stitching", false, 1);
                break;
            case kind::layer_timeline:
                m_hA = m_Parser.addOption("Time",   "Seconds: the playhead (a seek: the descriptor is not touched)", false, 1);
                m_hB = m_Parser.addOption("Solo",   "\"row 0|1\": audition a layer row (editor only, never in the build)", false, 1);
                m_hC = m_Parser.addOption("Fold",   "A row to fold (view state)", false, 1);
                m_hD = m_Parser.addOption("Unfold", "A row to unfold (view state)", false, 1);
                m_hE = m_Parser.addOption("Frame",  "\"a b\" seconds: the view shows that span", false, 1);
                break;
            case kind::layer_timeline_edit:
                m_hA = m_Parser.addOption("Ops", "A timeline plan (\"rev N; seg row item start end offset ein eout; key row item tick\", ticks: 6000 a second) or row ops \"mute row 0|1; lock row 0|1; move row above_row; delete row item\"", true, 1);
                break;
            case kind::layer_mask:
                m_hA = m_Parser.addOption("Layer", "The layer's index in the selected clip", true, 1);
                m_hB = m_Parser.addOption("Bone",  "The bone (its name): added with its branch, or removed when it is in the mask", false, 1);
                m_hC = m_Parser.addOption("Only",  "1: this bone only (not its branch)", false, 1);
                m_hD = m_Parser.addOption("Shared", "A skeleton mask group by name: the layer uses it instead of its own entries (\"\" = back to its own)", false, 1);
                break;
            case kind::layer_parent:
                m_hA = m_Parser.addOption("Layer",  "The layer's index in the selected clip", true, 1);
                m_hB = m_Parser.addOption("Parent", "The folder's or group's index; -1 = the top level", true, 1);
                break;
            case kind::pose_tool:
                m_hA = m_Parser.addOption("On",   "1: the Pose tool on (handles in the viewport), 0: off", false, 1);
                m_hB = m_Parser.addOption("Bone", "Select a bone for FK (its tip handle turns it)", false, 1);
                break;
            case kind::pose_drag:
                m_hA = m_Parser.addOption("Effector", "LeftHand, RightHand, LeftFoot, RightFoot, Head, Hips or a bone name", true, 1);
                m_hB = m_Parser.addOption("Move",     "\"dx dy dz\" centimetres in the model frame", true, 1);
                m_hC = m_Parser.addOption("Pins",     "auto (default: the feet in contact at that time + the pins set), none, or handle names", false, 1);
                m_hD = m_Parser.addOption("Only",     "1: FK - only this bone turns (its tip goes toward the move)", false, 1);
                m_hE = m_Parser.addOption("Time",     "Seconds (default: the playhead)", false, 1);
                m_hF = m_Parser.addOption("Commit",   "0: preview only (nothing written); default 1: keys on the top Pose layer, one undo step", false, 1);
                m_hG = m_Parser.addOption("Solid",    "1: the body solid (no part in the floor or in itself), 0: posing goes through; sets the Pose toolbar's Solid (default: as it is)", false, 1);
                m_hH = m_Parser.addOption("Attach",   "\"x y z\": drag this point of the bone (its frame, model units) instead of its handle - as a press anywhere on the body", false, 1);
                break;
            case kind::pose_pin:
                m_hA = m_Parser.addOption("Handle", "A handle to pin or unpin (toggle)", false, 1);
                m_hB = m_Parser.addOption("Preset", "Feet, Hands, Both, None, Auto (feet in contact pinned automatically on/off: \"Auto 1|0\"), or Preserve (an edit keeps the swinging feet on their own paths: \"Preserve 1|0\")", false, 1);
                break;
            case kind::pose_mirror: case kind::pose_copy: case kind::pose_paste:
                m_hA = m_Parser.addOption("Time", "Seconds (default: the playhead)", false, 1);
                break;
            case kind::pose_suggest:
                m_hA = m_Parser.addOption("Seeds",  "\"1 2 3\": one candidate each (default)", false, 1);
                m_hB = m_Parser.addOption("Prompt", "What the pose is, in words", false, 1);
                m_hC = m_Parser.addOption("Accept", "A candidate's index: written as keys (one undo step, with Refine Motion)", false, 1);
                m_hD = m_Parser.addOption("Show",   "A candidate's index to preview (Tab in the viewport), or -1: none (Esc)", false, 1);
                break;
            case kind::kimodo_layer_add:
                m_hA = m_Parser.addOption("Prompt",  "What the motion is, in words", true, 1);
                m_hB = m_Parser.addOption("Seconds", "Its length (0.5 .. 10: one take; default 2)", false, 1);
                m_hC = m_Parser.addOption("Start",   "Where it starts in the clip, seconds (default: the playhead)", false, 1);
                m_hD = m_Parser.addOption("Seed",    "Seed (default 1)", false, 1);
                m_hE = m_Parser.addOption("Name",    "The layer's name", false, 1);
                break;
            case kind::kimodo_regenerate:
                m_hA = m_Parser.addOption("Layer", "The Kimodo layer's index in the selected clip", true, 1);
                m_hB = m_Parser.addOption("Seeds", "\"1 2 3\": one candidate per seed (alternatives); default: the layer's seed", false, 1);
                m_hC = m_Parser.addOption("Wait",  "1: wait for the background run to end (scripts)", false, 1);
                break;
            case kind::kimodo_accept_candidate: m_hA = m_Parser.addOption("Candidate", "Which candidate (default 0)", false, 1); break;
            case kind::kimodo_show:             m_hA = m_Parser.addOption("Candidate", "A candidate to preview at the playhead, -1: none", true, 1); break;
            case kind::bake_to_pose:
                m_hA = m_Parser.addOption("Layer", "The Kimodo layer's index", true, 1);
                m_hB = m_Parser.addOption("Every", "A key every N frames (default 1: every frame)", false, 1);
                break;
            case kind::new_clip:
                m_hA = m_Parser.addOption("Name",     "The new animation's name", true, 1);
                m_hB = m_Parser.addOption("Seconds",  "Its length (default 2)", false, 1);
                m_hC = m_Parser.addOption("FPS",      "Its frame rate (default 30)", false, 1);
                m_hD = m_Parser.addOption("FromPose", "rest (default) or playhead: start from the pose at the playhead (keys at 0)", false, 1);
                break;
            case kind::ik_key:
                m_hA = m_Parser.addOption("Effector", "LeftHand, RightHand, LeftFoot, RightFoot, Head, Hips or a bone name", true, 1);
                m_hB = m_Parser.addOption("Time",     "Seconds (default: the playhead)", false, 1);
                m_hC = m_Parser.addOption("Pos",      "\"x y z\" model-space target of the handle (default: where it is now)", false, 1);
                m_hD = m_Parser.addOption("Pin",      "1: pinned (held until the next key), 0: not (default: the handle's pin state)", false, 1);
                m_hE = m_Parser.addOption("Rot",      "1: key its rotation too (default 0)", false, 1);
                m_hF = m_Parser.addOption("Delete",   "1: delete the effector's IK key at that time", false, 1);
                m_hG = m_Parser.addOption("Probe",    "1: only report where the handle is at that time (model space, the composed animation), no key", false, 1);
                m_hH = m_Parser.addOption("Prop",     "A preview prop's name (the description's PreviewProps): the target is that prop's centre at that time (a foot on the ball)", false, 1);
                break;
            case kind::key_selected:
                m_hA = m_Parser.addOption("All",  "1: every bone the layer owns (Shift+K), else the selected bone or handle (K)", false, 1);
                m_hB = m_Parser.addOption("Time", "Seconds (default: the playhead)", false, 1);
                break;
            case kind::auto_key:
                m_hA = m_Parser.addOption("On", "1: edits write keys (default), 0: edits are a pending pose that K keys", true, 1);
                break;
            case kind::pose_rotate:
                m_hA = m_Parser.addOption("Bone", "The bone (its name)", true, 1);
                m_hB = m_Parser.addOption("Turn", "\"x y z\" degrees about the model's axes, applied to the bone's current world rotation", true, 1);
                m_hC = m_Parser.addOption("Time", "Seconds (default: the playhead)", false, 1);
                break;
            case kind::kimodo_takes_to_layers:  m_hA = m_Parser.addOption("Layer", "The Pose layer whose stored takes become Kimodo layers", true, 1); break;
            case kind::pose_settle:
                m_hA = m_Parser.addOption("Time",   "Seconds (default: the playhead)", false, 1);
                m_hB = m_Parser.addOption("Steps",  "At most this many steps (default 60)", false, 1);
                m_hC = m_Parser.addOption("Commit", "0: preview only (nothing written); default 1: keys on the top Pose layer, one undo step", false, 1);
                break;
            case kind::motion_paths:
                m_hA = m_Parser.addOption("On",     "1: show the motion paths (hands, feet, hips, head) and onion skins around the playhead; 0: hide", false, 1);
                m_hB = m_Parser.addOption("Window", "Seconds before and after the playhead the paths cover (default 1)", false, 1);
                m_hC = m_Parser.addOption("Onion",  "Onion ghosts each side of the playhead (0-4, default 2)", false, 1);
                m_hD = m_Parser.addOption("Step",   "Frames between onion ghosts (default 6)", false, 1);
                break;
            case kind::preview_overlay:
                m_hA = m_Parser.addOption("Clip",     "The overlay clip's name (empty: off)", true, 1);
                m_hB = m_Parser.addOption("From",     "The bone it starts at (empty: the whole body)", false, 1);
                m_hC = m_Parser.addOption("Additive", "1: added on the clip (relative to the overlay's first frame); 0: over it", false, 1);
                m_hD = m_Parser.addOption("Weight",   "0..1 (default 1)", false, 1);
                break;
            case kind::render_video:
                m_hA = m_Parser.addOption("Fps",     "Frames per second of the video (default 30)", false, 1);
                m_hB = m_Parser.addOption("Seconds", "How long (default: the clip's length)", false, 1);
                m_hC = m_Parser.addOption("Cancel",  "1: stop a recording", false, 1);
                break;
            case kind::ball_flight:
                m_hA = m_Parser.addOption("Effector", "What kicks it: RightFoot (default), LeftFoot, a hand or a bone", false, 1);
                m_hB = m_Parser.addOption("Time",     "Seconds: the contact (default: the playhead)", false, 1);
                m_hC = m_Parser.addOption("Prop",     "The ball: a preview prop's name (default Ball)", false, 1);
                m_hD = m_Parser.addOption("Off",      "1: hide the flight", false, 1);
                break;
            case kind::clip_event:
                m_hA = m_Parser.addOption("Add",    "A new event's name (at -Time, default the playhead)", false, 1);
                m_hB = m_Parser.addOption("Id",     "The event to change (its id, hex, as the list shows)", false, 1);
                m_hC = m_Parser.addOption("Delete", "The event to delete (its id)", false, 1);
                m_hD = m_Parser.addOption("Kind",   "Marker (default), Footstep, Contact (an interval) or Sync", false, 1);
                m_hE = m_Parser.addOption("Time",   "Seconds: where it is (a contact: where it starts)", false, 1);
                m_hF = m_Parser.addOption("End",    "Seconds: an interval's end (-1: a point)", false, 1);
                m_hG = m_Parser.addOption("Bone",   "The bone it is about (a foot, a hand); with -Id, \"-\" clears it", false, 1);
                m_hH = m_Parser.addOption("Name",   "With -Id: its new name", false, 1);
                break;            default: break;
            }
        }
        std::string Query() noexcept override;

        xcmdline::parser::handle m_hA, m_hB, m_hC, m_hD, m_hE, m_hF, m_hG, m_hH, m_hI;
    };

    //--------------------------------------------------------------------------------------------
    // The editor
    //--------------------------------------------------------------------------------------------
    // The Animation Package editor's own actions (Preview/...).
    struct anim_actions
    {
        session* m_pS = nullptr;
        anim_actions() noexcept = default;
        explicit anim_actions(session& S) noexcept : m_pS(&S) {}

        void        PlayPause() noexcept;       const char* WhyNoPlayPause() const noexcept;
        void        RegenerateBetweenKeys() noexcept;   const char* WhyNoRegenerate() const noexcept;
        void        Use1() noexcept; void Use2() noexcept; void Use3() noexcept;
        const char* WhyNoUse1() const noexcept; const char* WhyNoUse2() const noexcept; const char* WhyNoUse3() const noexcept;

        XPROPERTY_DEF
        ( "AnimPackage", anim_actions
        , obj_scope<"Preview"
            , obj_action<"PlayPause", &anim_actions::PlayPause
                , member_help<"Plays or pauses the selected clip in the preview">
                , ximgui::actions::member_keys<"P">
                , member_dynamic_reason<+[](const anim_actions& A) noexcept -> const char* { return A.WhyNoPlayPause(); }> >
            >
        , obj_scope<"Timeline"
            , obj_action<"RegenerateBetweenKeys", &anim_actions::RegenerateBetweenKeys
                , member_help<"Kimodo regenerates the motion between the two keys around the playhead (both kept, nothing outside changes): three candidates, nothing written until you use one">
                , member_dynamic_reason<+[](const anim_actions& A) noexcept -> const char* { return A.WhyNoRegenerate(); }> >
            , obj_action<"UseCandidate1", &anim_actions::Use1, member_help<"Writes in-between candidate 1 (one undo step)">, member_dynamic_reason<+[](const anim_actions& A) noexcept -> const char* { return A.WhyNoUse1(); }> >
            , obj_action<"UseCandidate2", &anim_actions::Use2, member_help<"Writes in-between candidate 2 (one undo step)">, member_dynamic_reason<+[](const anim_actions& A) noexcept -> const char* { return A.WhyNoUse2(); }> >
            , obj_action<"UseCandidate3", &anim_actions::Use3, member_help<"Writes in-between candidate 3 (one undo step)">, member_dynamic_reason<+[](const anim_actions& A) noexcept -> const char* { return A.WhyNoUse3(); }> >
            >
        )
    };
    XPROPERTY_REG(anim_actions)
    XIMGUI_ACTIONS_OWNER(anim_actions)

    struct session : xeditor::descriptor_editor
    {
        using desc = xanim_package_desc::descriptor;

        playback_cmd                                    m_SelectClip, m_Play, m_Pause, m_Seek, m_SetSpeed, m_Info, m_ListClips;
        playback_cmd                                    m_KimodoGenerate, m_KimodoAccept, m_KimodoDiscard, m_KimodoInfo, m_KimodoSettings, m_KimodoInbetween, m_KimodoInbetweenAccept, m_KimodoInbetweenDiscard, m_PrimitiveApproach, m_AnchorMove, m_InteractionValidate, m_InteractionAccept, m_InteractionList, m_SpaceWeight;
        playback_cmd                                    m_LayerAdd, m_LayerMask, m_LayersInfo, m_PoseKey, m_SuggestPose, m_SuggestPoseAccept, m_LayerTimeline, m_LayerTimelineEdit, m_LayerParent;
        playback_cmd                                    m_PoseTool, m_PoseDrag, m_PosePin, m_PoseMirror, m_PoseCopy, m_PosePaste, m_PoseSuggest;
        playback_cmd                                    m_ClipMapCmd, m_ClipUseCmd, m_AddClipsCmd, m_ReadClipsCmd;
        std::vector<std::wstring>                       m_NewSources;           // added, waiting for the compile that lets their motion be measured
        std::string                                     m_AddNote;              // what the last adding did, shown on the Map
        bool                                            m_bAddFailed = false;
        struct drop_wait { std::uint64_t m_Skeleton = 0; std::vector<std::filesystem::path> m_Paths; };
        drop_wait                                       m_DropWait;             // a drop that waits for the skeleton made for it (FindSkeleton)
        std::string                                     m_AddOn;                // the skeleton the last drop found by itself
        clip_map_view                                   m_ClipMap;              // the Map panel
        playback_cmd                                    m_KimodoLayerAdd, m_KimodoRegenerate, m_KimodoAcceptCandidate, m_KimodoShow, m_BakeToPose, m_KimodoTakesToLayers, m_KimodoTakeCheck, m_PoseRotate, m_NewClip, m_IkKeyCmd, m_KeySelected, m_AutoKey, m_ClipEvent, m_DetectFootsteps, m_BallFlight, m_RenderVideoCmd, m_PreviewOverlayCmd, m_MotionPathsCmd, m_PoseSettleCmd;
        // KUX2 (R66): a runtime overlay slot (the Animation component's Overlay) previewed over the selected clip with the runtime's own mix
        std::string m_OvPrevClip, m_OvPrevFrom, m_OvPrevMaskFrom = "\x01"; bool m_bOvPrevAdditive = false; float m_OvPrevWeight = 1.0f;
        xanimation::skeleton_data m_OvPrevSD; const void* m_pOvPrevSkel = nullptr;
        xanimation::pose m_OvPrevBase, m_OvPrevPose, m_OvPrevRef, m_OvPrevScratch; std::vector<float> m_OvPrevMask;
        // the last accepted candidate (its frames on this skeleton): KimodoTakeCheck compares the compiled take with it
        std::uint64_t m_KAcceptedLayer = 0; std::vector<xmath::transform3> m_KAcceptedFrames; int m_KAcceptedW = 0;

        // Layers (the layered edit mode): the compiler's layer-sources cache, the selected clip's live composition (same function as the compile)
        std::vector<xanim_package_layers::source_frames> m_LayerSources;
        std::vector<xmath::transform3>                  m_LayerComposed;        // the selected clip's layers composed now (source frames, before trim/downsample/root motion)
        int                                             m_LayerComposedFPS = 30;
        int                                             m_LayerComposedFrames = 0;
        std::string                                     m_LayerSig;             // what m_LayerComposed was made from
        xanim_package_layers::report                    m_LayerReport;
        std::string                                     m_LayerError;
        int                                             m_iLayer = -1;          // the layer the panel edits
        int                                             m_iSolo = -1;           // a layer auditioned alone (with the clip below it): editor state only, never in the build
        double                                          m_LayerComposeMs = 0;   // the last live recompose (the preview budget is < 100 ms)
        bool                                            m_bLayerLive = true;    // the viewport shows the live composition (not the compiled clip)
        bool                                            m_bMaskEdit = false;    // a click on a bone adds/removes it from the selected layer's mask
        std::set<int>                                   m_MaskShown;            // the selected layer's masked bones (drawn selected)

        // Kimodo (text to motion): one generation at a time; its result previews until accepted or discarded
        struct kimodo_state
        {
            kimodo::job                                 m_Job;
            kimodo::bvh                                 m_Preview;              // the generated motion, not in the assets yet
            bool                                        m_bPreview = false;
            float                                       m_Time = 0.0f;
            bool                                        m_bPlaying = true;
            char                                        m_Prompt[1024] = "A person walks forward.";
            bool                                        m_bVideo = false;       // E42: the source is a video (xmocap) instead of text
            char                                        m_Video[512] = "";
            float                                       m_VideoStart = 0.0f;
            std::wstring                                m_VideoFramesPath;      // the capture's small frames (xmocap --frames-rgba), shown beside the preview
            std::vector<std::unique_ptr<xgpu::texture>> m_VideoTex;             // one per 30 fps frame
            int                                         m_VideoW = 0, m_VideoH = 0;
            char                                        m_Name[128] = "";
            float                                       m_Seconds = 5.0f;
            int                                         m_Steps = 0;            // KimodoSettings (Advanced): 0 = Kimodo's default
            float                                       m_CfgText = 0.0f, m_CfgConstraint = 0.0f;
            bool                                        m_bNoPost = false;
            void ApplySettings(void) { m_Job.m_Extra.clear(); if (m_Steps > 0) m_Job.m_Extra += std::format(L" --steps {}", m_Steps); if (m_CfgText > 0 || m_CfgConstraint > 0) m_Job.m_Extra += std::format(L" --cfg_text {:.3f} --cfg_constraint {:.3f}", m_CfgText, m_CfgConstraint); if (m_bNoPost) m_Job.m_Extra += L" --no-postprocess"; }
            std::string SettingsText(void) const { return std::format("KimodoSettings: steps {}, guidance {:.2f} {:.2f}, post-processing {}", m_Steps > 0 ? std::to_string(m_Steps) : std::string("default"), m_CfgText, m_CfgConstraint, m_bNoPost ? "off" : "on"); }
            int                                         m_Seed = 1;
            std::string                                 m_PromptUsed;           // what the preview was made from
            float                                       m_SecondsUsed = 0.0f;
            int                                         m_SeedUsed = 0;
            std::string                                 m_Status;               // the last result, said in words
            bool                                        m_bStatusError = false;
            xrsc::skeleton                              m_SkeletonRef;          // the Kimodo Retarget's Source (SOMA 77): the preview draws on it
            std::vector<int>                            m_BoneToJoint;          // that skeleton's bone -> the BVH joint of the same name
            std::vector<xskeleton_editor::bone_world>   m_Bones;
            std::vector<float>                          m_Pos, m_World;

            // the preview on THIS package's skeleton: the compiler's own retarget path (the Retarget's mapping, ToSkeletonSpace, BakeFrames) run on the BVH
            struct retarget_ctx
            {
                xretarget_desc::descriptor              m_Descriptor;   // the mapping keeps views into its manifests: it lives as long as the mapping
                xretarget_desc::mapping                 m_Mapping;
                xanimation::retargeter                  m_Retargeter;
                xanimation::retarget_map                m_ReverseMap;   // Suggest Pose: this package's skeleton -> SOMA (the same links reversed)
                xanimation::retargeter                  m_Reverse;
                std::uint64_t                           m_Key = 0;
            };
            std::unique_ptr<retarget_ctx>               m_pRetarget;
            std::vector<xmath::transform3>              m_Baked;                // [frame][package skeleton bone], local
            int                                         m_nDst = 0;
            std::string                                 m_RetargetError;        // why the preview is on Kimodo's skeleton only
            bool                                        m_bShowSource = false;  // show Kimodo's own skeleton instead of this package's
            std::vector<xmath::fmat4>                   m_DstWorlds;
            std::vector<xskeleton_editor::bone_world>   m_DstBones;
        } m_K;

        // Suggest Pose (posing v2 step S): candidates only - nothing reaches the descriptor before SuggestPoseAccept
        struct suggest_candidate
        {
            int                                 m_Seed = 0;
            std::vector<xmath::transform3>      m_Pose;         // [bone] local: Kimodo's pose, corrected on this skeleton (pins, goals, limits)
            std::string                         m_Report;
        };
        struct suggest_state
        {
            std::vector<suggest_candidate>      m_Candidates;
            std::vector<std::uint8_t>           m_Owned;        // the bones a candidate may key (mapped to SOMA, rotation only)
            std::vector<xmath::transform3>      m_Original;     // the clip's pose at the key
            double                              m_Time = 0;
            std::string                         m_Sig;          // the clip and its layers when asked: a candidate is stale once they change
            std::string                         m_MovedBone;
            xmath::fvec3                        m_Target{ 0, 0, 0 };
            int                                 m_iHips = -1;   // the bone Kimodo's root drives: its translation is keyed too
        } m_Suggest;
        int m_RefineMaxFrames = 300;        // frames per Kimodo window (30 fps; Kimodo's 10 s limit): longer scopes are stitched windows

        xskeleton_editor::skeleton_viewport             m_Viewport;             // the shared 3D skeleton panel (the scene is m_Viewport.m_Scene)
        xeditor::camera_toolbar                         m_CameraToolbar;
        xeditor::camera_cmds                            m_CameraCmds;
        xrsc::anim_package                              m_Ref;
        xrsc::skeleton                                  m_SkeletonRef;
        xanim_package_desc::details                     m_Details;              // what the compiler found in the import files, last time it ran
        std::string                                     m_ErrorMessage;         // why nothing can be shown, when so
        bool                                            m_bShowable = false;    // the package and its skeleton are loaded and agree

        std::vector<xmath::fmat4>                       m_RestWorlds, m_PoseWorlds;
        xgeom_skin_editor::skin_under                   m_SkinUnder;            // the descriptor's PreviewSkin drawn under the bones (Skin button)
        bool                                            m_bShowSkin = true;
        bool                                            m_bFollow = true;       // the camera's target moves with the character (a walk stays in view)
        bool                                            m_bFollowHas = false; xmath::fvec3 m_FollowLast;
        xrsc::geom_skin                                 m_SkinRef;              // (our reference to the PreviewSkin: released on close or when it changes)
        std::vector<xrsc::skeleton>                     m_PoseSkelTries;        // (their skeletons, the same)
        std::vector<xrsc::geom_skin>                    m_PoseSkinTries;        // (skins asked for while looking for the ragdoll, still loading: kept until it is found)
        int                                             m_PoseRagdollWait = 0;  // pictures the posing tool has waited for a ragdoll or a skin to load (it builds its body again meanwhile)
        xrsc::ragdoll                                   m_PoseRagdollRef;       // (the ragdoll fitted to the PreviewSkin, whose shapes are the posing tool's solid body: released on close)
        xrsc::skeleton                                  m_SkinSkelRef;          // (the skin's own skeleton: its bones follow ours by name)
        std::vector<xmath::fmat4>                       m_SkinWorlds;
        xgpu::device*                                   m_pDevice = nullptr;
        std::vector<xskeleton_editor::bone_world>       m_PoseBones;
        std::vector<e19::draw_vert>                     m_Lines;

        int                                             m_iSelectedClip = -1;   // in the compiled package: drives playback
        int                                             m_iSelectedSource = -1, m_iSelectedDescriptorClip = -1;
        int                                             m_iRenameSource = -1, m_iRenameClip = -1;
        bool                                            m_bRenameStarted = false;
        std::string                                     m_RenameBuffer;
        int                                             m_IntBefore = 0;        // an integer field's value when its editing began

        float                                           m_TimeSeconds = 0.0f;
        int                                             m_LoopsElapsed = 0;
        bool                                            m_bPlaying = false;
        anim_actions                                    m_EditorActions{ *this };       // this editor's own keys (Preview/...)
        void RegisterActions(ximgui::actions::context& Ctx) noexcept override { Ctx.Scope(m_EditorActions, "Preview"); Ctx.Scope(m_EditorActions, "Timeline"); }
        int                                             m_iSpeedIndex = xgpu::tools::editors::g_DefaultSpeedIndex;
        xgpu::tools::imgui::timeline::state             m_Timeline;

        session(xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) noexcept
            : descriptor_editor("AnimPackage", Guid, LibraryGuid, pDevice)
            , m_SelectClip(m_Undo, *this, playback_cmd::kind::select_clip, "SelectClip", "Selects a clip to preview. Usage: SelectClip -Source index -Clip index (see ListClips) | SelectClip -Name clipname")
            , m_Play      (m_Undo, *this, playback_cmd::kind::play,        "Play",       "Plays the selected clip. Usage: Play")
            , m_Pause     (m_Undo, *this, playback_cmd::kind::pause,       "Pause",      "Pauses the playback. Usage: Pause")
            , m_Seek      (m_Undo, *this, playback_cmd::kind::seek,        "Seek",       "Moves the playback to a time in seconds. Usage: Seek -Time seconds")
            , m_SetSpeed  (m_Undo, *this, playback_cmd::kind::set_speed,   "SetSpeed",   "Sets the playback speed step (0 = 0.25x, 3 = 1x, 7 = 3x). Usage: SetSpeed -Index step")
            , m_Info      (m_Undo, *this, playback_cmd::kind::info,        "PlaybackInfo","The selected clip, the time and whether it plays. Usage: PlaybackInfo")
            , m_ClipMapCmd(m_Undo, *this, playback_cmd::kind::clip_map,    "ClipMap",    "The Map panel: which clips it shows and where each is. Usage: ClipMap [-Show Loops|Starts|Stops|Pivots|Turns|\"Speed changes\"|Stands|Jumps|Climbs|Aiming|Actions] [-Low 0|1]")
            , m_ClipUseCmd(m_Undo, *this, playback_cmd::kind::clip_use,   "ClipUse",    "Says what a clip is (what dragging it onto a picture of the Map does): its Loop switch, its markers (NoMatch, OpenEnd, Air, Traverse, Aim) and its RootMotion follow. One undo step. Usage: ClipUse -Clip name -As Loops|Starts|Stops|Pivots|Turns|\"Speed changes\"|Stands|Jumps|Climbs|Aiming|Actions")
            , m_AddClipsCmd(m_Undo, *this, playback_cmd::kind::add_clips,  "AddClips",   "Adds every animation file under the paths given (what dropping them on the Map does): the Retarget that fits each file's bones is found, and after the first compile each clip's switches are set from its motion. Two undo steps. Usage: AddClips -From \"Assets\\MyClips|Assets\\Other\\Run.fbx\"")
            , m_ReadClipsCmd(m_Undo, *this, playback_cmd::kind::read_clips, "ReadClips",  "Reads what every clip of the package is from its motion (the Map's wand), as for clips just added: loops, markers and RootMotion are set again, clips with a Strike or React marker stay. One undo step. Usage: ReadClips")
            , m_ListClips (m_Undo, *this, playback_cmd::kind::list_clips,  "ListClips",  "Every clip with its options and whether it is compiled. Usage: ListClips")
            , m_KimodoGenerate(m_Undo, *this, playback_cmd::kind::kimodo_generate, "KimodoGenerate", "Generates a motion from text with Kimodo, or captures a video's main person (-Video, xmocap); it previews until KimodoAccept or KimodoDiscard. Usage: KimodoGenerate -Prompt \"A person jumps.\" [-Seconds 5] [-Seed 1] | KimodoGenerate -Video clip.mp4 [-Start 0] [-Seconds 5]")
            , m_KimodoAccept  (m_Undo, *this, playback_cmd::kind::kimodo_accept,   "KimodoAccept",   "Saves the previewed Kimodo motion in the package's Kimodo folder and adds it as a source (undoable). Usage: KimodoAccept [-Name ClipName] [-Layer 1] (-Layer 1: a layer of the selected clip at the playhead instead of a clip)")
            , m_KimodoDiscard (m_Undo, *this, playback_cmd::kind::kimodo_discard,  "KimodoDiscard",  "Drops the previewed Kimodo motion (nothing was saved), or stops a generation or video capture still running (the Cancel button). Usage: KimodoDiscard")
            , m_KimodoSettings(m_Undo, *this, playback_cmd::kind::kimodo_settings, "KimodoSettings", "Kimodo's advanced generation settings for every generation from this editor (not saved, not undo steps): denoising steps, guidance (text, constraint), post-processing. 0 = Kimodo's default. Usage: KimodoSettings [-Steps 50] [-Guidance \"2 2\"] [-NoPost 0|1] (no option: shows them)")
            , m_KimodoInbetween(m_Undo, *this, playback_cmd::kind::kimodo_inbetween, "KimodoInbetween", "Regenerates the motion BETWEEN two times of a Pose layer with Kimodo at fixed timing: both edges kept, the layer's keys inside kept, nothing outside the span changes; one undo step; a report of skate and acceleration before and after. Another seed: Ctrl+Z and again. Usage: KimodoInbetween -Layer n -From s -To s [-Seed 1]")
            , m_KimodoInbetweenAccept(m_Undo, *this, playback_cmd::kind::kimodo_inbetween_accept, "KimodoInbetweenAccept", "Writes one candidate of KimodoInbetween -Seeds as one undo step; refused when the clip changed since (stale). Usage: KimodoInbetweenAccept [-Candidate 0]")
            , m_KimodoInbetweenDiscard(m_Undo, *this, playback_cmd::kind::kimodo_inbetween_discard, "KimodoInbetweenDiscard", "Drops the candidates of KimodoInbetween -Seeds; the clip stays as it was. Usage: KimodoInbetweenDiscard")
            , m_PrimitiveApproach(m_Undo, *this, playback_cmd::kind::primitive_approach, "PrimitiveApproach", "Smart Primitive: generates the approach into the selected clip's first frame from a start in the prop's interaction box (a Kimodo take, previewed; KimodoAccept keeps it). Usage: PrimitiveApproach -Prop Chair -From \"x z yaw\" [-Seconds s] [-Seed n] [-Prompt words]")
            , m_AnchorMove(m_Undo, *this, playback_cmd::kind::anchor_move, "AnchorMove", "Smart Primitive: moves a prop anchor in the prop's frame; every IK key bound to it (IkKey -Prop Chair/Seat) follows, in every clip. One undo step. Usage: AnchorMove -Prop Chair -Anchor Seat -Pos \"x y z\"")
            , m_InteractionValidate(m_Undo, *this, playback_cmd::kind::interaction_validate, "InteractionValidate", "Smart Primitive gate: the approach on preview, placed at its start, against the selected clip across the join: alignment, continuity, the feet, clearance through the prop. Usage: InteractionValidate -Prop Chair -From \"x z yaw\"")
            , m_InteractionAccept(m_Undo, *this, playback_cmd::kind::interaction_accept, "InteractionAccept", "Smart Primitive: publishes the approach on preview as an entry of the interaction (the selected clip) - only if it passes the gate now; one undo step. Usage: InteractionAccept [-Interaction Sit] -Prop Chair -From \"x z yaw\"")
            , m_InteractionList(m_Undo, *this, playback_cmd::kind::interaction_list, "InteractionList", "Smart Primitive: the interactions and their accepted entries (and which need revalidation)")
            , m_SpaceWeight(m_Undo, *this, playback_cmd::kind::space_weight, "SpaceWeight", "Motion space preview: the selected loop blended with its SpaceWith loop at a weight (the cycle, the root speed); nothing written. Usage: SpaceWeight -Weight 0.5 (-1: off)")
            , m_KimodoInfo    (m_Undo, *this, playback_cmd::kind::kimodo_info,     "KimodoInfo",     "Kimodo's state: running, previewing, the last result, the Retarget and folder. Usage: KimodoInfo")
            , m_LayerAdd      (m_Undo, *this, playback_cmd::kind::layer_add,       "LayerAdd",       "Adds a layer to the selected clip from another clip of this package (its mask is empty: it touches nothing yet). Usage: LayerAdd -Source key -Clip name [-Name text]")
            , m_LayerMask     (m_Undo, *this, playback_cmd::kind::layer_mask,      "LayerMask",      "Adds a bone (with its branch) to a layer's mask, or removes it when it is there; or uses a skeleton mask group. Usage: LayerMask -Layer n -Bone name [-Only 1] | LayerMask -Layer n -Shared name")
            , m_LayerParent   (m_Undo, *this, playback_cmd::kind::layer_parent,    "LayerParent",    "Puts a layer into a folder or group (or back to the top level with -1): one undo step. Usage: LayerParent -Layer n -Parent m|-1")
            , m_LayersInfo    (m_Undo, *this, playback_cmd::kind::layers_info,     "LayersInfo",     "The selected clip's layers, the live composition's isolation report and its parity with the compiled clip. Usage: LayersInfo")
            , m_PoseKey       (m_Undo, *this, playback_cmd::kind::pose_key,        "PoseKey",        "Sets a key on a Pose layer: the bone's pose at a time = the layers below turned by -Turn (absolute target), or the turn as an offset key. Usage: PoseKey -Layer n -Bone name -Time s [-Turn \"x y z\"] [-Offset 1] [-Move \"x y z\"]")
            , m_SuggestPose   (m_Undo, *this, playback_cmd::kind::suggest_pose,    "SuggestPose",    "Suggests a natural pose at a time with Kimodo for the handles moved and pinned: a CANDIDATE (nothing is written) and its report. Usage: SuggestPose -Time s [-Move \"LeftHand 0 0 15\"] [-Pin \"LeftFoot RightFoot\"] [-Seeds \"1 2\"] [-Prompt text]")
            , m_SuggestPoseAccept(m_Undo, *this, playback_cmd::kind::suggest_pose_accept, "SuggestPoseAccept", "Writes a Suggest Pose candidate as keys on a Pose layer (the bones it changes). Usage: SuggestPoseAccept -Layer n [-Candidate i]")
            , m_LayerTimeline    (m_Undo, *this, playback_cmd::kind::layer_timeline,      "LayerTimeline",     "The layer timeline: its rows (top layer first, the clip at the bottom), their items, the revision, the playhead, solo, the selection and the layout. Usage: LayerTimeline [-Time s] [-Solo \"row 0|1\"] [-Fold row] [-Unfold row] [-Frame \"a b\"]")
            , m_LayerTimelineEdit(m_Undo, *this, playback_cmd::kind::layer_timeline_edit, "LayerTimelineEdit", "Edits the selected clip's layers as the timeline does (ONE undo step): a plan's text or row ops. Usage: LayerTimelineEdit -Ops \"rev N; seg ...; key ...\" | \"mute r 1; lock r 0; move r above; delete r i\"")
            , m_PoseTool   (m_Undo, *this, playback_cmd::kind::pose_tool,   "PoseTool",   "The Pose tool (posing handles in the viewport): on/off, a bone selected for FK; reports the handles (screen positions), pins, the last drag and Suggest candidates. Usage: PoseTool [-On 1|0] [-Bone name]")
            , m_PoseDrag   (m_Undo, *this, playback_cmd::kind::pose_drag,   "PoseDrag",   "Drags a posing handle: full-body IK (feet in contact pinned, the pins held, the skeleton's limits) from the pose at that time; the result is keys on the top Pose layer (made when missing), one undo step. Usage: PoseDrag -Effector LeftHand -Move \"dx dy dz\" [-Pins auto|none|names] [-Only 1] [-Time s] [-Commit 0]")
            , m_PosePin    (m_Undo, *this, playback_cmd::kind::pose_pin,    "PosePin",    "Pins or unpins a posing handle, or a preset. Usage: PosePin -Handle LeftHand | -Preset Feet|Hands|Both|None|\"Auto 1|0\"")
            , m_PoseMirror (m_Undo, *this, playback_cmd::kind::pose_mirror, "PoseMirror", "The pose at a time mirrored left/right, as keys (one undo step). Usage: PoseMirror [-Time s]")
            , m_PoseCopy   (m_Undo, *this, playback_cmd::kind::pose_copy,   "PoseCopy",   "Copies the pose at a time (editor clipboard). Usage: PoseCopy [-Time s]")
            , m_PosePaste  (m_Undo, *this, playback_cmd::kind::pose_paste,  "PosePaste",  "Pastes the copied pose at a time, as keys (one undo step). Usage: PosePaste [-Time s]")
            , m_PoseSuggest(m_Undo, *this, playback_cmd::kind::pose_suggest,"PoseSuggest","Suggest Pose for the current handles (the pins and the last dragged handle held) at the playhead: candidates; -Show previews one; -Accept writes it (one step, Refine Motion). Usage: PoseSuggest [-Seeds \"1 2 3\"] [-Prompt text] | -Show i | -Accept i")
            , m_KimodoLayerAdd       (m_Undo, *this, playback_cmd::kind::kimodo_layer_add,        "KimodoLayerAdd",       "Adds a Kimodo layer (a generated take as a layer: no take yet, it plays nothing until a candidate is accepted). Usage: KimodoLayerAdd -Prompt text [-Seconds 2] [-Start s] [-Seed 1] [-Name text]")
            , m_KimodoRegenerate     (m_Undo, *this, playback_cmd::kind::kimodo_regenerate,       "KimodoRegenerate",     "Generates the Kimodo layer's take from its request and the stack below (stated constraints): CANDIDATES (nothing written); several seeds = alternatives. Usage: KimodoRegenerate -Layer n [-Seeds \"1 2 3\"]")
            , m_KimodoAcceptCandidate(m_Undo, *this, playback_cmd::kind::kimodo_accept_candidate, "KimodoAcceptCandidate","Makes a candidate the layer's take (one undo step; the earlier take stays on disk), then saves and compiles. Usage: KimodoAcceptCandidate [-Candidate i]")
            , m_KimodoShow           (m_Undo, *this, playback_cmd::kind::kimodo_show,             "KimodoShow",           "Previews a Kimodo candidate at the playhead (-1: none). Usage: KimodoShow -Candidate i")
            , m_BakeToPose           (m_Undo, *this, playback_cmd::kind::bake_to_pose,            "BakeToPose",           "Turns a Kimodo layer into an editable Pose layer (keys of what the clip plays over its span); the Kimodo layer goes off, its take is kept; one undo step. Usage: BakeToPose -Layer n [-Every 1]")
            , m_KimodoTakesToLayers  (m_Undo, *this, playback_cmd::kind::kimodo_takes_to_layers,  "KimodoTakesToLayers",  "A Pose layer's stored takes (from the refine) as Kimodo layers with their requests, off (idempotent). Usage: KimodoTakesToLayers -Layer n")
            , m_PoseRotate           (m_Undo, *this, playback_cmd::kind::pose_rotate,             "PoseRotate",           "Turns one bone (what the rotate gizmo does) and writes its key on the top Pose layer, one undo step. Usage: PoseRotate -Bone name -Turn \"x y z\" [-Time s]")
            , m_NewClip              (m_Undo, *this, playback_cmd::kind::new_clip,                "NewClip",              "A new animation from nothing: the skeleton's rest pose (or the pose at the playhead) held for Seconds, with a Pose layer ready for keys; one undo step, then saved and compiled. Usage: NewClip -Name n [-Seconds 2] [-FPS 30] [-FromPose rest|playhead]")
            , m_IkKeyCmd             (m_Undo, *this, playback_cmd::kind::ik_key,                  "IkKey",                "An IK key on the top Pose layer: an effector's target (the handle: palm, sole) at a time, pinned or not; the body is solved on every frame between keys. One undo step. Usage: IkKey -Effector LeftHand [-Time s] [-Pos \"x y z\"] [-Pin 1|0] [-Rot 1] [-Delete 1]")
            , m_KeySelected          (m_Undo, *this, playback_cmd::kind::key_selected,            "KeySelected",          "K: keys the selected bone (or the last dragged handle as an IK key, or the pending pose when auto-key is off) at the playhead; -All 1 (Shift+K): every bone the layer owns. One undo step. Usage: KeySelected [-All 1] [-Time s]")
            , m_AutoKey              (m_Undo, *this, playback_cmd::kind::auto_key,                "AutoKey",              "Auto-key on (edits write keys) or off (an edit is a pending pose, shown, that K keys). Usage: AutoKey -On 1|0")
            , m_ClipEvent            (m_Undo, *this, playback_cmd::kind::clip_event,              "ClipEvent",            "The selected clip's events (T5: markers, footsteps, contacts, sync points; one undo step each). Usage: ClipEvent (list) | -Add name [-Kind k] [-Time s] [-End s] [-Bone b] | -Id id [-Time s] [-End s] [-Kind k] [-Name n] [-Bone b] | -Delete id")
            , m_MotionPathsCmd       (m_Undo, *this, playback_cmd::kind::motion_paths,            "MotionPaths",          "C88 motion sculpting: shows each effector's path (hands, feet, hips, head) over a window around the playhead - a tick per frame, colour by speed (blue slow, red fast), the playhead's point larger - and onion ghosts of the whole body before and after. Reports each path's length and top speed in the window. Usage: MotionPaths [-On 1|0] [-Window seconds] [-Onion n] [-Step frames]")
            , m_PoseSettleCmd        (m_Undo, *this, playback_cmd::kind::pose_settle,             "PoseSettle",           "Settle: the body sinks under its weight (the hips and the free hands and head pulled down a step at a time, the pins held, the body solid) until it rests on the floor and its pins; then keys on the top Pose layer, one undo step. The G key over the view does the same. Usage: PoseSettle [-Time s] [-Steps n] [-Commit 0]")
            , m_PreviewOverlayCmd    (m_Undo, *this, playback_cmd::kind::preview_overlay,         "PreviewOverlay",       "Previews a runtime overlay slot over the selected clip, mixed as the Animation component's Overlay does (the clip over the pose from a bone, or added). Usage: PreviewOverlay -Clip name [-From bone] [-Additive 1] [-Weight 0..1]; -Clip \"\" turns it off")
            , m_RenderVideoCmd       (m_Undo, *this, playback_cmd::kind::render_video,            "RenderVideo",          "The selected clip as a video, as the preview shows it (skin, props, camera): one frame per editor frame, then ffmpeg encodes Cache\\Temp\\AnimVideo\\<clip>.mp4 (the frames stay in Cache\\Temp\\AnimVideo\\<clip>). Usage: RenderVideo [-Fps 30] [-Seconds s] [-Cancel 1]")
            , m_BallFlight           (m_Undo, *this, playback_cmd::kind::ball_flight,             "BallFlight",           "A kick's check: the ball (a preview prop) leaves with the kicking handle's speed at the contact (x1.1: a typical instep kick's transfer), its flight drawn for 2 s or to the ground (no air drag); reports speed, launch angle, height, distance. Usage: BallFlight [-Effector RightFoot] [-Time s] [-Prop Ball] [-Off 1]")
            , m_DetectFootsteps      (m_Undo, *this, playback_cmd::kind::detect_footsteps,        "DetectFootsteps",      "Finds each foot's support contacts in the clip as composed: a Footstep where it lands and a Contact bar over the support (replaces only what it detected before; one undo step). Usage: DetectFootsteps")
            , m_KimodoTakeCheck      (m_Undo, *this, playback_cmd::kind::kimodo_take_check,       "KimodoTakeCheck",      "The compiled take of the last accepted Kimodo candidate against the candidate itself (every frame, every bone). Usage: KimodoTakeCheck")
            , m_CameraCmds(m_Undo, m_Viewport.m_Scene.Camera())
        {
            // Reading the descriptor also cross-checks the skeleton's compiled bone list: not having it yet does not make the clips unusable
            m_Document.m_TolerateReadError = [](const xresource_pipeline::descriptor::base& D) { return !static_cast<const desc&>(D).m_SkeletonRef.empty(); };
            m_Document.Load();
            BindDescriptorInspector();
            xresource_editor::WireResourcePickerCallbacks(m_DescriptorInspector.m_Inspector);
            MergeDetails();

            AddPanel("Map",                  dock::right,  [this] { RenderClipMap(); });
            AddPanel("Clips",                dock::right,  [this] { RenderClips(); });
            AddPanel("Kimodo",               dock::right,  [this] { RenderKimodo(); });
            AddPanel("Layers",               dock::right,  [this] { RenderLayers(); });
            if (pDevice) m_CameraToolbar.Init(m_Document.m_Guid.m_Instance.m_Value, 390.0f, 230.0f);     // (with Skin, Follow and Video)
            AddPanel("AnimPackage Viewport", dock::center, [this] { RenderViewport(); }, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            AddPanel("Timeline",             dock::bottom_wide, [this] { RenderPlayback(); });       // under the viewport and the side columns
            m_TLView.m_HeaderWidth = 380;                                                               // name + weight + mode + mask + eye/solo/lock
            AddPanel("Description",          dock::left,   [this] { m_DescriptorInspector.Show(); });

            m_Viewport.m_pOpen = &m_bOpen;
            m_bReady = pDevice && m_Viewport.Init(*pDevice);
            m_pDevice = pDevice;
            Reload();
        }

        ~session() noexcept override
        {
            xresource::g_Mgr.ReleaseRef(m_Ref);
            xresource::g_Mgr.ReleaseRef(m_SkeletonRef);
            xresource::g_Mgr.ReleaseRef(m_K.m_SkeletonRef);
            xresource::g_Mgr.ReleaseRef(m_SkinRef);
            xresource::g_Mgr.ReleaseRef(m_SkinSkelRef);
            xresource::g_Mgr.ReleaseRef(m_PoseRagdollRef); for (auto& R : m_PoseSkinTries) xresource::g_Mgr.ReleaseRef(R); m_PoseSkinTries.clear(); for (auto& R : m_PoseSkelTries) xresource::g_Mgr.ReleaseRef(R); m_PoseSkelTries.clear();
            m_SkinUnder.Release();
            m_Viewport.Release();
        }

        bool m_bReady = false;

        desc* Desc() noexcept { return m_Document.isLoaded() ? static_cast<desc*>(m_Document.m_pDescriptor.get()) : nullptr; }

        //----------------------------------------------------------------------------------------
        // Loading
        //----------------------------------------------------------------------------------------

        // The descriptor keeps only what was changed about each clip; the compiler's list of what the files hold fills in the rest, so the table shows
        // every clip at once. In memory only: saving is what writes it.
        void MergeDetails() noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return;
            m_Details = {};
            xtextfile::stream File;
            if (auto Err = File.Open(true, m_Document.m_LogPath + L"\\Details.txt", {}); Err) return;
            xproperty::settings::context Context;
            if (auto Err = xproperty::sprop::serializer::Stream(File, m_Details, Context); Err) { m_Details = {}; return; }

            const auto Before = m_Document.Snapshot();
            pDesc->MergeWithDetails(m_Details);
            if (m_Document.Snapshot() != Before) m_Document.m_bDirty = true;
        }

        void OnDescriptorReplaced() noexcept override { Reload(); }
        void OnCompileStarted()     noexcept override { LetGo(); if (!m_NewSources.empty() && m_bAddFailed) { m_bAddFailed = false; m_AddNote = "reading the new clips' motion"; } }
        void OnCompileFailed()      noexcept override      // the clips just added wait on: when what is wrong is put right, the next compile lets them be read
        {
            if (m_NewSources.empty()) return;
            const auto Why = [&] { xcontainer::lock::scope Lock(*m_CompilationLog); for (auto& P : xresource_editor::compilation::ParseOutput(m_CompilationLog->get().m_Log).m_Problems) if (P.m_Level == xresource_editor::compilation::message_level::error) return P.m_Text; return std::string("the log says why"); }();
            m_AddNote = "added, but not converted: " + Why; m_bAddFailed = true;
        }
        void OnCompiled()           noexcept override
        {
            // the skeleton may have changed since the descriptor was read (its mask groups: shared masks, contract v3): the live preview
            // must read what the compile read
            if (auto* pDesc = Desc()) { xskeleton_desc::bone_manifest Keep = pDesc->m_ResolvedSkeletonBones; pDesc->m_ResolvedSkeletonBones = {}; if (pDesc->LoadSkeletonManifest(m_Document.m_DescriptorPath)) pDesc->m_ResolvedSkeletonBones = std::move(Keep); }
            MergeDetails(); Reload(); SettleNewClips();
        }

        std::uint64_t m_FramedSkeleton = ~0ull;      // the skeleton the camera was last framed for
        void LetGo() noexcept
        {
            m_ClipMap.Clear();
            xresource::g_Mgr.ReleaseRef(m_Ref);
            xresource::g_Mgr.ReleaseRef(m_SkeletonRef);
            m_Ref.clear();
            m_SkeletonRef.clear();
            m_bShowable = false;
            m_iSelectedClip = -1;
            m_bPlaying = false;
        }

        // The compiled package, the skeleton it plays on, the rest pose that frames the view
        void Reload() noexcept
        {
            LetGo();
            m_ErrorMessage.clear();
            {   // the layers' sources, as the last compile saw them (the live composition reads them)
                int nBones = 0;
                if (!xanim_package_layers::ReadSourcesCache(m_Document.m_LogPath + L"\\LayerSources.bin", m_LayerSources, nBones)) m_LayerSources.clear();
                m_LayerSig.clear();
            }
            auto* pDesc = Desc();
            if (!pDesc) { m_ErrorMessage = "The descriptor could not be read."; return; }
            if (pDesc->m_SkeletonRef.empty()) { m_ErrorMessage = "Drop a folder of clips on the Map: the package takes their skeleton."; return; }

            m_Ref.m_Instance = m_Document.m_Guid.m_Instance;
            auto* pPackage = std::filesystem::exists(m_Document.m_ResourcePath) ? xresource::g_Mgr.getResource(m_Ref) : nullptr;
            if (!pPackage) { m_Ref.clear(); m_ErrorMessage = "Not compiled yet: compile the package to preview it."; return; }

            m_SkeletonRef.m_Instance = pDesc->m_SkeletonRef.m_Instance;
            auto* pSkeleton = xresource::g_Mgr.getResource(m_SkeletonRef);
            if (!pSkeleton) { m_SkeletonRef.clear(); m_ErrorMessage = "The referenced skeleton could not be loaded."; return; }

            if (pPackage->m_nBones != pSkeleton->getBones().size())
            {
                m_ErrorMessage = std::format("The package and the skeleton disagree on the bones ({} vs {}): was the skeleton recompiled after this package?", pPackage->m_nBones, pSkeleton->getBones().size());
                return;
            }

            xgpu::tools::editors::ComputeRestBoneWorlds(*pSkeleton, m_RestWorlds);
            xmath::fvec3 Center(0.0f, 0.0f, 0.0f);
            for (auto& M : m_RestWorlds) Center += M.ExtractPosition();
            if (!m_RestWorlds.empty()) Center /= float(m_RestWorlds.size());
            float Radius = 0.5f;
            for (auto& M : m_RestWorlds) Radius = std::max(Radius, (M.ExtractPosition() - Center).Length());
            // the camera is framed for a skeleton the first time it is shown, never because the package was saved or compiled: the person's view stays where they put it
            if (m_FramedSkeleton != pDesc->m_SkeletonRef.m_Instance.m_Value)
            {
                m_FramedSkeleton = pDesc->m_SkeletonRef.m_Instance.m_Value;
                m_Viewport.m_Scene.m_Center  = Center;
                m_Viewport.m_Scene.m_Radius  = Radius;
                m_Viewport.m_Scene.m_bReframe = true;
            }

            m_bShowable = true;
            if (m_iSelectedSource >= 0) SelectDescriptorClip(m_iSelectedSource, m_iSelectedDescriptorClip);
        }

        //----------------------------------------------------------------------------------------
        // Layers (the layered edit mode, L1c): the selected clip's layer stack, edited through SetProperty / ListOp (undoable, console
        // parity), previewed live with the compiler's own composition (xanim_package_layers.h) on the compiler's source frames.
        //----------------------------------------------------------------------------------------

        xanim_package_desc::import_source* SelectedSource() noexcept
        {
            auto* pDesc = Desc();
            return (pDesc && m_iSelectedSource >= 0 && m_iSelectedSource < int(pDesc->m_ImportSources.size())) ? &pDesc->m_ImportSources[m_iSelectedSource] : nullptr;
        }
        xanim_package_desc::clip* SelectedOv() noexcept
        {
            auto* pS = SelectedSource();
            return (pS && m_iSelectedDescriptorClip >= 0 && m_iSelectedDescriptorClip < int(pS->m_Clips.size())) ? &pS->m_Clips[m_iSelectedDescriptorClip] : nullptr;
        }
        std::string LayersPath() const { return std::format("AnimPackage/ImportSources[G:{}]/Clips[G:{}]/Layers", m_iSelectedSource, m_iSelectedDescriptorClip); }
        std::string LayerPath(int iLayer, const char* pField) const { return std::format("{}[G:{}]/{}", LayersPath(), iLayer, pField); }
        void SetLayer(int iLayer, const char* pField, const std::string& Value, const std::string& Before) noexcept
        {
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(LayerPath(iLayer, pField)), xeditor::Quote(Value), xeditor::Quote(Before)));
        }
        static std::string F(double v) { return std::format("{}", v); }

        const xanim_package_layers::source_frames* FindLayerSource(const std::wstring& Key, const std::string& Clip) const
        {
            for (const auto& S : m_LayerSources) if (S.m_Key == Key && S.m_Clip == Clip) return &S;
            return nullptr;
        }

        // Everything the composition depends on, as text: a change recomposes (cheap: a few layers)
        static std::string LayerSignature(const xanim_package_desc::clip& C)
        {
            std::string S;
            for (const auto& L : C.m_Layers)
            {
                S += std::format("{}|{}|{}|{}|{}|r{}|", int(L.m_Space), int(L.m_Kind), L.m_Id, L.m_Parent, L.m_SharedMask, L.m_Row);
                for (const auto& K : L.m_Keys) S += std::format("p{},{},{},{},{},{},{},{},{},{},{},{},{};", K.m_Tick, K.m_Bone, K.m_X, K.m_Y, K.m_Z, K.m_W, K.m_bOffset, K.m_bStep, K.m_bPosition, K.m_PX, K.m_PY, K.m_PZ, K.m_bLinear);
                S += std::format("s{},{},{}|", L.m_bSmooth, L.m_Falloff, L.m_bBoneLimits);
                for (const auto& K : L.m_IkKeys) S += std::format("i{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{};", K.m_Tick, K.m_Effector, K.m_PX, K.m_PY, K.m_PZ, K.m_bRotation, K.m_X, K.m_Y, K.m_Z, K.m_W, K.m_bPinned, K.m_bStep, K.m_bLinear, K.m_AX, K.m_AY, K.m_AZ);
                S += std::format("{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|", L.m_bEnabled, int(L.m_Mode), int(L.m_Reference), L.m_ReferenceTick, xstrtool::To(L.m_SourceKey), L.m_SourceClip
                    , L.m_Start, L.m_End, L.m_TrimIn, L.m_TrimOut, L.m_Rate, L.m_bReverse, L.m_Weight, L.m_bRotation, L.m_bPosition, int(L.m_Root), L.m_Name);
                for (const auto& K : L.m_WeightKeys) S += std::format("k{},{},{};", K.m_Tick, K.m_Value, K.m_bStep);
                for (const auto& E : L.m_Mask) S += std::format("m{},{},{},{};", E.m_Bone, E.m_Value, E.m_bInherit, E.m_BlendDepth);
            }
            return S;
        }

        //----------------------------------------------------------------------------------------
        // The layer timeline (T2, xLION_Docs editor_timeline_framework_design): the selected clip's layer stack as rows of the editor timeline
        // (source/Tools/Editor/xeditor_timeline.h): the top layer on top, the base clip at the bottom - the mix order, as Photoshop shows it.
        // A view over the descriptor: every edit is a command (LayerTimelineEdit: a plan's text or row ops) and ONE undo step; scrubbing,
        // folding, solo and selection never touch the descriptor.
        //----------------------------------------------------------------------------------------
        static constexpr std::uint64_t tl_base_row_v = 0xB000000000000001ull;
        static constexpr std::uint64_t tl_events_row_v = 0xB000000000000002ull;      // the clip's events (T5): markers, footsteps, contact bars
        enum tl_type : std::uint64_t { tl_base = 1, tl_clip = 2, tl_pose = 3, tl_bone = 4, tl_folder = 5, tl_group = 6, tl_weight = 7, tl_ik = 8, tl_events = 9 };     // tl_ik: an effector's IK keys (keyframe batch)     // tl_weight: a layer's weight curve lane

        // contract v3: a layer's effective parent (its folder or group in this clip; 0 = the top level). A parent that names nothing, or
        // loops, is the top level - the same rule as the composition (xanim_package_layers::Compose)
        static std::uint64_t TLParentOf(const xanim_package_desc::clip& C, int i) noexcept
        {
            using kind = xanim_package_desc::layer_kind;
            auto Container = [&](std::uint64_t Id) -> const xanim_package_desc::clip_layer* { if (!Id) return nullptr; for (const auto& L : C.m_Layers) if (L.m_Id == Id && (L.m_Kind == kind::FOLDER || L.m_Kind == kind::GROUP)) return &L; return nullptr; };
            const auto* pP = Container(C.m_Layers[i].m_Parent);
            int Steps = 0;
            for (const auto* pA = pP; pA; pA = Container(pA->m_Parent)) if (++Steps > int(C.m_Layers.size()) || pA == &C.m_Layers[i]) return 0;
            return pP ? pP->m_Id : 0;
        }
        // Id is Of or inside it (any depth)
        static bool TLIsWithin(const xanim_package_desc::clip& C, std::uint64_t Id, std::uint64_t Of) noexcept
        {
            for (int Steps = 0; Id && Steps <= int(C.m_Layers.size()); ++Steps)
            {
                if (Id == Of) return true;
                int i = -1; for (int j = 0; j < int(C.m_Layers.size()); ++j) if (C.m_Layers[j].m_Id == Id) { i = j; break; }
                if (i < 0) return false;
                Id = TLParentOf(C, i);
            }
            return false;
        }
        struct tl_row { int m_iLayer = -1; std::string m_Bone; bool m_bMerged = false; bool m_bWeight = false; bool m_bIk = false; };    // m_bIk: m_Bone is the effector of an IK row    // merged: Clip/Kimodo layers sharing a Row (T4b); m_iLayer = the top one, the items name their layer
        static std::uint64_t TLMergedRow(std::uint64_t Parent, std::uint64_t Row) noexcept { return ((Row * 0x9E3779B97F4A7C15ull) ^ Parent) & 0x3FFFFFFFFFFFFFFFull | 0x8000000000000000ull; }
        // the layers of a timeline row: one, or every member of a merged row
        std::vector<int> TLMembers(std::uint64_t RowId) noexcept
        {
            std::vector<int> M; auto* pOv = SelectedOv(); const auto It = m_TLRows.find(RowId);
            if (!pOv || It == m_TLRows.end()) return M;
            if (!It->second.m_bMerged) { M.push_back(It->second.m_iLayer); return M; }
            const auto& H = pOv->m_Layers[It->second.m_iLayer];
            for (int i = 0; i < int(pOv->m_Layers.size()); ++i)
                if (pOv->m_Layers[i].m_Row == H.m_Row && TLParentOf(*pOv, i) == TLParentOf(*pOv, It->second.m_iLayer)
                    && (pOv->m_Layers[i].m_Kind == xanim_package_desc::layer_kind::CLIP || pOv->m_Layers[i].m_Kind == xanim_package_desc::layer_kind::KIMODO)) M.push_back(i);
            return M;
        }
        std::unordered_map<std::uint64_t, tl_row>       m_TLRows;               // rebuilt with the rows: row id -> layer (and bone)
        std::set<std::uint64_t>                         m_TLSeen;               // pose rows seen (a new one starts folded)
        xeditor::timeline::state                        m_TLView;
        xeditor::timeline::transport                    m_TLTransport;          // m_Solo: layer row ids auditioned (editor only, never in the build)
        static constexpr xeditor::timeline::tick tl_tps_v = 6000;               // the layers' ticks

        static std::uint64_t TLLayerRow(const xanim_package_desc::clip_layer& L, int i) noexcept { return L.m_Id ? L.m_Id : 0xA000000000000000ull + std::uint64_t(i); }
        static std::uint64_t TLBoneRow(std::uint64_t Layer, const std::string& Bone) noexcept { return ((std::hash<std::string>{}(Bone) ^ (Layer * 0x9E3779B97F4A7C15ull)) & 0x3FFFFFFFFFFFFFFFull) | 0x4000000000000000ull; }

        // the selected clip's source length in ticks (its composition span), else the compiled clip's
        xeditor::timeline::tick TLClipTicks() noexcept
        {
            auto* pOv = SelectedOv(); auto* pS = SelectedSource();
            if (pOv && pS) if (const auto* pB = FindLayerSource(pS->key(), pOv->m_OriginalName); pB && pB->m_FPS > 0) return xeditor::timeline::tick(std::llround(double(std::max(1, pB->m_nFrames - 1)) / pB->m_FPS * tl_tps_v));
            if (auto* pC = SelectedClip()) return xeditor::timeline::tick(std::llround(double(ClipLength(*pC)) * tl_tps_v));
            return 4 * tl_tps_v;
        }
        // names the content the plans are made against (an undo restores the old number)
        std::uint64_t TLRevision() noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) return 0;
            std::string S = std::format("{}:{}:{}", m_iSelectedSource, m_iSelectedDescriptorClip, LayerSignature(*pOv));
            for (const auto& L : pOv->m_Layers) S += L.m_bLock ? 'L' : 'u';
            for (const auto& E : pOv->m_Events) S += std::format("|{}:{}:{}", E.m_Id, E.m_Tick, E.m_EndTick);
            return std::hash<std::string>{}(S) | 1;
        }

        void TLRowsOf(std::vector<xeditor::timeline::row_desc>& Out) noexcept
        {
            m_TLRows.clear();
            auto* pOv = SelectedOv();
            if (!pOv) return;
            // the tree (contract v3): top first in mix order; a folder's or group's children indented under it, top first too
            using kind = xanim_package_desc::layer_kind;
            std::set<std::uint64_t> MergedDone;
            std::function<void(std::uint64_t, int, bool, bool)> Emit = [&](std::uint64_t Parent, int Depth, bool bMuteUp, bool bLockUp)
            {
                for (int i = int(pOv->m_Layers.size()) - 1; i >= 0; --i)
                {
                    const auto& L = pOv->m_Layers[i];
                    if (TLParentOf(*pOv, i) != Parent) continue;
                    const bool bPose = L.m_Kind == kind::POSE, bFolder = L.m_Kind == kind::FOLDER, bGroup = L.m_Kind == kind::GROUP;
                    const bool bMerged = L.m_Row && (L.m_Kind == kind::CLIP || L.m_Kind == kind::KIMODO);
                    if (bMerged && !MergedDone.insert(TLMergedRow(Parent, L.m_Row)).second) continue;     // its row is drawn already (by its top member)
                    xeditor::timeline::row_desc R;
                    R.m_Id = bMerged ? TLMergedRow(Parent, L.m_Row) : TLLayerRow(L, i); R.m_Type = bPose ? tl_pose : bFolder ? tl_folder : bGroup ? tl_group : tl_clip;
                    R.m_Depth = Depth;
                    R.m_Name = L.m_Name.empty() ? "(unnamed)" : L.m_Name;     // weight, mode and mask are the row's header widgets
                    R.m_bMute = !L.m_bEnabled || bMuteUp; R.m_bLock = L.m_bLock || bLockUp;
                    R.m_Color = bPose ? IM_COL32(210, 150, 70, 255) : bFolder ? IM_COL32(150, 150, 110, 255) : bGroup ? IM_COL32(140, 110, 190, 255) : L.m_Kind == kind::KIMODO ? IM_COL32(70, 170, 160, 255) : IM_COL32(86, 132, 210, 255);
                    std::vector<std::string> Bones;
                    if (bPose) { for (const auto& K : L.m_Keys) if (std::find(Bones.begin(), Bones.end(), K.m_Bone) == Bones.end()) Bones.push_back(K.m_Bone); std::sort(Bones.begin(), Bones.end()); }
                    std::vector<std::string> Effs;
                    if (bPose) { for (const auto& K : L.m_IkKeys) if (std::find(Effs.begin(), Effs.end(), K.m_Effector) == Effs.end()) Effs.push_back(K.m_Effector); std::sort(Effs.begin(), Effs.end()); }
                    const bool bContainer = bFolder || bGroup;
                    bool bKids = !Bones.empty() || !Effs.empty();
                    if (bContainer) for (int j = 0; j < int(pOv->m_Layers.size()) && !bKids; ++j) bKids = j != i && TLParentOf(*pOv, j) == L.m_Id && L.m_Id;
                    R.m_bHasChildren = bKids;
                    const bool bLane = !bContainer && !bMerged;          // a layer's weight curve lane (its first child row)
                    if (bLane) { R.m_bHasChildren = true; if (m_TLSeen.insert(R.m_Id).second) m_TLView.m_Folded.insert(R.m_Id); }     // folded at first: the summary row
                    if (bMerged) R.m_Name = std::format("{} (row)", R.m_Name);
                    Out.push_back(R); m_TLRows[R.m_Id] = { i, {}, bMerged };
                    if (bContainer) { if (L.m_Id) Emit(L.m_Id, Depth + 1, R.m_bMute, R.m_bLock); continue; }
                    if (bLane)
                    {
                        xeditor::timeline::row_desc Wl; Wl.m_Id = TLBoneRow(R.m_Id, "#weight"); Wl.m_Type = tl_weight; Wl.m_Depth = Depth + 1; Wl.m_Name = "Weight";
                        Wl.m_bMute = R.m_bMute; Wl.m_bLock = R.m_bLock; Wl.m_Color = IM_COL32(120, 200, 150, 255); Wl.m_bToggles = false;
                        Out.push_back(Wl); m_TLRows[Wl.m_Id] = { i, "#weight", false, true };
                    }
                    for (const auto& B : Bones)
                    {
                        xeditor::timeline::row_desc C; C.m_Id = TLBoneRow(R.m_Id, B); C.m_Type = tl_bone; C.m_Depth = Depth + 1; C.m_Name = B;
                        C.m_bMute = R.m_bMute; C.m_bLock = R.m_bLock; C.m_Color = IM_COL32(190, 140, 80, 255); C.m_bToggles = false;    // its layer's
                        Out.push_back(C); m_TLRows[C.m_Id] = { i, B };
                    }
                    for (const auto& E : Effs)      // IK keys: one row per effector, its pinned spans drawn as bars
                    {
                        xeditor::timeline::row_desc C; C.m_Id = TLBoneRow(R.m_Id, "#ik:" + E); C.m_Type = tl_ik; C.m_Depth = Depth + 1; C.m_Name = "IK " + E;
                        C.m_bMute = R.m_bMute; C.m_bLock = R.m_bLock; C.m_Color = IM_COL32(110, 190, 230, 255); C.m_bToggles = false;
                        Out.push_back(C); m_TLRows[C.m_Id] = { i, E, false, false, true };
                    }
                }
            };
            Emit(0, 0, false, false);
            xeditor::timeline::row_desc Ev; Ev.m_Id = tl_events_row_v; Ev.m_Type = tl_events; Ev.m_Name = std::format("Events ({})", pOv->m_Events.size()); Ev.m_Color = IM_COL32(220, 200, 90, 255); Ev.m_bToggles = false;
            Out.push_back(Ev);
            xeditor::timeline::row_desc Base; Base.m_Id = tl_base_row_v; Base.m_Type = tl_base; Base.m_Name = std::format("Clip: {}", pOv->m_Name); Base.m_Color = IM_COL32(150, 150, 160, 255); Base.m_bToggles = false;
            Out.push_back(Base);
        }

        // ops: a timeline plan ("rev N; seg row item start end offset ease_in ease_out; key row item tick") or row ops separated by ';':
        // "mute row 0|1", "lock row 0|1", "move row above_row" (0: the bottom), "delete row item" (pose keys), "weight row 0..1",
        // "mode row 0|1" (0 override, 1 additive)
        std::string TLApply(const std::string& Ops) noexcept
        {
            namespace tl = xeditor::timeline;
            auto* pOv = SelectedOv();
            if (!pOv) return "select a clip first";
            std::vector<tl::row_desc> Rows; TLRowsOf(Rows);
            auto RowOf = [&](std::uint64_t Id) -> const tl_row* { const auto It = m_TLRows.find(Id); return It == m_TLRows.end() ? nullptr : &It->second; };
            auto Set = [&](int iL, const std::string& Field, const std::string& V, const std::string& B) -> std::string
            { return V == B ? std::string{} : m_Undo.Execute(std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(LayerPath(iL, Field.c_str())), xeditor::Quote(V), xeditor::Quote(B))); };
            if (Ops.rfind("rev", 0) == 0)
            {
                std::uint64_t Rev = 0; std::vector<tl::text_op> P;
                if (!tl::FromText(Ops, Rev, P)) return std::format("bad plan '{}'", Ops);
                if (auto E = TLValidateOps(Rev, P); !E.empty()) return E;
                return AsOneStep("Timeline edit", [&]() -> std::string
                {
                    for (const auto& O : P)
                    {
                        if (O.m_Ref.m_Row == tl_events_row_v)
                        {
                            const int k = int(O.m_Ref.m_Item) - 1;
                            const auto E = SelectedOv()->m_Events[k];
                            const auto Pth = [&](const char* pF) { return std::format("{}[G:{}]/{}", EventsPath(), k, pF); };
                            auto SetE = [&](const char* pF, std::int64_t V, std::int64_t B) { return V == B ? std::string{} : m_Undo.Execute(std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(Pth(pF)), V, B)); };
                            if (auto Err = SetE("Tick", O.m_Seg.m_Start, E.m_Tick); !Err.empty()) return Err;
                            if (E.m_EndTick >= 0) if (auto Err = SetE("EndTick", O.m_Kind == 's' ? O.m_Seg.m_End : O.m_Seg.m_Start + (E.m_EndTick - E.m_Tick), E.m_EndTick); !Err.empty()) return Err;
                            continue;
                        }
                        const auto* pR = RowOf(O.m_Ref.m_Row);
                        const int iL = pR->m_bMerged ? int(O.m_Ref.m_Item) - 1 : pR->m_iLayer;     // a merged row's segment names its layer
                        const auto L = pOv->m_Layers[iL];                   // a copy: the writes below change the descriptor
                        if (O.m_Kind == 's')
                        {
                            const auto S = std::to_string(O.m_Seg.m_Start), E = std::to_string(O.m_Seg.m_End), Ti = std::to_string(O.m_Seg.m_Offset);
                            if (auto Err = Set(iL, "Start", S, std::to_string(L.m_Start)); !Err.empty()) return Err;
                            const bool bKeepOpen = L.m_End < 0 && O.m_Seg.m_End == TLClipTicks();      // "to the clip's end" stays that
                            if (!bKeepOpen) if (auto Err = Set(iL, "End", E, std::to_string(L.m_End)); !Err.empty()) return Err;
                            if (auto Err = Set(iL, "TrimIn", Ti, std::to_string(L.m_TrimIn)); !Err.empty()) return Err;
                            if (L.m_TrimOut >= 0)
                                if (auto Err = Set(iL, "TrimOut", std::to_string(O.m_Seg.m_Offset + (O.m_Seg.m_End - O.m_Seg.m_Start)), std::to_string(L.m_TrimOut)); !Err.empty()) return Err;
                        }
                        else if (pR->m_bIk)               // an IK key: its time (its target is kept)
                        {
                            const int k = int(O.m_Ref.m_Item) - 1;
                            if (auto Err = Set(iL, std::format("IkKeys[G:{}]/Tick", k).c_str(), std::to_string(O.m_Seg.m_Start), std::to_string(L.m_IkKeys[k].m_Tick)); !Err.empty()) return Err;
                        }
                        else if (pR->m_bWeight)           // a weight key: its time and its value (0..1)
                        {
                            const int k = int(O.m_Ref.m_Item) - 1;
                            if (auto Err = Set(iL, std::format("WeightKeys[G:{}]/Tick", k).c_str(), std::to_string(O.m_Seg.m_Start), std::to_string(L.m_WeightKeys[k].m_Tick)); !Err.empty()) return Err;
                            if (O.m_Value == O.m_Value)
                                if (auto Err = Set(iL, std::format("WeightKeys[G:{}]/Value", k).c_str(), std::format("{}", std::clamp(O.m_Value, 0.0f, 1.0f)), std::format("{}", L.m_WeightKeys[k].m_Value)); !Err.empty()) return Err;
                        }
                        else
                        {
                            const int k = int(O.m_Ref.m_Item) - 1;
                            if (auto Err = Set(iL, std::format("Keys[G:{}]/Tick", k).c_str(), std::to_string(O.m_Seg.m_Start), std::to_string(L.m_Keys[k].m_Tick)); !Err.empty()) return Err;
                        }
                    }
                    return {};
                });
            }
            // row ops
            std::vector<std::string> Parts; { std::size_t a = 0; while (a <= Ops.size()) { auto b = Ops.find(';', a); if (b == std::string::npos) b = Ops.size(); Parts.push_back(Ops.substr(a, b - a)); a = b + 1; } }
            std::map<int, std::vector<int>> Deletes, WDeletes, IDeletes;  // layer -> key indices (pose keys, weight keys, IK keys)
            std::vector<int> EDeletes;                                    // events
            std::vector<std::function<std::string()>> Steps;
            for (const auto& Part : Parts)
            {
                char W[16] = {}, A[40] = {}; unsigned long long R = 0;
                const int n = xanimation::Scan(Part.c_str(), " %15s %llu %39s", W, &R, A);
                const unsigned long long X = std::strtoull(A, nullptr, 10);    // a flag, or a row id (64 bits: not through a double)
                const double             F = std::strtod(A, nullptr);         // a weight
                if (n <= 0) continue;
                const std::string_view Op(W);
                if (Op == "edelete")            // "edelete row item": an event (the events row)
                {
                    if (R < 1 || R > pOv->m_Events.size()) return std::format("no event {}", R);
                    EDeletes.push_back(int(R) - 1);
                    continue;
                }
                const auto* pR = RowOf(R);
                if (!pR) return std::format("no layer row {}", R);
                const int iL = pR->m_iLayer;
                const auto& L = pOv->m_Layers[iL];
                const std::vector<int> Mem = pR->m_bMerged ? TLMembers(R) : std::vector<int>{ iL };     // a merged row's header acts on all its segments
                if (Op == "mute" && n == 3) { for (int m : Mem) Steps.push_back([=, this] { return Set(m, "Enabled", X ? "false" : "true", SelectedOv()->m_Layers[m].m_bEnabled ? "true" : "false"); }); }
                else if (Op == "lock" && n == 3) { for (int m : Mem) Steps.push_back([=, this] { return Set(m, "Lock", X ? "true" : "false", SelectedOv()->m_Layers[m].m_bLock ? "true" : "false"); }); }
                else if (Op == "weight" && n == 3)
                {
                    if (F < 0 || F > 1) return "a weight is 0..1";
                    for (int m : Mem)
                    {
                        const auto& Lm = pOv->m_Layers[m];
                        if (Lm.m_bLock) return std::format("layer '{}' is locked", Lm.m_Name);
                        if (!Lm.m_WeightKeys.empty()) return std::format("layer '{}' has a weight curve: edit its keys", Lm.m_Name);
                        Steps.push_back([=, this] { return Set(m, "Weight", std::format("{}", float(F)), std::format("{}", SelectedOv()->m_Layers[m].m_Weight)); });
                    }
                }
                else if (Op == "mode" && n == 3)
                {
                    for (int m : Mem)
                    {
                        if (pOv->m_Layers[m].m_bLock) return std::format("layer '{}' is locked", pOv->m_Layers[m].m_Name);
                        Steps.push_back([=, this] { return Set(m, "Mode", X ? "Additive" : "Override", SelectedOv()->m_Layers[m].m_Mode == xanim_package_desc::layer_mode::ADDITIVE ? "Additive" : "Override"); });
                    }
                }
                else if (Op == "join" && n == 3)        // "join row target_row": a Clip/Kimodo row becomes segments of the target's row (they crossfade where they overlap)
                {
                    const auto* pT = RowOf(X);
                    if (!pT || !pT->m_Bone.empty() || X == R) return std::format("no other clip row {}", X);
                    auto IsSeg = [&](int i) { const auto K = pOv->m_Layers[i].m_Kind; return K == xanim_package_desc::layer_kind::CLIP || K == xanim_package_desc::layer_kind::KIMODO; };
                    const auto TMem = pT->m_bMerged ? TLMembers(X) : std::vector<int>{ pT->m_iLayer };
                    for (int m : Mem)  if (!IsSeg(m)) return "only clip and Kimodo rows have segments";
                    for (int m : TMem) if (!IsSeg(m)) return "only clip and Kimodo rows have segments";
                    if (TLParentOf(*pOv, Mem[0]) != TLParentOf(*pOv, TMem[0])) return "the two rows are in different folders or groups (move one first)";
                    const auto& TL0 = pOv->m_Layers[TMem[0]];
                    const std::uint64_t RowId = TL0.m_Row ? TL0.m_Row : (TL0.m_Id ? TL0.m_Id : 0x5EED0000ull + std::uint64_t(TMem[0]));
                    auto After = pOv->m_Layers;
                    for (int m : TMem) After[m].m_Row = RowId;
                    for (int m : Mem)  After[m].m_Row = RowId;
                    if (auto E = xanim_package_desc::RowOverlapError(After, TLClipTicks()); !E.empty()) return E;
                    for (int m : TMem) if (pOv->m_Layers[m].m_Row != RowId) Steps.push_back([=, this] { return Set(m, "Row", std::to_string(RowId), std::to_string(SelectedOv()->m_Layers[m].m_Row)); });
                    for (int m : Mem)  Steps.push_back([=, this] { return Set(m, "Row", std::to_string(RowId), std::to_string(SelectedOv()->m_Layers[m].m_Row)); });
                }
                else if (Op == "split" && n == 3)       // "split row layer_index": that segment leaves the row (a row of its own)
                {
                    if (std::find(Mem.begin(), Mem.end(), int(X)) == Mem.end() || !pR->m_bMerged) return std::format("layer {} is not a segment of row {}", X, R);
                    const int m = int(X);
                    Steps.push_back([=, this] { return Set(m, "Row", "0", std::to_string(SelectedOv()->m_Layers[m].m_Row)); });
                }
                else if (Op == "joinfolder" && n >= 2)  // "joinfolder folder_row": the clip/Kimodo layers directly in that folder become ONE row (the old "several takes = a folder of Kimodo layers")
                {
                    const auto& FL = pOv->m_Layers[iL];
                    if (FL.m_Kind != xanim_package_desc::layer_kind::FOLDER || !FL.m_Id) return std::format("'{}' is not a folder", FL.m_Name);
                    auto After = pOv->m_Layers; std::vector<int> Kids;
                    for (int i = 0; i < int(After.size()); ++i)
                        if (TLParentOf(*pOv, i) == FL.m_Id && (After[i].m_Kind == xanim_package_desc::layer_kind::CLIP || After[i].m_Kind == xanim_package_desc::layer_kind::KIMODO)) { After[i].m_Row = FL.m_Id; Kids.push_back(i); }
                    if (Kids.size() < 2) return "the folder needs two clip or Kimodo layers";
                    if (auto E = xanim_package_desc::RowOverlapError(After, TLClipTicks()); !E.empty()) return E;
                    for (int m : Kids) if (pOv->m_Layers[m].m_Row != FL.m_Id) Steps.push_back([=, this] { return Set(m, "Row", std::to_string(FL.m_Id), std::to_string(SelectedOv()->m_Layers[m].m_Row)); });
                }
                else if (Op == "delete" && n == 3 && pR->m_bIk)
                {
                    if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                    if (X < 1 || X > L.m_IkKeys.size()) return std::format("no IK key {} on layer '{}'", X, L.m_Name);
                    IDeletes[iL].push_back(int(X) - 1);
                }
                else if (Op == "interp" && n >= 3)    // "interp row item smooth|linear|step": the interval from that key to the next (pose or IK key)
                {
                    if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                    char M[16] = {};
                    if (xanimation::Scan(Part.c_str(), " %*s %*llu %*llu %15s", M) != 1) return "interp row item smooth|linear|step";
                    const std::string Mode(M);
                    if (Mode != "smooth" && Mode != "linear" && Mode != "step") return "interp row item smooth|linear|step";
                    const bool bStep = Mode == "step", bLin = Mode == "linear";
                    const char* pList = pR->m_bIk ? "IkKeys" : "Keys";
                    const std::size_t nK = pR->m_bIk ? L.m_IkKeys.size() : L.m_Keys.size();
                    if (pR->m_bWeight || (pR->m_Bone.empty() && !pR->m_bIk) || X < 1 || X > nK) return std::format("no key {} on row {}", X, R);
                    const int k = int(X) - 1;
                    const bool bS0 = pR->m_bIk ? L.m_IkKeys[k].m_bStep : L.m_Keys[k].m_bStep, bL0 = pR->m_bIk ? L.m_IkKeys[k].m_bLinear : L.m_Keys[k].m_bLinear;
                    Steps.push_back([=, this] { return Set(iL, std::format("{}[G:{}]/Step", pList, k), bStep ? "true" : "false", bS0 ? "true" : "false"); });
                    Steps.push_back([=, this] { return Set(iL, std::format("{}[G:{}]/Linear", pList, k), bLin ? "true" : "false", bL0 ? "true" : "false"); });
                }
                else if (Op == "delete" && n == 3 && pR->m_bWeight)
                {
                    if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                    if (X < 1 || X > L.m_WeightKeys.size()) return std::format("no weight key {} on layer '{}'", X, L.m_Name);
                    WDeletes[iL].push_back(int(X) - 1);
                }
                else if (Op == "delete" && n == 3)
                {
                    if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                    if (X < 1 || X > L.m_Keys.size()) return std::format("no key {} on layer '{}'", X, L.m_Name);
                    Deletes[iL].push_back(int(X) - 1);
                }
                else if (Op == "addw" && pR->m_bWeight)        // "addw weight_row tick value": a weight key (0..1); one at that time already: refused
                {
                    long long Tk = 0; float Val = 0;
                    if (xanimation::Scan(Part.c_str(), " %*s %*llu %lld %f", &Tk, &Val) != 2 || Tk < 0 || !(Val >= 0 && Val <= 1)) return "addw row tick value(0..1)";
                    if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                    for (const auto& K : L.m_WeightKeys) if (K.m_Tick == Tk) return "a weight key is already at that time";
                    const int nW = int(L.m_WeightKeys.size());
                    Steps.push_back([=, this] { return Set(iL, "WeightKeys[]", std::to_string(nW + 1), std::to_string(nW)); });
                    Steps.push_back([=, this] { return Set(iL, std::format("WeightKeys[G:{}]/Tick", nW), std::to_string(Tk), "0"); });
                    Steps.push_back([=, this] { return Set(iL, std::format("WeightKeys[G:{}]/Value", nW), std::format("{}", Val), std::format("{}", SelectedOv()->m_Layers[iL].m_WeightKeys[nW].m_Value)); });
                }
                else if (Op == "wstep" && n == 3 && pR->m_bWeight)  // "wstep weight_row item": that key holds until the next (or blends again)
                {
                    if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                    if (X < 1 || X > L.m_WeightKeys.size()) return std::format("no weight key {} on layer '{}'", X, L.m_Name);
                    const int k = int(X) - 1; const bool bNow = L.m_WeightKeys[k].m_bStep;
                    Steps.push_back([=, this] { return Set(iL, std::format("WeightKeys[G:{}]/Step", k), bNow ? "false" : "true", bNow ? "true" : "false"); });
                }
                else if (Op == "move" && n == 3)
                {
                    // the row's layers (every segment of a merged row) leave the list and land together, in their order, right above row X
                    // (after its top layer in the mix order; the bottom / the clip row: first)
                    for (int m : Mem) if (pOv->m_Layers[m].m_bLock) return std::format("layer '{}' is locked", pOv->m_Layers[m].m_Name);
                    std::vector<int> M = Mem; std::sort(M.begin(), M.end());
                    const int N = int(pOv->m_Layers.size());
                    std::vector<int> Rest; for (int i = 0; i < N; ++i) if (!std::binary_search(M.begin(), M.end(), i)) Rest.push_back(i);
                    int p = 0;
                    if (X && X != tl_base_row_v)
                    {
                        const auto* pA = RowOf(X); if (!pA) return std::format("no row {}", X);
                        const auto XM = pA->m_bMerged ? TLMembers(X) : std::vector<int>{ pA->m_iLayer };
                        const int Top = *std::max_element(XM.begin(), XM.end());
                        if (std::binary_search(M.begin(), M.end(), Top)) return "no change";
                        p = int(std::find(Rest.begin(), Rest.end(), Top) - Rest.begin()) + 1;
                    }
                    std::vector<int> Final(Rest.begin(), Rest.begin() + p);
                    Final.insert(Final.end(), M.begin(), M.end()); Final.insert(Final.end(), Rest.begin() + p, Rest.end());
                    // contract v3: the row joins the folder or group of the row it lands above (the bottom / the clip row: the top level)
                    const std::uint64_t NewParent = (X && X != tl_base_row_v) ? TLParentOf(*pOv, RowOf(X)->m_iLayer) : 0;
                    for (int m : M) if (NewParent && pOv->m_Layers[m].m_Id && TLIsWithin(*pOv, NewParent, pOv->m_Layers[m].m_Id)) return std::format("'{}' cannot go inside itself", pOv->m_Layers[m].m_Name);
                    bool bSameOrder = true; for (int k = 0; k < N; ++k) bSameOrder = bSameOrder && Final[k] == k;
                    if (bSameOrder && NewParent == TLParentOf(*pOv, M[0])) return "no change";
                    // the moves, one by one on a simulated list (each ListOp Move takes the element out and puts it back at ToIndex)
                    std::vector<int> Sim(N); for (int k = 0; k < N; ++k) Sim[k] = k;
                    for (int k = 0; k < N; ++k)
                    {
                        const int j = int(std::find(Sim.begin(), Sim.end(), Final[k]) - Sim.begin());
                        if (j == k) continue;
                        Steps.push_back([=, this] { return m_Undo.Execute(std::format("ListOp -Path {} -Op Move -Index {} -ToIndex {}", xeditor::Quote(LayersPath()), j, k)); });
                        const int v = Sim[j]; Sim.erase(Sim.begin() + j); Sim.insert(Sim.begin() + k, v);
                    }
                    for (int m : M)
                        if (NewParent != TLParentOf(*pOv, m))
                        {
                            const int At = int(std::find(Final.begin(), Final.end(), m) - Final.begin());
                            const std::uint64_t Old = pOv->m_Layers[m].m_Parent;
                            Steps.push_back([=, this] { return Set(At, "Parent", std::to_string(NewParent), std::to_string(Old)); });
                        }
                }
                else if (Op == "into" && n == 3)        // "into row container_row": the row goes inside a folder or group (on top of its children)
                {
                    if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                    const auto* pC = RowOf(X);
                    if (!pC || !pC->m_Bone.empty()) return std::format("no folder or group row {}", X);
                    const auto& CL = pOv->m_Layers[pC->m_iLayer];
                    if (CL.m_Kind != xanim_package_desc::layer_kind::FOLDER && CL.m_Kind != xanim_package_desc::layer_kind::GROUP) return std::format("'{}' is not a folder or group", CL.m_Name);
                    if (!CL.m_Id || (L.m_Id && TLIsWithin(*pOv, CL.m_Id, L.m_Id))) return std::format("'{}' cannot go inside itself", L.m_Name);
                    if (TLParentOf(*pOv, iL) == CL.m_Id) return "no change";
                    // the list index is kept: children compose at their container's place, in list order among themselves
                    const std::uint64_t OldParent = L.m_Parent, NewParent = CL.m_Id;
                    Steps.push_back([=, this] { return Set(iL, "Parent", std::to_string(NewParent), std::to_string(OldParent)); });
                }
                else return std::format("unknown op '{}'", Part);
            }
            for (auto& [iL, Ks] : Deletes)
            {
                std::sort(Ks.rbegin(), Ks.rend()); Ks.erase(std::unique(Ks.begin(), Ks.end()), Ks.end());
                for (int k : Ks) Steps.push_back([=, this] { return m_Undo.Execute(std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(iL, "Keys")), k)); });
            }
            for (auto& [iL, Ks] : IDeletes)
            {
                std::sort(Ks.rbegin(), Ks.rend()); Ks.erase(std::unique(Ks.begin(), Ks.end()), Ks.end());
                for (int k : Ks) Steps.push_back([=, this] { return m_Undo.Execute(std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(iL, "IkKeys")), k)); });
            }
            for (auto& [iL, Ks] : WDeletes)
            {
                std::sort(Ks.rbegin(), Ks.rend()); Ks.erase(std::unique(Ks.begin(), Ks.end()), Ks.end());
                for (int k : Ks) Steps.push_back([=, this] { return m_Undo.Execute(std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(iL, "WeightKeys")), k)); });
            }
            std::sort(EDeletes.rbegin(), EDeletes.rend()); EDeletes.erase(std::unique(EDeletes.begin(), EDeletes.end()), EDeletes.end());
            for (int k : EDeletes) Steps.push_back([=, this] { return m_Undo.Execute(std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(EventsPath()), k)); });
            if (Steps.empty()) return "no change";
            return AsOneStep("Timeline edit", [&]() -> std::string { for (auto& S : Steps) if (auto E = S(); !E.empty()) return E; return {}; });
        }

        // the document's own rules for a plan (the core already checked capabilities, locks and key collisions)
        std::string TLValidateOps(std::uint64_t Rev, std::span<const xeditor::timeline::text_op> Ops) noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) return "no clip";
            if (Rev != TLRevision()) return "stale plan: the layers changed since it was made";
            for (const auto& O : Ops)
            {
                if (O.m_Ref.m_Row == tl_events_row_v)
                {
                    const int k = int(O.m_Ref.m_Item) - 1;
                    if (k < 0 || k >= int(pOv->m_Events.size())) return std::format("no event {}", O.m_Ref.m_Item);
                    if (O.m_Seg.m_Start < 0) return "an event cannot be before the clip";
                    if (O.m_Kind == 's' && O.m_Seg.m_End < O.m_Seg.m_Start) return "an interval needs a length";
                    continue;
                }
                const auto It = m_TLRows.find(O.m_Ref.m_Row);
                if (It == m_TLRows.end()) return std::format("row {} is not a layer (the clip row is read only)", O.m_Ref.m_Row);
                const int iLv = It->second.m_bMerged ? int(O.m_Ref.m_Item) - 1 : It->second.m_iLayer;
                if (iLv < 0 || iLv >= int(pOv->m_Layers.size())) return std::format("row {} has no segment {}", O.m_Ref.m_Row, O.m_Ref.m_Item);
                const auto& L = pOv->m_Layers[iLv];
                if (L.m_bLock) return std::format("layer '{}' is locked", L.m_Name);
                if (O.m_Kind == 's')
                {
                    if (L.m_Kind != xanim_package_desc::layer_kind::CLIP && L.m_Kind != xanim_package_desc::layer_kind::KIMODO) return "only clip and Kimodo layers have segments";
                    if (O.m_Seg.m_Start < 0) return "a layer cannot start before the clip";
                    if (O.m_Seg.m_End <= O.m_Seg.m_Start) return "a layer needs a length";
                    if (O.m_Seg.m_Offset < 0) return "the layer's source starts at 0";
                }
                else if (It->second.m_bIk)
                {
                    const int k = int(O.m_Ref.m_Item) - 1;
                    if (k < 0 || k >= int(L.m_IkKeys.size())) return std::format("no IK key {} on layer '{}'", O.m_Ref.m_Item, L.m_Name);
                    if (O.m_Seg.m_Start < 0) return "a key cannot be before the clip";
                    for (int j = 0; j < int(L.m_IkKeys.size()); ++j)
                        if (j != k && L.m_IkKeys[j].m_Effector == L.m_IkKeys[k].m_Effector && L.m_IkKeys[j].m_Tick == O.m_Seg.m_Start
                            && std::none_of(Ops.begin(), Ops.end(), [&](const xeditor::timeline::text_op& o) { return o.m_Ref.m_Row == O.m_Ref.m_Row && int(o.m_Ref.m_Item) - 1 == j; }))
                            return std::format("the IK key of {} would land on another at the same time", L.m_IkKeys[k].m_Effector);
                }
                else if (It->second.m_bWeight)
                {
                    const int k = int(O.m_Ref.m_Item) - 1;
                    if (k < 0 || k >= int(L.m_WeightKeys.size())) return std::format("no weight key {} on layer '{}'", O.m_Ref.m_Item, L.m_Name);
                    if (O.m_Seg.m_Start < 0) return "a key cannot be before the clip";
                    if (O.m_Value == O.m_Value && !(O.m_Value >= 0 && O.m_Value <= 1)) return "a weight is 0..1";
                    for (int j = 0; j < int(L.m_WeightKeys.size()); ++j)
                        if (j != k && L.m_WeightKeys[j].m_Tick == O.m_Seg.m_Start && std::none_of(Ops.begin(), Ops.end(), [&](const xeditor::timeline::text_op& o) { return o.m_Ref.m_Row == O.m_Ref.m_Row && int(o.m_Ref.m_Item) - 1 == j; }))
                            return "the weight key would land on another weight key at the same time";
                }
                else
                {
                    const int k = int(O.m_Ref.m_Item) - 1;
                    if (k < 0 || k >= int(L.m_Keys.size())) return std::format("no key {} on layer '{}'", O.m_Ref.m_Item, L.m_Name);
                    if (O.m_Seg.m_Start < 0) return "a key cannot be before the clip";
                    for (int j = 0; j < int(L.m_Keys.size()); ++j)
                        if (j != k && L.m_Keys[j].m_Bone == L.m_Keys[k].m_Bone && L.m_Keys[j].m_Tick == O.m_Seg.m_Start
                            && std::none_of(Ops.begin(), Ops.end(), [&](const xeditor::timeline::text_op& o) { return o.m_Ref.m_Row == O.m_Ref.m_Row && int(o.m_Ref.m_Item) - 1 == j; })
                            && std::none_of(Ops.begin(), Ops.end(), [&](const xeditor::timeline::text_op& o) { return o.m_Kind == 'k' && m_TLRows.count(o.m_Ref.m_Row) && m_TLRows[o.m_Ref.m_Row].m_iLayer == It->second.m_iLayer && int(o.m_Ref.m_Item) - 1 == j; }))
                            return std::format("the {} key would land on another key at the same time (replace or merge it explicitly)", L.m_Keys[k].m_Bone);
                }
            }
            // a row crossfades two segments at most: the result of the plan is checked whole
            auto After = pOv->m_Layers;
            for (const auto& O : Ops)
            {
                if (O.m_Kind != 's' || O.m_Ref.m_Row == tl_events_row_v) continue;
                const auto& R = m_TLRows[O.m_Ref.m_Row];
                auto& L = After[R.m_bMerged ? int(O.m_Ref.m_Item) - 1 : R.m_iLayer];
                L.m_Start = O.m_Seg.m_Start; L.m_End = O.m_Seg.m_End;
            }
            if (auto E = xanim_package_desc::RowOverlapError(After, TLClipTicks()); !E.empty()) return E;
            return {};
        }

        // runs Fn (several commands) as ONE undo step: the steps it made are rolled back and replayed as one snapshot edit
        std::string AsOneStep(const std::string& Label, const std::function<std::string()>& Fn) noexcept
        {
            const int UndoAt = m_Undo.GetUndoIndex();
            xproperty::settings::context C;
            const auto Before = xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), C);
            if (auto Err = Fn(); !Err.empty()) { while (m_Undo.GetUndoIndex() > UndoAt) m_Undo.Undo(); return Err; }
            if (m_Undo.GetUndoIndex() <= UndoAt + 1) return {};
            const auto After = xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), C);
            while (m_Undo.GetUndoIndex() > UndoAt) m_Undo.Undo();
            return m_Undo.Execute(std::format("SnapshotEdit -Label {} -Before {} -After {}", xeditor::Quote(Label), xeditor::Quote(Before), xeditor::Quote(After)));
        }

        struct tl_document final : xeditor::timeline::document
        {
            session& m_S; explicit tl_document(session& S) noexcept : m_S(S) {}
            // the same command the console runs (a query command: its own steps are the undo steps); the reply says what happened
            std::string Run(const std::string& Ops) { return m_S.m_Undo.Query(std::format("LayerTimelineEdit -Ops {}", xeditor::Quote(Ops))); }
            void          Rows(std::vector<xeditor::timeline::row_desc>& Out) override { m_S.TLRowsOf(Out); }
            void          PlaybackRange(xeditor::timeline::tick& A, xeditor::timeline::tick& B) override { A = 0; B = m_S.TLClipTicks(); }
            std::string   SetPlaybackRange(xeditor::timeline::tick, xeditor::timeline::tick) override { return "the playback range is the clip's length"; }
            std::uint64_t Revision() override { return m_S.TLRevision(); }
            std::string   Validate(const xeditor::timeline::plan& P) override
            {
                std::uint64_t Rev = 0; std::vector<xeditor::timeline::text_op> Ops;
                if (!xeditor::timeline::FromText(xeditor::timeline::ToText(P), Rev, Ops)) return "the plan could not be read";
                return m_S.TLValidateOps(Rev, Ops);
            }
            std::string   Commit(const xeditor::timeline::plan& P) override { return Run(xeditor::timeline::ToText(P)); }
            std::string   Delete(std::span<const xeditor::timeline::item_ref> R) override
            {
                std::string Ops;
                for (auto& r : R)
                    if (r.m_Row == tl_events_row_v) Ops += std::format("edelete {}; ", r.m_Item);
                    else if (m_S.m_TLRows.count(r.m_Row) && !m_S.m_TLRows[r.m_Row].m_Bone.empty()) Ops += std::format("delete {} {}; ", r.m_Row, r.m_Item);
                return Ops.empty() ? std::string("only keys and events can be deleted here") : Run(Ops);
            }
            std::string   AddMarker(xeditor::timeline::tick T) override { return m_S.m_Undo.Query(std::format("ClipEvent -Add Marker -Time {}", double(T) / double(tl_tps_v))); }
            std::string   SetRowFlag(std::uint64_t Row, xeditor::timeline::row_flag F, bool bOn) override { return m_S.m_TLRows.count(Row) ? Run(std::format("{} {} {}", F == xeditor::timeline::row_flag::mute ? "mute" : "lock", Row, int(bOn))) : std::string("the clip row has no flags"); }
            bool          CanMoveRow(std::uint64_t Row) override { return m_S.m_TLRows.count(Row) && m_S.m_TLRows[Row].m_Bone.empty() && !m_S.m_TLRows[Row].m_bWeight; }   // a row of segments moves as one unit
            std::string   MoveRow(std::uint64_t Row, std::uint64_t Above) override { return Run(std::format("move {} {}", Row, Above)); }
            bool          CanDropInto(std::uint64_t Row) override
            {
                const auto It = m_S.m_TLRows.find(Row); auto* pOv = m_S.SelectedOv();
                if (!pOv || It == m_S.m_TLRows.end() || !It->second.m_Bone.empty()) return false;
                const auto K = pOv->m_Layers[It->second.m_iLayer].m_Kind;
                return K == xanim_package_desc::layer_kind::FOLDER || K == xanim_package_desc::layer_kind::GROUP
                    || K == xanim_package_desc::layer_kind::CLIP || K == xanim_package_desc::layer_kind::KIMODO;       // onto a clip row: its segments join that row
            }
            std::string   DropInto(std::uint64_t Row, std::uint64_t Into) override
            {
                const auto It = m_S.m_TLRows.find(Into); auto* pOv = m_S.SelectedOv();
                const bool bSeg = pOv && It != m_S.m_TLRows.end() && (pOv->m_Layers[It->second.m_iLayer].m_Kind == xanim_package_desc::layer_kind::CLIP || pOv->m_Layers[It->second.m_iLayer].m_Kind == xanim_package_desc::layer_kind::KIMODO);
                return Run(std::format("{} {} {}", bSeg ? "join" : "into", Row, Into));
            }
            void          OnSelection(const std::set<xeditor::timeline::item_ref>& Sel) override { for (const auto& r : Sel) if (const auto It = m_S.m_TLRows.find(r.m_Row); It != m_S.m_TLRows.end()) { m_S.m_iLayer = It->second.m_iLayer; break; } }
            void          Seek(xeditor::timeline::tick T) override { m_S.m_TimeSeconds = float(double(T) / double(tl_tps_v)); m_S.m_LoopsElapsed = 0; }
        };

        // the rows' items: declared; the core draws, picks, selects, snaps and drags them
        struct tl_rows final : xeditor::timeline::row_type
        {
            session& m_S; explicit tl_rows(session& S) noexcept : m_S(S) {}
            void Query(const xeditor::timeline::row_desc& R, const xeditor::timeline::query& Q, std::vector<xeditor::timeline::item>& Out) override
            {
                namespace tl = xeditor::timeline;
                auto* pOv = m_S.SelectedOv();
                if (!pOv) return;
                if (R.m_Type == tl_base)
                {
                    tl::item I; I.m_Ref = { R.m_Id, 1 }; I.m_Kind = tl::item_kind::segment; I.m_Seg = { 0, m_S.TLClipTicks() }; I.m_Caps = tl::caps::none; I.m_Label = pOv->m_OriginalName;
                    Out.push_back(std::move(I)); return;
                }
                if (R.m_Type == tl_events)
                {
                    for (int k = 0; k < int(pOv->m_Events.size()); ++k)
                    {
                        const auto& E = pOv->m_Events[k];
                        const bool bSpan = E.m_EndTick >= E.m_Tick;
                        tl::item I; I.m_Ref = { R.m_Id, std::uint64_t(k + 1) };
                        I.m_Kind = bSpan ? tl::item_kind::segment : tl::item_kind::key;
                        I.m_Seg = { E.m_Tick, bSpan ? std::max(E.m_EndTick, E.m_Tick + 1) : E.m_Tick };
                        I.m_Caps = tl::caps::move | tl::caps::del | (bSpan ? tl::caps::trim : 0u);
                        I.m_Label = std::format("{} ({}{})", E.m_Name, EventKindName(E.m_Kind), E.m_Bone.empty() ? "" : ", " + E.m_Bone);
                        if (Q.m_bAggregate && (I.m_Seg.m_End < Q.m_T0 || I.m_Seg.m_Start > Q.m_T1)) continue;
                        Out.push_back(std::move(I));
                    }
                    return;
                }
                const auto It = m_S.m_TLRows.find(R.m_Id);
                if (It == m_S.m_TLRows.end()) return;
                const auto& L = pOv->m_Layers[It->second.m_iLayer];
                if (R.m_Type == tl_folder || R.m_Type == tl_group) return;     // a container has no items of its own: its children are its rows
                if (R.m_Type == tl_clip)
                {
                    for (int m : (It->second.m_bMerged ? m_S.TLMembers(R.m_Id) : std::vector<int>{ It->second.m_iLayer }))
                    {
                    const auto& L = pOv->m_Layers[m];
                    tl::item I; I.m_Ref = { R.m_Id, It->second.m_bMerged ? std::uint64_t(m + 1) : 1 }; I.m_Kind = tl::item_kind::segment;
                    const tl::tick End = L.m_End >= 0 ? L.m_End : m_S.TLClipTicks();
                    tl::tick SrcLen = -1;
                    if (const auto* pSrc = m_S.FindLayerSource(L.m_SourceKey, L.m_SourceClip); pSrc && pSrc->m_FPS > 0) SrcLen = tl::tick(std::llround(double(std::max(1, pSrc->m_nFrames - 1)) / pSrc->m_FPS * tl_tps_v));
                    I.m_Seg = { L.m_Start, std::max(End, L.m_Start + 1), L.m_TrimIn, 0, 0, SrcLen };
                    // trim and slip map timeline ticks onto source ticks one to one: only at rate 1, forward (else the layer moves only)
                    const bool bPlain = L.m_Rate == 1.0 && !L.m_bReverse;
                    I.m_Caps = tl::caps::move | (bPlain ? (tl::caps::trim | tl::caps::slip) : 0u);
                    I.m_Label = L.m_Kind == xanim_package_desc::layer_kind::KIMODO ? m_S.KimodoLabel(L) : (L.m_SourceClip.empty() ? L.m_Name : L.m_SourceClip);
                    if (!Q.m_bAggregate || (I.m_Seg.m_End >= Q.m_T0 && I.m_Seg.m_Start <= Q.m_T1)) Out.push_back(std::move(I));
                    }
                    return;
                }
                if (R.m_Type == tl_pose)
                {
                    if (!Q.m_bAggregate) return;                // a summary has no items of its own
                    std::map<tl::tick, std::vector<tl::item_ref>> ByTick;
                    for (int k = 0; k < int(L.m_Keys.size()); ++k) ByTick[L.m_Keys[k].m_Tick].push_back({ TLBoneRow(R.m_Id, L.m_Keys[k].m_Bone), std::uint64_t(k + 1) });
                    for (auto& [T, Refs] : ByTick)
                    {
                        if (T < Q.m_T0 || T > Q.m_T1) continue;
                        tl::item I; I.m_Ref = { R.m_Id, std::uint64_t(T) + 1 }; I.m_Kind = tl::item_kind::key; I.m_Seg = { T, T }; I.m_Caps = tl::caps::move | tl::caps::del;
                        I.m_Count = std::uint32_t(Refs.size()); I.m_Represents = std::move(Refs); I.m_Label = std::format("{} key(s)", I.m_Count);
                        Out.push_back(std::move(I));
                    }
                    return;
                }
                if (R.m_Type == tl_weight)             // the weight curve: its keys as valued points (0..1), dragged in time and value
                {
                    for (int k = 0; k < int(L.m_WeightKeys.size()); ++k)
                    {
                        const auto& K = L.m_WeightKeys[k];
                        tl::item I; I.m_Ref = { R.m_Id, std::uint64_t(k + 1) }; I.m_Kind = tl::item_kind::key; I.m_Seg = { K.m_Tick, K.m_Tick }; I.m_Caps = tl::caps::move | tl::caps::del;
                        I.m_Value = K.m_Value; I.m_ValueMin = 0; I.m_ValueMax = 1; I.m_bStepValue = K.m_bStep; I.m_Label = std::format("weight {:.2f}{}", K.m_Value, K.m_bStep ? " (step)" : "");
                        Out.push_back(std::move(I));
                    }
                    return;
                }
                if (R.m_Type == tl_ik)                 // an effector's IK keys (P = pinned: held until the next key)
                {
                    for (int k = 0; k < int(L.m_IkKeys.size()); ++k)
                    {
                        const auto& K = L.m_IkKeys[k];
                        if (K.m_Effector != It->second.m_Bone || (Q.m_bAggregate && (K.m_Tick < Q.m_T0 || K.m_Tick > Q.m_T1))) continue;
                        tl::item I; I.m_Ref = { R.m_Id, std::uint64_t(k + 1) }; I.m_Kind = tl::item_kind::key; I.m_Seg = { K.m_Tick, K.m_Tick }; I.m_Caps = tl::caps::move | tl::caps::del;
                        I.m_Label = std::format("IK {}{}{}{}", K.m_Effector, K.m_bPinned ? " (pinned)" : "", K.m_bStep ? " (step)" : "", K.m_bLinear ? " (linear)" : "");
                        Out.push_back(std::move(I));
                    }
                    return;
                }
                // a bone of a pose layer: its keys
                for (int k = 0; k < int(L.m_Keys.size()); ++k)
                {
                    const auto& K = L.m_Keys[k];
                    if (K.m_Bone != It->second.m_Bone || (Q.m_bAggregate && (K.m_Tick < Q.m_T0 || K.m_Tick > Q.m_T1))) continue;
                    tl::item I; I.m_Ref = { R.m_Id, std::uint64_t(k + 1) }; I.m_Kind = tl::item_kind::key; I.m_Seg = { K.m_Tick, K.m_Tick }; I.m_Caps = tl::caps::move | tl::caps::del;
                    I.m_Label = std::format("{}{}{}", K.m_Bone, K.m_bOffset ? " (offset)" : "", K.m_bStep ? " (step)" : "");
                    Out.push_back(std::move(I));
                }
            }
            // a pose layer's falloff: shaded ramps before its first key and after its last
            void Overlay(const xeditor::timeline::row_desc& R, ImDrawList& D, const xeditor::timeline::draw_args& A) override
            {
                if (R.m_Type == tl_clip)
                {
                    m_S.KimodoOverlay(R, D, A);
                    // a row's crossfades: an X across each overlap of two segments (the policy: "Overlap: Crossfade", two at most)
                    if (auto* pOv = m_S.SelectedOv(); pOv && m_S.m_TLRows.count(R.m_Id) && m_S.m_TLRows[R.m_Id].m_bMerged)
                    {
                        const auto Mem = m_S.TLMembers(R.m_Id);
                        const auto ClipEnd = m_S.TLClipTicks();
                        auto Span = [&](int m) { const auto& L = pOv->m_Layers[m]; return std::pair<xeditor::timeline::tick, xeditor::timeline::tick>{ L.m_Start, L.m_End >= 0 ? L.m_End : ClipEnd }; };
                        for (std::size_t a = 0; a < Mem.size(); ++a)
                            for (std::size_t b = a + 1; b < Mem.size(); ++b)
                            {
                                const auto [s0, e0] = Span(Mem[a]); const auto [s1, e1] = Span(Mem[b]);
                                const auto t0 = std::max(s0, s1), t1 = std::min(e0, e1);
                                if (t1 <= t0) continue;
                                const float x0 = A.X(t0), x1 = A.X(t1), y0 = A.m_Min.y + 3, y1 = A.m_Max.y - 3;
                                D.AddRectFilled({ x0, y0 }, { x1, y1 }, IM_COL32(255, 255, 255, 30));
                                D.AddLine({ x0, y0 }, { x1, y1 }, IM_COL32(255, 255, 255, 170), 1.5f);
                                D.AddLine({ x0, y1 }, { x1, y0 }, IM_COL32(255, 255, 255, 170), 1.5f);
                            }
                    }
                    return;
                }
                if (R.m_Type == tl_weight)             // no keys: the constant weight as a dashed line (+ Key starts the curve)
                {
                    auto* pOw = m_S.SelectedOv(); const auto Iw = m_S.m_TLRows.find(R.m_Id);
                    if (!pOw || Iw == m_S.m_TLRows.end()) return;
                    const auto& L = pOw->m_Layers[Iw->second.m_iLayer];
                    if (!L.m_WeightKeys.empty()) return;
                    const float y0 = A.m_Min.y + 3, y1 = A.m_Max.y - 3, y = y1 - std::clamp(L.m_Weight, 0.0f, 1.0f) * (y1 - y0);
                    for (float x = A.m_Min.x; x < A.m_Max.x; x += 10) D.AddLine({ x, y }, { std::min(x + 5, A.m_Max.x), y }, IM_COL32(120, 200, 150, 160), 1.5f);
                    return;
                }
                if (R.m_Type == tl_ik)                 // pinned spans: a bar from a pinned key to the next key (or the clip's end)
                {
                    auto* pOi = m_S.SelectedOv(); const auto Ii = m_S.m_TLRows.find(R.m_Id);
                    if (!pOi || Ii == m_S.m_TLRows.end()) return;
                    std::vector<const xanim_package_desc::layer_ik_key*> Ks;
                    for (const auto& K : pOi->m_Layers[Ii->second.m_iLayer].m_IkKeys) if (K.m_Effector == Ii->second.m_Bone) Ks.push_back(&K);
                    std::sort(Ks.begin(), Ks.end(), [](auto* a, auto* b) { return a->m_Tick < b->m_Tick; });
                    const float y0 = A.m_Min.y + 6, y1 = A.m_Max.y - 6;
                    for (std::size_t k = 0; k < Ks.size(); ++k)
                        if (Ks[k]->m_bPinned)
                        {
                            const auto t1 = k + 1 < Ks.size() ? Ks[k + 1]->m_Tick : m_S.TLClipTicks();
                            D.AddRectFilled({ A.X(Ks[k]->m_Tick), y0 }, { A.X(t1), y1 }, IM_COL32(110, 190, 230, 90), 3.0f);
                        }
                    return;
                }
                if (R.m_Type != tl_pose && R.m_Type != tl_bone) return;
                auto* pOv = m_S.SelectedOv(); const auto It = m_S.m_TLRows.find(R.m_Id);
                if (!pOv || It == m_S.m_TLRows.end()) return;
                const auto& L = pOv->m_Layers[It->second.m_iLayer];
                if (L.m_Keys.empty() || L.m_Falloff <= 0) return;
                xeditor::timeline::tick T0 = L.m_Keys[0].m_Tick, T1 = T0;
                for (const auto& K : L.m_Keys) { T0 = std::min<xeditor::timeline::tick>(T0, K.m_Tick); T1 = std::max<xeditor::timeline::tick>(T1, K.m_Tick); }
                const auto F = xeditor::timeline::tick(std::llround(double(L.m_Falloff) * tl_tps_v));
                const float y0 = A.m_Min.y + 4, y1 = A.m_Max.y - 4;
                D.AddTriangleFilled({ A.X(T0 - F), y1 }, { A.X(T0), y0 }, { A.X(T0), y1 }, IM_COL32(210, 150, 70, 55));
                D.AddTriangleFilled({ A.X(T1), y0 }, { A.X(T1 + F), y1 }, { A.X(T1), y1 }, IM_COL32(210, 150, 70, 55));
                if (T1 > T0) D.AddRectFilled({ A.X(T0), y0 }, { A.X(T1), y1 }, IM_COL32(210, 150, 70, 25));
            }

            // a layer row's header widgets: its weight (a slider: dragging previews, the release is ONE command), its mode, its mask chip
            static constexpr float weight_w_v = 70, mode_w_v = 40, mask_w_v = 58;
            // a group: weight and mask, no mode (over its own base override and additive are the same); a folder: only eye / solo / lock
            float HeaderWidth(const xeditor::timeline::row_desc& R) override { return (R.m_Type == tl_clip || R.m_Type == tl_pose || R.m_Type == tl_group) ? weight_w_v + mode_w_v + mask_w_v + 8 : R.m_Type == tl_weight ? 110 : R.m_Type == tl_events ? 150 : 0; }
            void  Header(const xeditor::timeline::row_desc& R, xeditor::timeline::document&, const ImRect& Box) override
            {
                auto* pOv = m_S.SelectedOv(); auto* pDesc = m_S.Desc(); const auto It = m_S.m_TLRows.find(R.m_Id);
                if (pOv && R.m_Type == tl_events)       // + Marker at the playhead (M); Footsteps: detected from the feet's contacts
                {
                    ImGui::SetCursorScreenPos(Box.Min);
                    ImGui::PushID("events_header");
                    if (ImGui::SmallButton("+ Marker")) xeditor::LogConsole(m_S.m_Undo.Query("ClipEvent -Add Marker").substr(0, 300), xeditor::log_source::User);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("A marker at the playhead (M). Its kind, name and bone: the ClipEvent command or the descriptor");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Footsteps")) xeditor::LogConsole(m_S.m_Undo.Query("DetectFootsteps").substr(0, 300), xeditor::log_source::User);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Finds where each foot lands and how long it supports: Footstep events and Contact bars (replaces only the detected ones)");
                    ImGui::PopID();
                    return;
                }
                if (!pOv || !pDesc || It == m_S.m_TLRows.end()) return;
                const int iL = It->second.m_iLayer;
                auto& L = pOv->m_Layers[iL];
                const float h = Box.GetHeight();
                if (R.m_Type == tl_weight)             // + Key: the weight at the playhead becomes a key; Step: the selected keys hold
                {
                    ImGui::SetCursorScreenPos(Box.Min);
                    ImGui::BeginDisabled(L.m_bLock);
                    if (ImGui::Button("+ Key", { 52, h }))
                    {
                        const auto T = std::int64_t(std::llround(double(m_S.m_TimeSeconds) * 6000.0));
                        std::vector<xanimation::weight_key> Ks; for (const auto& K : L.m_WeightKeys) Ks.push_back({ .m_Tick = K.m_Tick, .m_Value = K.m_Value, .m_Interp = K.m_bStep ? xanimation::weight_key::interp::STEP : xanimation::weight_key::interp::LINEAR });
                        std::sort(Ks.begin(), Ks.end(), [](const auto& a, const auto& b) { return a.m_Tick < b.m_Tick; });
                        m_S.m_TLView.m_Reply = m_S.TLRun(std::format("addw {} {} {}", R.m_Id, T, xanimation::EvaluateWeight(Ks, T, L.m_Weight)));
                    }
                    ImGui::SameLine(0, 4);
                    if (ImGui::Button("Step", { 50, h }))
                    {
                        std::string Ops; for (const auto& r : m_S.m_TLView.m_Selection) if (r.m_Row == R.m_Id) Ops += std::format("wstep {} {}; ", R.m_Id, r.m_Item);
                        m_S.m_TLView.m_Reply = Ops.empty() ? std::string("select weight keys first") : m_S.TLRun(Ops);
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Step / smooth: the selected weight keys hold until the next (or blend again)");
                    return;
                }
                m_S.m_TLHeaderBoxes[R.m_Id] = Box;                          // tests drive the widgets with the virtual mouse
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 4, std::max(0.0f, (h - ImGui::GetTextLineHeight()) * 0.5f - 1) });

                // the weight
                ImGui::SetCursorScreenPos(Box.Min);
                const bool bCurve = !L.m_WeightKeys.empty();
                ImGui::BeginDisabled(bCurve || L.m_bLock);
                float W = L.m_Weight;
                ImGui::SetNextItemWidth(weight_w_v);
                ImGui::SliderFloat("##weight", &W, 0.0f, 1.0f, bCurve ? "curve" : "%.2f");
                if (ImGui::IsItemActivated()) { m_S.m_TLWeightRow = R.m_Id; m_S.m_TLWeightOrig = L.m_Weight; }
                if (ImGui::IsItemActive() && m_S.m_TLWeightRow == R.m_Id)
                {
                    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { L.m_Weight = m_S.m_TLWeightOrig; m_S.m_TLWeightRow = 0; ImGui::ClearActiveID(); }
                    else L.m_Weight = W;                                    // the preview: the live composition follows; restored before the command
                }
                if (ImGui::IsItemDeactivated() && m_S.m_TLWeightRow == R.m_Id)
                {
                    const float New = L.m_Weight; L.m_Weight = m_S.m_TLWeightOrig; m_S.m_TLWeightRow = 0;
                    if (New != m_S.m_TLWeightOrig) m_S.m_TLView.m_Reply = m_S.TLRun(std::format("weight {} {}", R.m_Id, New));
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip(bCurve ? "Weight: animated by a curve (edit its keys)" : L.m_bLock ? "Weight (the layer is locked)" : "Weight: how much of this layer is mixed in (drag: preview; release: one undo step)");

                // the mode (a group has none: it blends its children's result over its own base)
                ImGui::SetCursorScreenPos({ Box.Min.x + weight_w_v + 4, Box.Min.y });
                if (R.m_Type == tl_group)
                {
                    ImGui::BeginDisabled(true); ImGui::Button("Grp", { mode_w_v, h }); ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Group: its layers mix together first, then the result blends over the layers below with this weight and mask");
                }
                else
                {
                const bool bAdd = L.m_Mode == xanim_package_desc::layer_mode::ADDITIVE;
                ImGui::BeginDisabled(L.m_bLock);
                ImGui::PushStyleColor(ImGuiCol_Button, bAdd ? IM_COL32(70, 120, 90, 255) : IM_COL32(60, 75, 110, 255));
                if (ImGui::Button(bAdd ? "Add" : "Over", { mode_w_v, h })) m_S.m_TLView.m_Reply = m_S.TLRun(std::format("mode {} {}", R.m_Id, bAdd ? 0 : 1));
                ImGui::PopStyleColor();
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip(bAdd ? "Additive: adds its motion on top of the layers below (click: Override)" : "Override: replaces the layers below where its mask covers (click: Additive)");
                }

                // the mask chip: how many bones it covers; hover shows them in the viewport, a click edits the mask there
                const auto M = xanim_package_layers::LayerMask(L, pDesc->m_ResolvedSkeletonBones);
                int nOn = 0; for (float v : M) nOn += v > 0.0f;
                const bool bAll = L.m_Mask.empty() && L.m_SharedMask.empty();
                const std::string Chip = !L.m_SharedMask.empty() ? L.m_SharedMask : bAll ? (R.m_Type == tl_pose ? "keyed" : "all") : std::format("{} b", nOn);
                ImGui::SetCursorScreenPos({ Box.Min.x + weight_w_v + mode_w_v + 8, Box.Min.y });
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(70, 62, 90, 255));
                if (ImGui::Button(std::format("{}##mask", Chip).c_str(), { mask_w_v, h })) { m_S.m_iLayer = iL; m_S.m_bMaskEdit = true; }
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered())
                {
                    m_S.m_iMaskHoverNext = iL;
                    ImGui::SetTooltip("Mask: %s\nShown in the viewport while hovered. Click: edit it there (click bones; Shift: one bone).",
                        bAll ? (R.m_Type == tl_pose ? "the keyed bones" : "the whole body") : std::format("{} of {} bones", nOn, M.size()).c_str());
                }
                ImGui::PopStyleVar();
            }
        };
        tl_rows                                         m_TLRowType{ *this };
        std::uint64_t                                   m_TLWeightRow = 0;      // the weight slider being dragged (its row) and the value before
        float                                           m_TLWeightOrig = 0;
        int                                             m_iMaskHover = -1, m_iMaskHoverNext = -1;   // a mask chip hovered: its layer's bones shown
        std::map<std::uint64_t, ImRect>                 m_TLHeaderBoxes;        // the last frame's header widget box per layer row

        std::string TLRun(const std::string& Ops) { return m_Undo.Query(std::format("LayerTimelineEdit -Ops {}", xeditor::Quote(Ops))); }
        int LayoutVersion() const noexcept override { return 1; }    // 1: the Timeline along the whole bottom

        // The timeline under the viewport: the transport is the editor's playback (the playhead = m_TimeSeconds)
        void RenderLayerTimeline(float Height) noexcept
        {
            namespace tl = xeditor::timeline;
            static_assert(tl_tps_v == tl::animation_ticks_per_second_v);
            const tl::registry Types = { { tl_base, &m_TLRowType }, { tl_clip, &m_TLRowType }, { tl_pose, &m_TLRowType }, { tl_bone, &m_TLRowType }, { tl_folder, &m_TLRowType }, { tl_group, &m_TLRowType }, { tl_weight, &m_TLRowType }, { tl_ik, &m_TLRowType }, { tl_events, &m_TLRowType } };
            tl_document Doc(*this);
            m_iMaskHover = m_iMaskHoverNext; m_iMaskHoverNext = -1;          // last frame's hovered mask chip (the viewport draws before this panel)
            m_TLHeaderBoxes.clear();
            m_TLView.m_View.m_TPS = tl_tps_v;
            if (auto* pC = SelectedClip(); pC && !m_TLView.m_bFramed) { m_TLView.m_View.m_RateNum = std::max(1, int(pC->m_FPS)); m_TLView.m_View.m_RateDen = 1; }
            m_TLTransport.m_Time = tl::tick(std::llround(double(m_TimeSeconds) * tl_tps_v));
            m_TLTransport.m_bPlaying = m_bPlaying;
            // the interval from each selected key (pose or IK) to the next: smooth (the layer's curve), linear or step
            {
                std::string Sel; int nSel = 0;
                for (const auto& r : m_TLView.m_Selection) if (const auto It = m_TLRows.find(r.m_Row); It != m_TLRows.end() && (It->second.m_bIk || (!It->second.m_Bone.empty() && !It->second.m_bWeight))) { Sel += std::format("{} {};", r.m_Row, r.m_Item); ++nSel; }
                ImGui::BeginDisabled(nSel == 0);
                ImGui::TextUnformatted("Interval:");
                for (const char* M : { "smooth", "linear", "step" })
                {
                    ImGui::SameLine();
                    if (ImGui::SmallButton(M))
                    {
                        std::string Ops; std::size_t a = 0;
                        while (a < Sel.size()) { const auto b = Sel.find(';', a); Ops += std::format("interp {} {}; ", Sel.substr(a, b - a), M); a = b + 1; }
                        m_TLView.m_Reply = TLRun(Ops);
                    }
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("%s", "The selected keys' interval to the next key: smooth (the layer's curve), linear or step (hold)");
            }
            // Inbetweener: Regenerate between the two keys around the playhead, on the layer of the selected key (else the top Pose layer).
            // The button runs the console command (AI and human drive the same action); candidates are listed, nothing is written until Accept.
            {
                auto* pOv = SelectedOv(); int iL = -1;
                for (const auto& r : m_TLView.m_Selection) if (const auto It = m_TLRows.find(r.m_Row); It != m_TLRows.end() && It->second.m_iLayer >= 0) { iL = It->second.m_iLayer; break; }
                if (pOv && iL < 0) for (int i = int(pOv->m_Layers.size()) - 1; i >= 0; --i) if (pOv->m_Layers[std::size_t(i)].m_Kind == xanim_package_desc::layer_kind::POSE) { iL = i; break; }
                double A = -1, B = -1; const double T = m_TimeSeconds;
                if (pOv && iL >= 0 && iL < int(pOv->m_Layers.size()))
                    for (const auto& k : pOv->m_Layers[std::size_t(iL)].m_Keys)
                    {
                        const double t = double(k.m_Tick) / double(xanim_package_layers::ToTick(1.0));
                        if (t <= T && t > A) A = t;
                        if (t > T && (B < 0 || t < B)) B = t;
                    }
                const char* Why = iL < 0 ? "No Pose layer: add one (LayerAdd -Kind Pose) and key the two poses to keep" : (A < 0 || B < 0) ? "Put the playhead between two keys of the layer: the motion between them is regenerated" : (B - A < 0.2) ? "The two keys are closer than 0.2 s" : m_K.m_Job.m_bRunning ? "Kimodo is busy" : nullptr;
                ImGui::SameLine(); ImGui::TextUnformatted("  ");
                ImGui::SameLine(); ImGui::BeginDisabled(Why != nullptr);
                if (m_IbPending == 2) { m_IbPending = 0; m_EditorActions.RegenerateBetweenKeys(); }     // (runs the frame after "Regenerating..." was drawn: Kimodo blocks while it works)
                if (m_IbPending == 1) m_IbPending = 2;
                if (m_IbPending) { ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "%s", "Regenerating 3 candidates between the keys..."); ImGui::SameLine(); }
                if (ImGui::SmallButton("Regenerate between keys") && !m_IbPending) m_IbPending = 1;      // (the action: the palette, a key and this button do the same; new seeds each click)
                const bool bHoverRegen = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
                m_IbBand = (bHoverRegen && A >= 0 && B > A) ? std::pair{ A, B } : !m_IbCands.empty() ? std::pair{ m_IbFrom, m_IbTo } : std::pair{ -1.0, -1.0 };     // (the span the action works on, shown on the timeline)
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("%s", Why ? Why : "Kimodo regenerates the motion between the two keys around the playhead (both kept, nothing outside changes): three candidates, nothing written until you accept one. One undo step.");
                const bool bStale = !m_IbCands.empty() && m_Undo.GetUndoIndex() != m_IbUndoAt;      // (the clip changed since the candidates were made)
                if (bStale) m_IbShown = -1;      // (an edit came after: the shown candidate is no longer on the clip's base)
                int Hover = -1;
                for (int i = 0; i < int(m_IbCands.size()); ++i)
                {
                    const auto& Cd = m_IbCands[std::size_t(i)];
                    ImGui::SameLine(); ImGui::BeginDisabled(bStale || Cd.m_After.empty());
                    if (ImGui::SmallButton(std::format("Use {}##ib{}", i + 1, i).c_str())) xeditor::Run(m_Undo, std::format("KimodoInbetweenAccept -Candidate {}", i));
                    ImGui::EndDisabled();
                    if (!bStale && !Cd.m_After.empty() && ImGui::IsItemHovered()) Hover = i;
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    {
                        if (bStale) xeditor::hint::Text("%s", "These candidates are out of date: the clip changed after they were made. Regenerate between keys again.");
                        else if (Cd.m_After.empty()) xeditor::hint::Text("Candidate %d failed: %s", i + 1, Cd.m_Report.c_str());
                        else xeditor::hint::Text("Use candidate %d (seed %d). The jump in motion where it joins the clip: %.1f deg/s at the first key, %.1f deg/s at the second (the clip itself has %.1f and %.1f there). Hover shows it on the clip; click writes it, one undo step.", i + 1, Cd.m_Seed, double(Cd.m_SeamIn * 30.0f), double(Cd.m_SeamOut * 30.0f), double(Cd.m_RefIn * 30.0f), double(Cd.m_RefOut * 30.0f));
                    }
                }
                if (!m_IbCands.empty())
                {
                    ImGui::SameLine(); if (ImGui::SmallButton("Discard##ib")) xeditor::Run(m_Undo, "KimodoInbetweenDiscard");
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", "Drops the candidates; the clip stays as it was");
                }
                if (!bStale) IbShow(Hover);      // (leaving the buttons puts the clip back)
                if (auto* pSp = SelectedOv(); pSp && !pSp->m_SpaceWith.empty())      // (the motion-space slider: the selected loop blended with its SpaceWith loop - a preview, nothing written)
                {
                    ImGui::SameLine(); ImGui::TextUnformatted("  ");
                    ImGui::SameLine(); bool bOn = m_SpaceW >= 0; if (ImGui::Checkbox("Space##sp", &bOn)) xeditor::Run(m_Undo, bOn ? "SpaceWeight -Weight 0.5" : "SpaceWeight -Weight -1");
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("Preview the motion space: %s blended with %s (off: the clip as it is)", pSp->m_Name.c_str(), pSp->m_SpaceWith.c_str());
                    if (m_SpaceW >= 0)
                    {
                        ImGui::SameLine(); ImGui::SetNextItemWidth(120); float W = m_SpaceW;
                        if (ImGui::SliderFloat("##spw", &W, 0.0f, 1.0f, "%.2f")) xeditor::Run(m_Undo, std::format("SpaceWeight -Weight {:.3f}", W));
                        if (ImGui::IsItemHovered()) xeditor::hint::Text("0: %s, 1: %s - drag to see the blend at that weight", pSp->m_Name.c_str(), pSp->m_SpaceWith.c_str());
                    }
                }
            }
            tl::Draw(m_TLView, m_TLTransport, Doc, Types, { 0, Height - ImGui::GetFrameHeightWithSpacing() });
            if (m_IbBand.first >= 0 && m_IbBand.second > m_IbBand.first)      // (Regenerate between keys: the span it works on, amber, as the edit scope)
            {
                const auto& V = m_TLView.m_View; const auto& Bd = m_TLView.m_Body; auto* DL = ImGui::GetWindowDrawList();
                const float x0 = Bd.Min.x + float(V.X(m_IbBand.first * double(tl_tps_v))), x1 = Bd.Min.x + float(V.X(m_IbBand.second * double(tl_tps_v)));
                DL->PushClipRect(Bd.Min, Bd.Max, true); DL->AddRectFilled({ x0, Bd.Min.y }, { x1, Bd.Max.y }, IM_COL32(255, 170, 40, 40));
                DL->AddLine({ x0, Bd.Min.y }, { x0, Bd.Max.y }, IM_COL32(255, 170, 40, 200), 1.5f); DL->AddLine({ x1, Bd.Min.y }, { x1, Bd.Max.y }, IM_COL32(255, 170, 40, 200), 1.5f); DL->PopClipRect();
            }
            // C88 (3): the live edit scope on the timeline too - an amber band over the frames keying the preview would change
            if (const auto E = EditScope(); E.m_bOn)
            {
                const auto& V = m_TLView.m_View; const auto& B = m_TLView.m_Body;
                auto X = [&](int f) { return B.Min.x + float(V.X(double(f) * double(tl_tps_v) / E.m_FPS)); };
                auto* DL = ImGui::GetWindowDrawList();
                DL->PushClipRect(B.Min, B.Max, true);
                DL->AddRectFilled({ X(E.m_F0), B.Min.y }, { X(E.m_F1), B.Max.y }, IM_COL32(255, 170, 40, 40));
                DL->AddLine({ X(E.m_F0), B.Min.y }, { X(E.m_F0), B.Max.y }, IM_COL32(255, 170, 40, 200), 1.5f);
                DL->AddLine({ X(E.m_F1), B.Min.y }, { X(E.m_F1), B.Max.y }, IM_COL32(255, 170, 40, 200), 1.5f);
                DL->PopClipRect();
            }
        }

        // LayerTimeline: view state changes (never the descriptor) and the timeline as text (tests read it)
        std::string TLInfo(const std::string& Time, const std::string& SoloArg, const std::string& Fold, const std::string& Unfold, const std::string& FrameArg) noexcept
        {
            namespace tl = xeditor::timeline;
            std::string A;
            if (!(A = Time).empty()) { double s = 0; if (std::from_chars(A.data(), A.data() + A.size(), s).ec == std::errc()) { m_TimeSeconds = float(std::max(0.0, s)); m_LoopsElapsed = 0; } }
            if (!(A = SoloArg).empty()) { unsigned long long R = 0; int On = 0; if (xanimation::Scan(A.c_str(), "%llu %d", &R, &On) == 2) { if (On) m_TLTransport.m_Solo.insert(R); else m_TLTransport.m_Solo.erase(R); } }
            if (!Fold.empty()) m_TLView.m_Folded.insert(std::strtoull(Fold.c_str(), nullptr, 10));
            if (!Unfold.empty()) m_TLView.m_Folded.erase(std::strtoull(Unfold.c_str(), nullptr, 10));
            if (!(A = FrameArg).empty()) { double a = 0, b = 0; if (xanimation::Scan(A.c_str(), "%lf %lf", &a, &b) == 2) { m_TLView.m_View.Frame(tl::tick(a * tl_tps_v), tl::tick(b * tl_tps_v)); m_TLView.m_bFramed = true; } }
            std::vector<tl::row_desc> Rows; TLRowsOf(Rows);
            const auto& V = m_TLView.m_View;
            std::string Sel; for (const auto& r : m_TLView.m_Selection) Sel += std::format("{}:{} ", r.m_Row, r.m_Item);
            std::string Solo; for (auto r : m_TLTransport.m_Solo) Solo += std::format("{} ", r);
            std::string T = std::format("revision {} dirty {}; time {} ticks; solo [{}]; selection [{}]; layer {}; view left {:.3f} px/tick {:.6f}\n", TLRevision(), int(m_Document.m_bDirty)
                , tl::tick(std::llround(double(m_TimeSeconds) * tl_tps_v)), Solo, Sel, m_iLayer, V.m_Left, V.m_PxPerTick);
            const auto& S = m_TLView;
            T += std::format("body {:.1f},{:.1f}..{:.1f},{:.1f} ruler {:.1f},{:.1f}..{:.1f},{:.1f}; reply {}\n", S.m_Body.Min.x, S.m_Body.Min.y, S.m_Body.Max.x, S.m_Body.Max.y, S.m_Ruler.Min.x, S.m_Ruler.Min.y, S.m_Ruler.Max.x, S.m_Ruler.Max.y, S.m_Reply);
            for (const auto& [Id, R] : S.m_RowRects) T += std::format("rowrect {} at y {:.1f}..{:.1f}\n", Id, R.Min.y, R.Max.y);
            for (const auto& [Id, R] : m_TLHeaderBoxes) T += std::format("hdr {} {:.1f} {:.1f} {:.1f} {:.1f}\n", Id, R.Min.x, R.Min.y, R.Max.x, R.Max.y);
            T += std::format("header width {:.1f}\n", S.m_HeaderWidth);
            if (auto* pOv = SelectedOv()) for (int i = 0; i < int(pOv->m_Layers.size()); ++i)
                T += std::format("layer {} weight {} mode {}\n", TLLayerRow(pOv->m_Layers[i], i), pOv->m_Layers[i].m_Weight, pOv->m_Layers[i].m_Mode == xanim_package_desc::layer_mode::ADDITIVE ? "Additive" : "Override");
            for (const auto& R : Rows)
            {
                T += std::format("row {} {} {} {} {} {}{}\n", R.m_Id, R.m_Type, R.m_Depth, int(R.m_bMute), int(R.m_bLock), R.m_Name, m_TLView.m_Folded.count(R.m_Id) ? " (folded)" : "");
                std::vector<tl::item> Items; m_TLRowType.Query(R, { &V, -(tl::tick(1) << 40), tl::tick(1) << 40, R.m_Type == tl_pose }, Items);
                for (const auto& I : Items)
                {
                    if (I.m_Kind == tl::item_kind::segment) T += std::format("seg {} {} {} {} caps {}\n", I.m_Ref.m_Item, I.m_Seg.m_Start, I.m_Seg.m_End, I.m_Seg.m_Offset, I.m_Caps);
                    else T += std::format("key {} {}{}{}\n", I.m_Ref.m_Item, I.m_Seg.m_Start, I.m_Count > 1 ? std::format(" x{}", I.m_Count) : std::string{}, I.HasValue() ? std::format(" value {}", I.m_Value) : std::string{});
                }
            }
            return T;
        }

        // The selected clip's live composition, remade when its layers changed (or the sources were reloaded)
        void UpdateLiveLayers() noexcept
        {
            auto* pOv = SelectedOv(); auto* pS = SelectedSource(); auto* pDesc = Desc();
            const bool bAny = pOv && std::any_of(pOv->m_Layers.begin(), pOv->m_Layers.end(), [](const auto& L) { return L.m_bEnabled; });
            if (!bAny || !pDesc) { m_LayerComposed.clear(); m_LayerSig.clear(); m_LayerError.clear(); m_LayerReport = {}; return; }
            if (m_iSolo >= int(pOv->m_Layers.size())) m_iSolo = -1;
            std::string SoloIds; for (auto Id : m_TLTransport.m_Solo) SoloIds += std::format("{},", Id);
            const std::string Sig = std::format("{}:{}:{}:{}:{}:{}", m_iSelectedSource, m_iSelectedDescriptorClip, m_LayerSources.size(), m_iSolo, SoloIds, LayerSignature(*pOv));
            if (Sig == m_LayerSig) return;
            m_LayerSig = Sig; m_LayerComposed.clear(); m_LayerError.clear();
            const auto* pBase = FindLayerSource(pS->key(), pOv->m_OriginalName);
            if (!pBase) { m_LayerError = m_LayerSources.empty() ? "no layer sources yet: compile the package once" : "this clip is not in the layer sources: compile the package"; return; }
            xanim_package_desc::clip Audition;                              // solo: a copy with only that layer on (the descriptor is untouched)
            const xanim_package_desc::clip* pUse = pOv;
            if (m_iSolo >= 0) { Audition = *pOv; for (int i = 0; i < int(Audition.m_Layers.size()); ++i) Audition.m_Layers[i].m_bEnabled = i == m_iSolo; pUse = &Audition; }
            else if (!m_TLTransport.m_Solo.empty())     // the timeline's solo (a layer row, or a bone row of it): only those layers on, over the clip
            {
                Audition = *pOv;
                const int nL = int(Audition.m_Layers.size());
                std::vector<char> Solo(nL, 0);
                for (int i = 0; i < nL; ++i)
                {
                    const auto Row = TLLayerRow(Audition.m_Layers[i], i);
                    bool bSolo = m_TLTransport.m_Solo.count(Row) != 0;
                    for (const auto& K : Audition.m_Layers[i].m_Keys) bSolo = bSolo || m_TLTransport.m_Solo.count(TLBoneRow(Row, K.m_Bone));
                    Solo[i] = bSolo;
                }
                // contract v3: a soloed layer keeps its folders/groups on (its context); a soloed folder/group keeps everything inside it
                std::vector<char> Keep = Solo;
                for (int i = 0; i < nL; ++i)
                    for (int j = 0; j < nL; ++j)
                        if (Solo[j] && Audition.m_Layers[i].m_Id && i != j)
                        {
                            if (TLIsWithin(Audition, Audition.m_Layers[j].m_Id, Audition.m_Layers[i].m_Id)) Keep[i] = 1;      // i contains a soloed j
                            if (Audition.m_Layers[j].m_Id && TLIsWithin(Audition, Audition.m_Layers[i].m_Id, Audition.m_Layers[j].m_Id)) Keep[i] = 1;   // i is inside a soloed j
                        }
                for (int i = 0; i < nL; ++i) Audition.m_Layers[i].m_bEnabled = Audition.m_Layers[i].m_bEnabled && Keep[i];
                pUse = &Audition;
            }
            std::vector<xmath::transform3> Out;
            const auto t0 = std::chrono::steady_clock::now();
            const bool bOk = xanim_package_layers::Compose(*pBase, *pUse, pDesc->m_ResolvedSkeletonBones, [this](const std::wstring& K, const std::string& C) { return FindLayerSource(K, C); }, Out, m_LayerReport, m_LayerError);
            m_LayerComposeMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (!bOk) return;
            m_LayerComposed = std::move(Out); m_LayerComposedFPS = pBase->m_FPS; m_LayerComposedFrames = pBase->m_nFrames;
        }
        bool LiveLayers() const noexcept { return m_bLayerLive && !m_LayerComposed.empty(); }

        // The live pose at the playhead: the composed source frames (blended between the two nearest), parent * local like a compiled clip
        void EvaluateLiveLayers(const xskeleton::skeleton& Skeleton) noexcept
        {
            const auto Bones = Skeleton.getBones();
            const int nB = int(Bones.size());
            if (int(m_LayerComposed.size()) != m_LayerComposedFrames * nB || m_LayerComposedFrames <= 0) { m_PoseWorlds = m_RestWorlds; return; }
            const float FT = std::max(0.0f, m_TimeSeconds) * float(m_LayerComposedFPS);
            const int A = std::clamp(int(FT), 0, m_LayerComposedFrames - 1), B = std::min(A + 1, m_LayerComposedFrames - 1);
            const float T = FT - std::floor(FT);
            m_PoseWorlds.resize(nB);
            for (int i = 0; i < nB; ++i)
            {
                const auto Local = xmath::transform3::fromBlend(m_LayerComposed[std::size_t(A) * nB + i], m_LayerComposed[std::size_t(B) * nB + i], T).toMatrix();
                m_PoseWorlds[i] = Bones[i].m_iParent < 0 ? Local : m_PoseWorlds[Bones[i].m_iParent] * Local;
            }
        }

        // The compiled clip against the live composition, frame by frame (only when the clip has no trim / downsample / root motion: then the
        // two are the same frames). Returns a sentence.
        std::string LayersParity() noexcept
        {
            auto* pOv = SelectedOv(); auto* pPackage = Package(); auto* pClip = SelectedClip();
            if (!pOv || m_LayerComposed.empty()) return "parity: no live composition";
            if (!pPackage || !pClip) return "parity: the clip is not compiled";
            if (pOv->m_DownsampleFPS > 0 || pOv->m_TrimStartFrame >= 0 || pOv->m_TrimEndFrame >= 0 || pOv->m_RootMotion != xanim_package::root_motion_mode::NONE)
                return "parity: skipped (the clip trims, downsamples or extracts root motion after the layers)";
            const int nB = int(pPackage->m_nBones);
            if (pClip->m_nFrames != m_LayerComposedFrames) return std::format("parity: frame counts differ (compiled {}, live {}): compile the package", pClip->m_nFrames, m_LayerComposedFrames);
            float Max = 0.0f; int nDiff = 0;
            for (int f = 0; f < pClip->m_nFrames; ++f)
            {
                const auto Frame = pPackage->getClipFrame(m_iSelectedClip, f);
                for (int b = 0; b < nB; ++b)
                {
                    const auto& C = Frame[b]; const auto& L = m_LayerComposed[std::size_t(f) * nB + b];
                    const float D = std::max({ std::abs(C.m_Position.m_X - L.m_Position.m_X), std::abs(C.m_Position.m_Y - L.m_Position.m_Y), std::abs(C.m_Position.m_Z - L.m_Position.m_Z)
                                             , std::abs(C.m_Rotation.m_X - L.m_Rotation.m_X), std::abs(C.m_Rotation.m_Y - L.m_Rotation.m_Y), std::abs(C.m_Rotation.m_Z - L.m_Rotation.m_Z), std::abs(C.m_Rotation.m_W - L.m_Rotation.m_W) });
                    Max = std::max(Max, D); nDiff += D > 0.0f;
                }
            }
            return std::format("parity: live vs compiled over {} frames: {} values differ, max difference {:.9g}", pClip->m_nFrames, nDiff, Max);
        }

        std::string LayerAdd(const std::wstring& Key, const std::string& Clip, std::string Name, bool bPose = false) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv) return "LayerAdd: select a clip first (SelectClip)";
            if (!bPose && pDesc->findImportSource(Key) == -1) return "LayerAdd: that source is not one of this package's import sources";
            const int n = int(pOv->m_Layers.size());
            std::uint64_t Id = 1;
            for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) for (const auto& L : C.m_Layers) Id = std::max(Id, L.m_Id + 1);
            if (Name.empty()) Name = bPose ? std::format("Pose {}", n) : std::format("{} ({})", Clip, std::filesystem::path(Key).stem().string());
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(LayersPath() + "[]"), xeditor::Quote(std::to_string(n + 1)), xeditor::Quote(std::to_string(n))));
            SetLayer(n, "Id", std::to_string(Id), "0");
            SetLayer(n, "Name", Name, "");
            m_iLayer = n;
            if (bPose)
            {   // additive: a key is a turn on top of the layers below (its absolute target re-derived when they change)
                SetLayer(n, "Kind", "Pose", "Clip");
                SetLayer(n, "Mode", "Additive", "Override");
                // the software's job, not the user's: a smooth curve through the keys, eased in and out over half a second
                SetLayer(n, "Smooth", "true", "false");
                SetLayer(n, "Falloff", "0.5", "0");
                return std::format("LayerAdd: pose layer {} '{}' (id {}); it has no keys: add them (PoseKey)", n, Name, Id);
            }
            SetLayer(n, "SourceKey", xstrtool::To(Key), "");
            SetLayer(n, "SourceClip", Clip, "");
            return std::format("LayerAdd: layer {} '{}' (id {}); its mask is empty: add bones (LayerMask) for it to do anything", n, Name, Id);
        }

        // Contract v3: a folder (pass-through organization) or a group (isolated: its children mix over the stack below it, then the group blends
        // that result with its weight and mask; its mask empty = the whole body)
        std::string LayerAddContainer(std::string Name, bool bGroup) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv) return "LayerAdd: select a clip first (SelectClip)";
            const int n = int(pOv->m_Layers.size());
            std::uint64_t Id = 1;
            for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) for (const auto& L : C.m_Layers) Id = std::max(Id, L.m_Id + 1);
            if (Name.empty()) Name = std::format("{} {}", bGroup ? "Group" : "Folder", n);
            if (auto E = AsOneStep(std::format("Add {} '{}'", bGroup ? "group" : "folder", Name), [&]() -> std::string
            {
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(LayersPath() + "[]"), xeditor::Quote(std::to_string(n + 1)), xeditor::Quote(std::to_string(n))));
                SetLayer(n, "Id", std::to_string(Id), "0");
                SetLayer(n, "Name", Name, "");
                SetLayer(n, "Kind", bGroup ? "Group" : "Folder", "Clip");
                return {};
            }); !E.empty()) return "LayerAdd: " + E;
            m_iLayer = n;
            return std::format("LayerAdd: {} {} '{}' (id {}); put layers in it with LayerParent", bGroup ? "group" : "folder", n, Name, Id);
        }

        // A layer into a folder or group (iParent its index) or back to the top level (-1): one undo step. Refuses a parent that is not a
        // folder/group, the layer itself, or one of its own descendants (a loop).
        std::string LayerParent(int iLayer, int iParent) noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv || iLayer < 0 || iLayer >= int(pOv->m_Layers.size())) return "LayerParent: no such layer in the selected clip";
            auto& Ls = pOv->m_Layers;
            std::uint64_t NewId = 0;
            if (iParent >= 0)
            {
                if (iParent >= int(Ls.size())) return "LayerParent: no such parent layer";
                const auto& P = Ls[iParent];
                if (P.m_Kind != xanim_package_desc::layer_kind::FOLDER && P.m_Kind != xanim_package_desc::layer_kind::GROUP) return "LayerParent: the parent must be a folder or a group";
                if (iParent == iLayer) return "LayerParent: a layer cannot be its own parent";
                for (std::uint64_t A = P.m_Id; A; )          // the parent's ancestors must not include the layer
                {
                    if (A == Ls[iLayer].m_Id) return "LayerParent: that would put a folder or group inside itself";
                    const auto It = std::find_if(Ls.begin(), Ls.end(), [A](const auto& L) { return L.m_Id == A; });
                    A = It == Ls.end() ? 0 : It->m_Parent;
                }
                if (!P.m_Id) return "LayerParent: the parent has no id yet";
                NewId = P.m_Id;
            }
            const auto Old = Ls[iLayer].m_Parent;
            if (Old == NewId) return "LayerParent: no change";
            SetLayer(iLayer, "Parent", std::to_string(NewId), std::to_string(Old));
            m_iLayer = iLayer;
            return std::format("LayerParent: layer {} '{}' -> {}", iLayer, Ls[iLayer].m_Name, iParent < 0 ? std::string("top level") : std::format("{} '{}'", iParent, Ls[iParent].m_Name));
        }

        // A layer's mask from a skeleton mask group (by name), or back to its own entries ("")
        std::string LayerMaskShared(int iLayer, const std::string& Name) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || iLayer < 0 || iLayer >= int(pOv->m_Layers.size())) return "LayerMask: no such layer in the selected clip";
            const auto Old = pOv->m_Layers[iLayer].m_SharedMask;
            if (Old == Name) return "LayerMask: no change";
            SetLayer(iLayer, "SharedMask", Name, Old);
            const auto& Ms = pDesc->m_ResolvedSkeletonBones.m_Masks;
            const bool bKnown = Name.empty() || std::any_of(Ms.begin(), Ms.end(), [&](const auto& M) { return M.m_Name == Name; });
            return Name.empty() ? std::format("LayerMask: layer {} uses its own mask entries again", iLayer)
                 : bKnown ? std::format("LayerMask: layer {} uses the skeleton mask group '{}'", iLayer, Name)
                 : std::format("LayerMask: layer {} names '{}', which the skeleton does not have: the layer contributes nothing until it is fixed", iLayer, Name);
        }

        // The bone's local rotation composed from the layers under iLayer, at a time (the base when iLayer is 0)
        bool RotationBelow(int iLayer, int Bone, double Seconds, xmath::fquat& Q, std::string& Error) noexcept
        {
            xmath::fvec3 P;
            return TransformBelow(iLayer, Bone, Seconds, Q, P, Error);
        }
        // ... and its local position
        bool TransformBelow(int iLayer, int Bone, double Seconds, xmath::fquat& Q, xmath::fvec3& Pos, std::string& Error) noexcept
        {
            auto* pOv = SelectedOv(); auto* pS = SelectedSource(); auto* pDesc = Desc();
            const auto* pBase = FindLayerSource(pS->key(), pOv->m_OriginalName);
            if (!pBase) { Error = "this clip is not in the layer sources: compile the package"; return false; }
            // the stack exactly as the layer sees it when the clip composes (inside a group: the group's own sub-stack); a disabled layer
            // does not run, so for it the layers before it in the list
            auto FindSrc = [this](const std::wstring& K, const std::string& C) { return FindLayerSource(K, C); };
            std::vector<xmath::transform3> Out, Full; xanim_package_layers::report R;
            if (iLayer < int(pOv->m_Layers.size()))
            {
                if (!xanim_package_layers::Compose(*pBase, *pOv, pDesc->m_ResolvedSkeletonBones, FindSrc, Full, R, Error, &pOv->m_Layers[iLayer], &Out)) return false;
            }
            if (Out.empty())
            {
                xanim_package_desc::clip Below = *pOv;
                Below.m_Layers.resize(std::min<std::size_t>(iLayer, Below.m_Layers.size()));
                if (!xanim_package_layers::Compose(*pBase, Below, pDesc->m_ResolvedSkeletonBones, FindSrc, Out, R, Error)) return false;
            }
            const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size()), nF = pBase->m_nFrames;
            const double FT = std::clamp(Seconds * std::max(1, pBase->m_FPS), 0.0, double(nF - 1));
            const int A = int(FT), B = std::min(A + 1, nF - 1);
            Q = xmath::fquat::Slerp(Out[std::size_t(A) * nB + Bone].m_Rotation, Out[std::size_t(B) * nB + Bone].m_Rotation, float(FT - A));
            const auto& PA = Out[std::size_t(A) * nB + Bone].m_Position; const auto& PB = Out[std::size_t(B) * nB + Bone].m_Position;
            Pos = PA + (PB - PA) * float(FT - A);
            return true;
        }

        // A key on a Pose layer: absolute (the pose below at that time turned by Turn, parent side) or the turn itself as an offset.
        // A key already on that bone at that tick is replaced.
        // pMove: also a position key - absolute: the position below moved by it (model units, the bone's parent space); offset: the move itself
        std::string PoseKey(int iLayer, const std::string& Bone, double Seconds, const xmath::fquat& Turn, bool bOffset, const xmath::fvec3* pMove = nullptr) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || iLayer < 0 || iLayer >= int(pOv->m_Layers.size())) return "PoseKey: no such layer in the selected clip";
            const auto& L = pOv->m_Layers[iLayer];
            if (L.m_Kind != xanim_package_desc::layer_kind::POSE) return "PoseKey: that layer is not a Pose layer";
            const auto& Bones = pDesc->m_ResolvedSkeletonBones.m_Bones;
            int b = -1;
            for (int s = 0; s < int(Bones.size()); ++s) if (Bones[s].m_Name == Bone) { b = s; break; }
            if (b < 0) return std::format("PoseKey: '{}' is not a bone of this skeleton", Bone);
            xmath::fquat Q = Turn;
            xmath::fvec3 Pos = pMove ? *pMove : xmath::fvec3(0, 0, 0);
            if (!bOffset)
            {
                xmath::fquat B; xmath::fvec3 BP; std::string Error;
                if (!TransformBelow(iLayer, b, Seconds, B, BP, Error)) return "PoseKey: " + Error;
                Q = (Turn * B).NormalizeCopy();
                Pos = BP + Pos;
            }
            const auto Tick = xanim_package_layers::ToTick(Seconds);
            int k = -1;
            for (int i = 0; i < int(L.m_Keys.size()); ++i) if (L.m_Keys[i].m_Bone == Bone && L.m_Keys[i].m_Tick == Tick) { k = i; break; }
            const bool bNew = k < 0;
            if (bNew) { k = int(L.m_Keys.size()); SetLayer(iLayer, "Keys[]", std::to_string(k + 1), std::to_string(k)); }
            const auto& Old = bNew ? xanim_package_desc::layer_pose_key{} : L.m_Keys[k];
            auto Field = [&](const char* p) { return std::format("Keys[G:{}]/{}", k, p); };
            if (bNew) { SetLayer(iLayer, Field("Tick").c_str(), std::to_string(Tick), "0"); SetLayer(iLayer, Field("Bone").c_str(), Bone, ""); }
            SetLayer(iLayer, Field("X").c_str(), F(Q.m_X), F(Old.m_X));
            SetLayer(iLayer, Field("Y").c_str(), F(Q.m_Y), F(Old.m_Y));
            SetLayer(iLayer, Field("Z").c_str(), F(Q.m_Z), F(Old.m_Z));
            SetLayer(iLayer, Field("W").c_str(), F(Q.m_W), F(Old.m_W));
            if (bOffset != Old.m_bOffset) SetLayer(iLayer, Field("Offset").c_str(), bOffset ? "true" : "false", Old.m_bOffset ? "true" : "false");
            if (pMove)
            {
                if (!Old.m_bPosition) SetLayer(iLayer, Field("Positioned").c_str(), "true", "false");
                SetLayer(iLayer, Field("PX").c_str(), F(Pos.m_X), F(Old.m_PX));
                SetLayer(iLayer, Field("PY").c_str(), F(Pos.m_Y), F(Old.m_PY));
                SetLayer(iLayer, Field("PZ").c_str(), F(Pos.m_Z), F(Old.m_PZ));
            }
            m_iLayer = iLayer;
            return std::format("PoseKey: layer {} key {} {} '{}' at tick {} ({}): {:.6f} {:.6f} {:.6f} {:.6f}{}", iLayer, k, bNew ? "added" : "replaced", Bone, Tick, bOffset ? "offset" : "absolute", Q.m_X, Q.m_Y, Q.m_Z, Q.m_W
                , pMove ? std::format(" position {:.5f} {:.5f} {:.5f}", Pos.m_X, Pos.m_Y, Pos.m_Z) : "");
        }

        // Adds the bone (with its branch, or alone) to the layer's mask, or removes its entry when it has one
        std::string LayerMaskToggle(int iLayer, const std::string& Bone, bool bOnly) noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv || iLayer < 0 || iLayer >= int(pOv->m_Layers.size())) return "LayerMask: no such layer in the selected clip";
            const auto& Mask = pOv->m_Layers[iLayer].m_Mask;
            for (int e = 0; e < int(Mask.size()); ++e)
                if (Mask[e].m_Bone == Bone)
                {
                    xeditor::Run(m_Undo, std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(iLayer, "Mask")), e));
                    return std::format("LayerMask: '{}' removed from layer {}'s mask", Bone, iLayer);
                }
            const int n = int(Mask.size());
            SetLayer(iLayer, "Mask[]", std::to_string(n + 1), std::to_string(n));
            SetLayer(iLayer, std::format("Mask[G:{}]/Bone", n).c_str(), Bone, "");
            if (bOnly) SetLayer(iLayer, std::format("Mask[G:{}]/Inherit", n).c_str(), "false", "true");
            return std::format("LayerMask: '{}' added to layer {}'s mask{}", Bone, iLayer, bOnly ? " (this bone only)" : " (with its branch)");
        }

        std::string LayersInfo() noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) return "LayersInfo: select a clip first";
            UpdateLiveLayers();
            std::string T = std::format("clip '{}': {} layer(s); layer sources {} clip(s){}\n", pOv->m_Name, pOv->m_Layers.size(), m_LayerSources.size(), m_LayerError.empty() ? "" : "; " + m_LayerError);
            for (int i = 0; i < int(pOv->m_Layers.size()); ++i)
            {
                const auto& L = pOv->m_Layers[i];
                T += std::format("  layer {} id {} '{}' {} {} source {}:{} weight {} keys {} mask {} entries [", i, L.m_Id, L.m_Name, L.m_bEnabled ? "on" : "off"
                    , L.m_Mode == xanim_package_desc::layer_mode::ADDITIVE ? "additive" : "override", xstrtool::To(L.m_SourceKey), L.m_SourceClip, L.m_Weight, L.m_WeightKeys.size(), L.m_Mask.size());
                for (const auto& E : L.m_Mask) T += std::format(" {}{}", E.m_Bone, E.m_bInherit ? "+" : "");
                T += " ]";
                if (L.m_Kind == xanim_package_desc::layer_kind::FOLDER) T += " folder";
                if (L.m_Kind == xanim_package_desc::layer_kind::GROUP)  T += " group";
                if (const auto P = TLParentOf(*pOv, i)) T += std::format(" parent {}", P);
                if (!L.m_SharedMask.empty()) T += std::format(" shared-mask '{}'", L.m_SharedMask);
                T += "\n";
                if (L.m_Kind == xanim_package_desc::layer_kind::POSE) T += std::format("    {} curve, falloff {:.2f} s\n", L.m_bSmooth ? "smooth" : "linear", L.m_Falloff);
                if (L.m_Kind == xanim_package_desc::layer_kind::KIMODO) T += "    kimodo: " + KimodoLabel(L) + "\n";
                if (L.m_Kind == xanim_package_desc::layer_kind::POSE)
                    for (const auto& K : L.m_Keys)
                    {
                        T += std::format("    pose key '{}' tick {} {} ({:.6f} {:.6f} {:.6f} {:.6f}){}", K.m_Bone, K.m_Tick, K.m_bOffset ? "offset" : "absolute", K.m_X, K.m_Y, K.m_Z, K.m_W
                            , K.m_bPosition ? std::format(" position ({:.5f} {:.5f} {:.5f})", K.m_PX, K.m_PY, K.m_PZ) : "");
                        // an absolute key's hit: the live pose there vs the key (exact when nothing above it turns that bone, weight 1)
                        const auto& Bones = Desc()->m_ResolvedSkeletonBones.m_Bones; const int nB = int(Bones.size());
                        int b = -1; for (int s = 0; s < nB; ++s) if (Bones[s].m_Name == K.m_Bone) { b = s; break; }
                        if (!K.m_bOffset && L.m_bEnabled && b >= 0 && !m_LayerComposed.empty() && int(m_LayerComposed.size()) == m_LayerComposedFrames * nB)
                        {
                            const double FT = std::clamp(xanimation::TicksToSeconds(K.m_Tick) * m_LayerComposedFPS, 0.0, double(m_LayerComposedFrames - 1));
                            const int A = int(FT), B = std::min(A + 1, m_LayerComposedFrames - 1);
                            const auto Q = xmath::fquat::Slerp(m_LayerComposed[std::size_t(A) * nB + b].m_Rotation, m_LayerComposed[std::size_t(B) * nB + b].m_Rotation, float(FT - A));
                            T += std::format(" live hit {:.4f} deg", AngleDeg(Q, xmath::fquat(K.m_X, K.m_Y, K.m_Z, K.m_W)));
                        }
                        T += "\n";
                    }
            }
            for (const auto& R : m_LayerReport.m_Layers) T += std::format("  live '{}': {} bones in its mask, bone-frames written {}, outside its mask {}\n", R.m_Name, R.m_nMaskBones, R.m_Written, R.m_WrittenOutside);
            T += std::format("  live recompose {:.3f} ms{}\n", m_LayerComposeMs, m_iSolo >= 0 ? std::format(" (solo layer {}: editor only)", m_iSolo) : std::string{});
            if (!m_LayerComposed.empty())
                T += std::format("  live isolation: bone-frames changed outside every mask {}{}; root travel change {:.6f} m\n  {}\n", m_LayerReport.m_ChangedOutside
                    , m_LayerReport.m_ChangedOutside ? " (first: " + m_LayerReport.m_FirstOutside + ")" : std::string{}, m_LayerReport.m_MaxRootMove, LayersParity());
            for (const auto& W : m_LayerReport.m_Warnings) T += "  " + W + "\n";      // a missing shared mask, a parent that names nothing: shown, never silent
            return T;
        }

        // The selected layer's mask, as the bones it touches (drawn selected in the viewport)
        void UpdateMaskShown() noexcept
        {
            m_MaskShown.clear();
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            const int iL = m_iMaskHover >= 0 ? m_iMaskHover : m_iLayer;      // a hovered mask chip shows its layer's bones
            if (!pOv || !pDesc || iL < 0 || iL >= int(pOv->m_Layers.size())) return;
            const auto M = xanim_package_layers::LayerMask(pOv->m_Layers[iL], pDesc->m_ResolvedSkeletonBones);
            for (int b = 0; b < int(M.size()); ++b) if (M[b] > 0.0f) m_MaskShown.insert(b);
        }

        // A field edited in place: the widget edits a buffer while active (the descriptor value is re-read every frame) and the change is ONE
        // SetProperty when the edit ends. Returns true with the new value then.
        ImGuiID m_ActiveEdit = 0; double m_ActiveValue = 0;
        bool EditNumber(const char* pLabel, double Shown, double& Out, int Kind /*0 int, 1 float, 2 slider 0..1*/) noexcept
        {
            const ImGuiID Id = ImGui::GetID(pLabel);
            const bool bMine = m_ActiveEdit == Id;
            bool bDone = false;
            if (Kind == 0) { int V = int(bMine ? m_ActiveValue : Shown); ImGui::InputInt(pLabel, &V, 0); m_ActiveValue = ImGui::IsItemActive() ? V : m_ActiveValue; if (ImGui::IsItemDeactivatedAfterEdit()) { Out = V; bDone = true; } }
            else { float V = float(bMine ? m_ActiveValue : Shown); if (Kind == 1) ImGui::InputFloat(pLabel, &V, 0, 0, "%.3f"); else ImGui::SliderFloat(pLabel, &V, 0.0f, 1.0f, "%.2f");
                   m_ActiveValue = ImGui::IsItemActive() ? V : m_ActiveValue; if (ImGui::IsItemDeactivatedAfterEdit()) { Out = V; bDone = true; } }
            if (ImGui::IsItemActive()) m_ActiveEdit = Id; else if (bMine) m_ActiveEdit = 0;
            return bDone;
        }

        // a frame number of the clip's source <-> ticks (the panel shows frames)
        int    TicksToFrame(std::int64_t T) const { return int(std::llround(double(T) * m_LayerComposedFPS / double(xanimation::ticks_per_second_v))); }
        std::int64_t FrameToTicks(int F) const { return std::llround(double(F) * double(xanimation::ticks_per_second_v) / std::max(1, m_LayerComposedFPS)); }

        void RenderLayers() noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || !pDesc) { ImGui::TextDisabled("Select a clip (in Clips) to edit its layers."); return; }
            UpdateLiveLayers();
            ImGui::Text("Clip '%s'", pOv->m_Name.c_str());
            ImGui::SameLine(); ImGui::Checkbox("Live", &m_bLayerLive);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("On: the viewport shows the layers composed now (the compile's own function, on the source frames before\nthe clip's trim / downsample / root motion). Off: the compiled clip.");
            ImGui::SameLine(); ImGui::Checkbox("Edit mask", &m_bMaskEdit);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("A click on a bone adds it (with its branch) to the selected layer's mask, or removes it.\nShift-click: this bone only.");
            RenderOverlayPreview();
            if (!m_LayerError.empty()) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "%s", m_LayerError.c_str());
            ImGui::Separator();

            // + Layer: any clip of this package's import sources (its source frames, not a compiled output: no cycles)
            if (ImGui::BeginCombo("##addlayer", "+ Layer from a clip...", ImGuiComboFlags_HeightLarge))
            {
                for (const auto& S : pDesc->m_ImportSources)
                    for (const auto& C : S.m_Clips)
                    {
                        const auto Label = std::format("{}  ({})", C.m_OriginalName, xstrtool::To(S.key()));
                        if (ImGui::Selectable(Label.c_str())) LayerAdd(S.key(), C.m_OriginalName, {});
                    }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            if (ImGui::Button("+ Pose layer")) LayerAdd({}, {}, {}, true);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("A layer of keyed poses (additive: each key turns the bone on top of the layers below).\nKeys: the PoseKey command (the gizmo comes next).");
            ImGui::SameLine();
            if (ImGui::Button("+ Kimodo layer")) xeditor::LogConsole(KimodoLayerAdd(m_K.m_Prompt, 2.0, m_TimeSeconds, 1, {}), xeditor::log_source::User);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("A generated take as a layer: 2 s at the playhead, the prompt of the Kimodo tab.\nRegenerate makes candidates from the layers below; Accept makes one its take.");
            // the selected Kimodo layer: its states and its actions
            if (m_iLayer >= 0 && m_iLayer < int(pOv->m_Layers.size()) && pOv->m_Layers[m_iLayer].m_Kind == xanim_package_desc::layer_kind::KIMODO)
            {
                const auto& KL = pOv->m_Layers[m_iLayer];
                ImGui::TextWrapped("Kimodo layer '%s': %s", KL.m_Name.c_str(), KimodoLabel(KL).c_str());
                if (ImGui::Button("Regenerate")) xeditor::LogConsole(KimodoRegenerate(m_iLayer, {}).substr(0, 400), xeditor::log_source::User);
                ImGui::SameLine();
                if (ImGui::Button("Alternatives")) xeditor::LogConsole(KimodoRegenerate(m_iLayer, std::format("{} {} {}", KL.m_Seed, KL.m_Seed + 1, KL.m_Seed + 2)).substr(0, 400), xeditor::log_source::User);
                if (m_KL.m_LayerId == KL.m_Id && (m_KL.m_Job == "candidate" || m_KL.m_Job == "running"))      // each candidate as soon as its seed is done
                    for (int c = 0; c < int(m_KL.m_Cands.size()); ++c)
                    {
                        if (!KimodoLayerDone(c)) continue;
                        ImGui::PushID(1000 + c);
                        if (ImGui::RadioButton(std::format("seed {} (seam {:.1f} cm)", m_KL.m_Cands[c].m_Seed, m_KL.m_Cands[c].m_SeamCm).c_str(), m_KL.m_iShow == c)) m_KL.m_iShow = c;
                        ImGui::SameLine(); if (ImGui::SmallButton("Accept")) xeditor::LogConsole(KimodoAcceptCandidate(c), xeditor::log_source::User);
                        ImGui::PopID();
                    }
                if (!KL.m_SourceKey.empty()) { if (ImGui::Button("Bake to Pose layer")) xeditor::LogConsole(BakeToPose(m_iLayer, 1), xeditor::log_source::User); }
            }

            constexpr ImGuiTableFlags TF = ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit;
            const int n = int(pOv->m_Layers.size());
            if (n && ImGui::BeginTable("###Layers", 5, TF))
            {
                ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, 26.0f);
                ImGui::TableSetupColumn("Layer (top first)", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Mode", ImGuiTableColumnFlags_WidthFixed, 74.0f);
                ImGui::TableSetupColumn("Weight", ImGuiTableColumnFlags_WidthFixed, 70.0f);
                ImGui::TableSetupColumn("##ops", ImGuiTableColumnFlags_WidthFixed, 86.0f);
                ImGui::TableHeadersRow();
                for (int i = n - 1; i >= 0; --i)          // top layer first, like every layer list
                {
                    const auto& L = pOv->m_Layers[i];
                    ImGui::PushID(i); ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    { bool V = L.m_bEnabled; if (ImGui::Checkbox("##on", &V)) SetLayer(i, "Enabled", V ? "true" : "false", L.m_bEnabled ? "true" : "false"); }
                    ImGui::TableSetColumnIndex(1);
                    if (ImGui::Selectable(L.m_Name.empty() ? "(unnamed)" : L.m_Name.c_str(), m_iLayer == i)) m_iLayer = i;
                    ImGui::TableSetColumnIndex(2);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    { int M = int(L.m_Mode); if (ImGui::Combo("##mode", &M, "Override\0Additive\0")) SetLayer(i, "Mode", M ? "Additive" : "Override", L.m_Mode == xanim_package_desc::layer_mode::ADDITIVE ? "Additive" : "Override"); }
                    ImGui::TableSetColumnIndex(3);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (double W; EditNumber("##w", L.m_Weight, W, 2)) SetLayer(i, "Weight", F(W), F(L.m_Weight));
                    ImGui::TableSetColumnIndex(4);
                    {
                        const bool bSolo = m_iSolo == i;
                        if (bSolo) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.6f, 0.1f, 1.0f));
                        if (ImGui::SmallButton("S")) m_iSolo = bSolo ? -1 : i;
                        if (bSolo) ImGui::PopStyleColor();
                        if (ImGui::IsItemHovered()) xeditor::hint::Text("Solo: see this layer alone on the clip (the preview only: never saved, never in the build)");
                        ImGui::SameLine();
                    }
                    ImGui::BeginDisabled(i == n - 1); if (ImGui::SmallButton("Up")) { xeditor::Run(m_Undo, std::format("ListOp -Path {} -Op Move -Index {} -ToIndex {}", xeditor::Quote(LayersPath()), i, i + 1)); m_iLayer = i + 1; } ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::SmallButton("X")) { xeditor::Run(m_Undo, std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayersPath()), i)); if (m_iLayer >= i) --m_iLayer; }
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("Delete this layer (undoable)");
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            if (!n) { ImGui::TextDisabled("No layers: this clip compiles exactly as imported."); return; }
            if (m_iLayer < 0 || m_iLayer >= n) m_iLayer = n - 1;

            // the selected layer's details
            const auto& L = pOv->m_Layers[m_iLayer];
            ImGui::Separator();
            ImGui::Text("Layer %d: %s:%s", m_iLayer, xstrtool::To(std::filesystem::path(L.m_SourceKey).filename().wstring()).c_str(), L.m_SourceClip.c_str());
            { bool R = L.m_bRotation; if (ImGui::Checkbox("Rotations", &R)) SetLayer(m_iLayer, "Rotation", R ? "true" : "false", L.m_bRotation ? "true" : "false"); }
            ImGui::SameLine(); { bool P = L.m_bPosition; if (ImGui::Checkbox("Positions", &P)) SetLayer(m_iLayer, "Position", P ? "true" : "false", L.m_bPosition ? "true" : "false"); }
            if (ImGui::IsItemHovered()) xeditor::hint::Text("The channels the layer brings. The root's position (its travel) is never taken from a layer.");
            {
                int Sp = int(L.m_Space); ImGui::SetNextItemWidth(150.0f);
                if (ImGui::Combo("Rotation space", &Sp, "Local\0Skeleton model\0")) SetLayer(m_iLayer, "Space", Sp ? "Skeleton model" : "Local", L.m_Space == xanim_package_desc::layer_space::SKELETON_MODEL ? "Skeleton model" : "Local");
                if (ImGui::IsItemHovered()) xeditor::hint::Text("Override rotations. Local: each bone keeps its pose relative to its parent (a masked arm follows the body below).\nSkeleton model: relative to the character, so a masked arm keeps the layer's orientation whatever the spine below does\n(not a world lock; additive layers are always local).");
            }
            auto FrameField = [&](const char* pLabel, const char* pField, std::int64_t Value)        // shown in frames, stored in ticks (-1 stays -1)
            {
                ImGui::SetNextItemWidth(90.0f);
                if (double V; EditNumber(pLabel, Value < 0 ? -1.0 : double(TicksToFrame(Value)), V, 0))
                    SetLayer(m_iLayer, pField, std::to_string(V < 0 ? -1 : FrameToTicks(int(V))), std::to_string(Value));
            };
            FrameField("Start", "Start", L.m_Start); ImGui::SameLine(); FrameField("End (-1: clip end)", "End", L.m_End);
            FrameField("Trim in", "TrimIn", L.m_TrimIn); ImGui::SameLine(); FrameField("Trim out (-1: source end)", "TrimOut", L.m_TrimOut);
            ImGui::TextDisabled("(frames at %d fps)", m_LayerComposedFPS);
            ImGui::SetNextItemWidth(90.0f);
            if (double R; EditNumber("Rate", L.m_Rate, R, 1)) SetLayer(m_iLayer, "Rate", F(std::max(0.0, R)), F(L.m_Rate));
            ImGui::SameLine(); { bool V = L.m_bReverse; if (ImGui::Checkbox("Reverse", &V)) SetLayer(m_iLayer, "Reverse", V ? "true" : "false", L.m_bReverse ? "true" : "false"); }

            // weight keys
            ImGui::Separator();
            ImGui::Text("Weight keys (%d)", int(L.m_WeightKeys.size()));
            ImGui::SameLine();
            if (ImGui::SmallButton("Key at playhead"))
            {
                const int k = int(L.m_WeightKeys.size());
                SetLayer(m_iLayer, "WeightKeys[]", std::to_string(k + 1), std::to_string(k));
                SetLayer(m_iLayer, std::format("WeightKeys[G:{}]/Tick", k).c_str(), std::to_string(xanim_package_layers::ToTick(m_TimeSeconds)), "0");
                SetLayer(m_iLayer, std::format("WeightKeys[G:{}]/Value", k).c_str(), F(L.m_Weight), "1");
            }
            for (int k = 0; k < int(L.m_WeightKeys.size()); ++k)
            {
                const auto& K = L.m_WeightKeys[k];
                ImGui::PushID(1000 + k);
                ImGui::Text("%.2fs", xanimation::TicksToSeconds(K.m_Tick)); ImGui::SameLine();
                ImGui::SetNextItemWidth(120.0f);
                if (double V; EditNumber("##kv", K.m_Value, V, 2)) SetLayer(m_iLayer, std::format("WeightKeys[G:{}]/Value", k).c_str(), F(V), F(K.m_Value));
                ImGui::SameLine(); if (ImGui::SmallButton("X")) xeditor::Run(m_Undo, std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(m_iLayer, "WeightKeys")), k));
                ImGui::PopID();
            }

            // mask entries
            ImGui::Separator();
            ImGui::Text("Mask (%d entries)", int(L.m_Mask.size()));
            if (L.m_Mask.empty()) ImGui::TextDisabled("Empty: the layer touches nothing. Tick 'Edit mask' and click bones.");
            for (int e = 0; e < int(L.m_Mask.size()); ++e)
            {
                const auto& E = L.m_Mask[e];
                ImGui::PushID(2000 + e);
                ImGui::Text("%s%s", E.m_Bone.c_str(), E.m_bInherit ? " (+branch)" : ""); ImGui::SameLine();
                ImGui::SetNextItemWidth(90.0f);
                if (double V; EditNumber("##mv", E.m_Value, V, 2)) SetLayer(m_iLayer, std::format("Mask[G:{}]/Value", e).c_str(), F(V), F(E.m_Value));
                ImGui::SameLine(); ImGui::SetNextItemWidth(60.0f);
                if (double D; EditNumber("depth", E.m_BlendDepth, D, 0)) SetLayer(m_iLayer, std::format("Mask[G:{}]/BlendDepth", e).c_str(), std::to_string(std::max(0, int(D))), std::to_string(E.m_BlendDepth));
                if (ImGui::IsItemHovered()) xeditor::hint::Text("Blend depth: 0 = the whole branch at the value; N = it ramps in over N bones down the branch");
                ImGui::SameLine(); if (ImGui::SmallButton("X")) xeditor::Run(m_Undo, std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(m_iLayer, "Mask")), e));
                ImGui::PopID();
            }

            // the live isolation report
            if (!m_LayerComposed.empty())
            {
                ImGui::Separator();
                ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
                for (const auto& R : m_LayerReport.m_Layers) ImGui::TextDisabled("'%s': %d bones in its mask, %zu bone-frames written (outside its mask: %zu)", R.m_Name.c_str(), R.m_nMaskBones, R.m_Written, R.m_WrittenOutside);
                const bool bLeak = m_LayerReport.m_ChangedOutside > 0;
                ImGui::TextColored(bLeak ? ImVec4(1.0f, 0.45f, 0.45f, 1.0f) : ImVec4(0.5f, 0.85f, 0.5f, 1.0f), "Outside every mask: %zu bone-frames changed; root travel change %.4f m", m_LayerReport.m_ChangedOutside, m_LayerReport.m_MaxRootMove);
                ImGui::TextDisabled("Composed in %.2f ms%s", m_LayerComposeMs, m_iSolo >= 0 ? "  (SOLO: one layer auditioned; the build uses every enabled layer)" : "");
                ImGui::PopTextWrapPos();
            }
        }

        //----------------------------------------------------------------------------------------
        // Kimodo: text -> preview -> Accept (asset + descriptor entry, saved) or Discard
        //----------------------------------------------------------------------------------------

        std::filesystem::path ProjectPath() const noexcept { return std::filesystem::path(m_Document.m_TempDir).parent_path().parent_path(); }    // <project>\Cache\Temp

        // Why nothing can be generated (nullptr: ready)
        const char* KimodoWhyNot() noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return "the descriptor is not loaded";
            if (pDesc->m_SkeletonRef.empty()) return "set this package's SkeletonRef first";
            if (pDesc->m_Kimodo.m_Retarget.empty()) return "set Kimodo/Retarget in the Description panel: a Retarget from Kimodo's SOMA 77 skeleton (KimodoSOMA77) to this package's skeleton";
            if (pDesc->m_Kimodo.m_Folder.empty()) return "set Kimodo/Folder in the Description panel: the asset folder accepted clips go to";
            return nullptr;
        }

        // The Retarget's Source skeleton (SOMA 77): read from the Retarget's descriptor, like the compiler does
        bool KimodoResolveSkeleton(std::string& Error) noexcept
        {
            auto* pDesc = Desc();
            const std::uint64_t Key = pDesc->m_Kimodo.m_Retarget.m_Instance.m_Value;
            const auto Path = ProjectPath() / std::format(L"Descriptors/Retarget/{:02X}/{:02X}/{:X}.desc/Descriptor.txt", Key & 0xff, (Key & 0xff00) >> 8, Key);
            xretarget_desc::descriptor R;
            xproperty::settings::context Context{};
            if (auto Err = R.Serialize(true, Path.wstring(), Context); Err || R.m_Source.empty()) { Error = "the Kimodo Retarget could not be read (is it saved and are its skeletons compiled?)"; return false; }
            if (R.m_Destination.m_Instance.m_Value != pDesc->m_SkeletonRef.m_Instance.m_Value) { Error = "the Kimodo Retarget's Destination is not this package's skeleton"; return false; }
            if (m_K.m_SkeletonRef.m_Instance.m_Value != R.m_Source.m_Instance.m_Value)
            {
                xresource::g_Mgr.ReleaseRef(m_K.m_SkeletonRef);
                m_K.m_SkeletonRef.m_Instance = R.m_Source.m_Instance;
            }
            if (!xresource::g_Mgr.getResource(m_K.m_SkeletonRef)) { m_K.m_SkeletonRef.clear(); Error = "the Kimodo Retarget's Source skeleton could not be loaded (compile it)"; return false; }
            return true;
        }

        // pVx (set): the root goes straight at (Vx, Vz) m/s facing ahead the whole take (Kimodo's root2d path + global heading on every
        // frame): a text-only "side-step" turned its body ~40 deg over 4 s (plan C72) - a strafe needs the path and the facing stated
        // Smart Primitive step 2: the approach into the selected clip's first frame, generated by Kimodo from a start placement given in the
        // prop's PIVOT frame. Generation space = the start placement (origin, facing +Z); the track goes straight to where the clip's first
        // frame stands (facing along the way, turning into its facing at the end) and that frame is a full-body constraint on the take's last
        // frame. ponytail: model space is taken as Kimodo's raw space / 100 (true for the Kimodo retargets here); a straight path.
        // Smart Primitive v2 step 2, THE GATE: the Kimodo take on preview (an approach) placed at its start (-From, in the prop's pivot frame)
        // against the selected clip (the interaction), measured on OUR skeleton across the join - never on the conditioning track. Each check
        // says PASS/FAIL with the frame. Arrival Stop: the approach must arrive slow. ponytail: the prop is its box (or sphere/capsule bounds).
        std::string InteractionValidate(const std::string& PropName, float Fx, float Fz, float FyawDeg) noexcept
        {
            auto* pDesc = Desc(); if (!pDesc) return "InteractionValidate: nothing loaded";
            if (!m_K.m_bPreview || m_K.m_Preview.m_nFrames < 2) return "InteractionValidate: no approach on preview (PrimitiveApproach or KimodoGenerate first)";
            const xanim_package_desc::preview_prop* pP = nullptr;
            for (const auto& P : pDesc->m_PreviewProps) if (P.m_Name == PropName) pP = &P;
            if (!pP || !pP->m_Bone.empty()) return std::format("InteractionValidate: no standing preview prop '{}'", PropName);
            std::string Err; auto* pCtx = KimodoRetargetCtx(Err); if (!pCtx) return "InteractionValidate: " + Err;
            if (!PoseRig(Err)) return "InteractionValidate: " + Err;
            const std::vector<xmath::transform3>* pF = nullptr; int Fps = 30, n = 0;
            if (!SuggestClipFrames(pF, Fps, n, Err) || n < 2) return "InteractionValidate: " + Err;
            const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size());
            // the approach on our skeleton at the start placement: FromKimodo with the start as Kimodo's frame (cm, raw space = model x 100)
            kimodo_space KS; std::vector<kimodo::soma_pose> SP;
            if (!ToKimodo(*pCtx, std::vector<xmath::transform3>(pF->begin(), pF->begin() + nB), 1, nB, KS, SP, Err)) return "InteractionValidate: " + Err;
            const float Pyaw = pP->m_PivotYaw * 0.017453293f, cP = std::cos(Pyaw), sP = std::sin(Pyaw);
            const float Px = pP->m_Offset.m_X + pP->m_PivotOffset.m_X, Pz = pP->m_Offset.m_Z + pP->m_PivotOffset.m_Z;
            const float Sx = Px + cP * Fx + sP * Fz, Sz = Pz - sP * Fx + cP * Fz, Syaw = Pyaw + FyawDeg * 0.017453293f;
            KS.m_Denorm = xanimation::details::AxisAngle(xmath::fvec3(0, 1, 0), Syaw); KS.m_Norm = KS.m_Denorm.ConjugateCopy(); KS.m_Origin = xmath::fvec3(Sx * 100.0f, 0, Sz * 100.0f);
            const auto App = FromKimodo(*pCtx, m_K.m_Preview, KS, nB);
            const int nA = m_K.m_Preview.m_nFrames;
            // world positions per frame (our skeleton), the hips' heading
            const auto& R = m_PT.m_Rig; xanimation::body_ik FK; FK.Setup(R.m_Par);
            auto World = [&](const xmath::transform3* pT, std::vector<xmath::fvec3>& W, float* pHeading)
            {
                xanimation::pose Q; Q.resize(nB); for (int b = 0; b < nB; ++b) Q.set(b, pT[b]);
                FK.ComputeWorld(Q); W.resize(nB); for (int b = 0; b < nB; ++b) W[b] = FK.WorldPosition(b);
                if (pHeading) { kimodo_space K2; std::vector<kimodo::soma_pose> S2; std::string E2; std::vector<xmath::transform3> One(pT, pT + nB);
                                if (ToKimodo(*pCtx, One, 1, nB, K2, S2, E2)) { const auto Fw = K2.m_Denorm * xmath::fvec3(0, 0, 1); *pHeading = std::atan2(Fw.m_X, Fw.m_Z); } }
            };
            const int iHips = R.Find("Hips"), iLF = R.Find("LeftFoot"), iRF = R.Find("RightFoot");
            if (iHips < 0 || iLF < 0 || iRF < 0) return "InteractionValidate: the hips and feet were not recognized";
            std::vector<xmath::fvec3> Ae, Ae1, Ie, Ie1; float Ha = 0, Hi = 0, Dummy = 0;
            World(&App[std::size_t(nA - 1) * nB], Ae, &Ha); World(&App[std::size_t(nA - 2) * nB], Ae1, &Dummy);
            World(&(*pF)[0], Ie, &Hi); World(&(*pF)[std::size_t(nB)], Ie1, &Dummy);
            auto Flat = [](xmath::fvec3 v) { v.m_Y = 0; return v; };
            const float dRoot = Flat(Ae[iHips] - Ie[iHips]).Length() * 100.0f;
            float dYaw = std::abs(Ha - Hi) * 57.29578f; if (dYaw > 180) dYaw = 360 - dYaw;
            const float vA = Flat(Ae[iHips] - Ae1[iHips]).Length() * 30.0f, vI = Flat(Ie1[iHips] - Ie[iHips]).Length() * float(Fps);
            const float dLF = (Ae[iLF] - Ie[iLF]).Length() * 100.0f, dRF = (Ae[iRF] - Ie[iRF]).Length() * 100.0f;
            // the prop's volume: before the join no bone may be inside it (its box half extents, or a sphere's/capsule's bounds)
            const xmath::fvec3 Half = pP->m_Shape == xanim_package_desc::prop_shape::BOX ? pP->m_Size : xmath::fvec3(pP->m_Size.m_X, pP->m_Shape == xanim_package_desc::prop_shape::CAPSULE ? pP->m_Size.m_Y + pP->m_Size.m_X : pP->m_Size.m_X, pP->m_Size.m_X);
            int FirstIn = -1, BoneIn = -1;
            for (int f = 0; f < nA && FirstIn < 0; ++f)
            {
                std::vector<xmath::fvec3> W; World(&App[std::size_t(f) * nB], W, nullptr);
                for (int b = 0; b < nB; ++b) { const auto d = W[b] - pP->m_Offset; if (std::abs(d.m_X) < Half.m_X && std::abs(d.m_Y) < Half.m_Y && std::abs(d.m_Z) < Half.m_Z) { FirstIn = f; BoneIn = b; break; } }
            }
            int nFail = 0; std::string Out;
            auto Row = [&](bool bOk, const std::string& T) { nFail += !bOk; Out += std::format("  {} {}\n", bOk ? "PASS" : "FAIL", T); };
            Row(dRoot <= 5.0f, std::format("alignment: the root {:.1f} cm from the interaction's first frame (5)", dRoot));
            Row(dYaw <= 10.0f, std::format("alignment: heading {:.1f} deg off (10)", dYaw));
            Row(vA <= 0.5f && std::abs(vA - vI) <= 0.4f, std::format("continuity (arrival Stop): the approach ends at {:.2f} m/s, the interaction starts at {:.2f} (end <= 0.5, difference <= 0.4)", vA, vI));
            Row(dLF <= 5.0f && dRF <= 5.0f, std::format("contact: the feet {:.1f} / {:.1f} cm from where the interaction has them (5)", dLF, dRF));
            Row(FirstIn < 0, FirstIn < 0 ? std::string("clearance: no bone inside the prop during the approach") : std::format("clearance: {} inside the prop at frame {} of {}", R.Name(BoneIn), FirstIn, nA));
            return std::format("InteractionValidate: {} - entry ({:.2f}, {:.2f}, {:.0f} deg) of '{}', the approach's {} frames against the selected clip\n{}", nFail ? std::format("FAIL ({})", nFail) : std::string("PASS"), Fx, Fz, FyawDeg, PropName, nA, Out);
        }

        // publish an entry: only an approach that PASSES the gate now; the take is accepted (KimodoAccept) and the entry recorded on the
        // interaction (made on first use: the selected clip, arrival Stop) - one undo step
        std::string InteractionAccept(const std::string& IName, const std::string& PropName, float Fx, float Fz, float FyawDeg) noexcept
        {
            auto* pOv = SelectedOv(); if (!pOv) return "InteractionAccept: select the interaction's clip first";
            const auto V = InteractionValidate(PropName, Fx, Fz, FyawDeg);
            if (V.find(": PASS") == std::string::npos) return "InteractionAccept: refused - the approach does not pass the gate:\n" + V;
            const auto Clip = pOv->m_Name.empty() ? pOv->m_OriginalName : pOv->m_Name; const auto RM = pOv->m_RootMotion; std::string Out;      // (the compiled name: unique; original names repeat across sources)
            // ponytail: two undo steps (the entry, then the take's import). The entry is recorded FIRST: KimodoAccept saves and starts a
            // compile (the 0xc0000409 crash first blamed on that was a long string value in the snapshot: C135)
            const std::string Planned = std::format("{}_{}_entry", IName, PropName);
            (void)DirectOneStep(std::format("Entry of {}", IName), [&](desc& D) -> std::string
            {
                xanim_package_desc::interaction* pI = nullptr; for (auto& I : D.m_Interactions) if (I.m_Name == IName && I.m_Prop == PropName) pI = &I;
                if (!pI) { D.m_Interactions.push_back({}); pI = &D.m_Interactions.back(); pI->m_Name = IName; pI->m_Prop = PropName; pI->m_Clip = Clip; }
                auto OneLine = [](std::string t) { for (auto& c : t) if (!(std::isalnum(static_cast<unsigned char>(c)) || std::strchr(" .,:()+-/_|%=<>", c))) c = ' '; return t; };     // (a snapshot value in plain characters)
                pI->m_Entries.push_back({ Fx, Fz, FyawDeg, Planned, OneLine(V).substr(0, 120), false });      // (short: the property snapshot formats a value into a fixed buffer - a 600-character report killed the editor in vsprintf_s; ponytail: the full report is the gate's reply)
                Out = std::format("InteractionAccept: entry {} of '{}' on '{}' ({:.2f}, {:.2f}, {:.0f} deg) accepted (take {})", pI->m_Entries.size(), IName, PropName, Fx, Fz, FyawDeg, Planned);
                return {};
            });
            const auto A = KimodoAccept(Planned, RM == xanim_package::root_motion_mode::NONE ? xanim_package::root_motion_mode::XZ_ONLY : RM);
            if (A.find("saved") == std::string::npos) return "InteractionAccept: the entry is recorded but the take was not saved: " + A;
            Out += std::format(" - {}", A);
            return Out.empty() ? "InteractionAccept: the entry was not recorded" : Out;
        }
        std::string InteractionList() noexcept
        {
            auto* pD = Desc(); if (!pD) return "InteractionList: nothing loaded";
            std::string Out = std::format("InteractionList: {} interaction(s)\n", pD->m_Interactions.size());
            for (const auto& I : pD->m_Interactions)
            {
                Out += std::format("  {} on '{}' clip '{}' arrival {}: {} entr(ies)\n", I.m_Name, I.m_Prop, I.m_Clip, I.m_Arrival, I.m_Entries.size());
                for (std::size_t e = 0; e < I.m_Entries.size(); ++e) Out += std::format("    {}: from ({:.2f}, {:.2f}, {:.0f} deg){}\n", e + 1, I.m_Entries[e].m_X, I.m_Entries[e].m_Z, I.m_Entries[e].m_Yaw, I.m_Entries[e].m_bRevalidate ? " NEEDS REVALIDATION" : "");
            }
            return Out;
        }

        std::string PrimitiveApproach(const std::string& PropName, float Fx, float Fz, float FyawDeg, float Seconds, int Seed, const std::string& Prompt, const std::vector<std::array<float, 4>>* pRoute = nullptr, const std::vector<int>* pSeeds = nullptr) noexcept
        {
            auto* pDesc = Desc(); if (!pDesc) return "PrimitiveApproach: nothing loaded";
            const xanim_package_desc::preview_prop* pP = nullptr;
            for (const auto& P : pDesc->m_PreviewProps) if (P.m_Name == PropName) pP = &P;
            if (!pP) return std::format("PrimitiveApproach: no preview prop '{}'", PropName);
            if (!pP->m_Bone.empty()) return "PrimitiveApproach: the prop is held by a bone; a primitive's prop stands in the scene";
            if (pP->m_BoxHalf.m_X > 0 && pP->m_BoxHalf.m_Z > 0 && (std::abs(Fx - pP->m_BoxCenter.m_X) > pP->m_BoxHalf.m_X || std::abs(Fz - pP->m_BoxCenter.m_Z) > pP->m_BoxHalf.m_Z))
                return std::format("PrimitiveApproach: ({:.2f}, {:.2f}) is outside the interaction box (centre {:.2f} {:.2f}, half {:.2f} {:.2f}): start inside it", Fx, Fz, pP->m_BoxCenter.m_X, pP->m_BoxCenter.m_Z, pP->m_BoxHalf.m_X, pP->m_BoxHalf.m_Z);
            std::string Err; auto* pCtx = KimodoRetargetCtx(Err); if (!pCtx) return "PrimitiveApproach: " + Err;
            const std::vector<xmath::transform3>* pF = nullptr; int Fps = 30, n = 0;
            if (!SuggestClipFrames(pF, Fps, n, Err)) return "PrimitiveApproach: " + Err;
            const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size());
            const std::vector<xmath::transform3> F0(pF->begin(), pF->begin() + nB);
            kimodo_space KS; std::vector<kimodo::soma_pose> SP;
            if (!ToKimodo(*pCtx, F0, 1, nB, KS, SP, Err)) return "PrimitiveApproach: " + Err;
            const auto Fw = KS.m_Denorm * xmath::fvec3(0, 0, 1);
            const float Eyaw = std::atan2(Fw.m_X, Fw.m_Z), Ex = KS.m_Origin.m_X * 0.01f, Ez = KS.m_Origin.m_Z * 0.01f;      // (where the clip starts: metres, radians)
            const float Pyaw = pP->m_PivotYaw * 0.017453293f, cP = std::cos(Pyaw), sP = std::sin(Pyaw);
            const float Px = pP->m_Offset.m_X + pP->m_PivotOffset.m_X, Pz = pP->m_Offset.m_Z + pP->m_PivotOffset.m_Z;
            const float Sx = Px + cP * Fx + sP * Fz, Sz = Pz - sP * Fx + cP * Fz, Syaw = Pyaw + FyawDeg * 0.017453293f;   // (RotY: x' = x cos + z sin, z' = -x sin + z cos)
            const float cS = std::cos(-Syaw), sS = std::sin(-Syaw), Dx = cS * (Ex - Sx) + sS * (Ez - Sz), Dz = -sS * (Ex - Sx) + cS * (Ez - Sz);
            auto Wrap = [](float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; };
            const float Ryaw = Wrap(Eyaw - Syaw), Dist = std::sqrt(Dx * Dx + Dz * Dz);
            if (Seconds <= 0) Seconds = std::clamp(Dist / 1.0f + 0.6f, 1.0f, 10.0f);
            const float Way = Dist > 0.3f ? std::atan2(Dx, Dz) : Ryaw;     // (facing along the way; a short step just turns)
            const float D2R = 57.29578f;
            // arrival Stop (v2, the gate's continuity check): the root is at the entry from 75 % of the take and stays, turned to its heading -
            // the take settles instead of arriving at walking speed. -Route: rows "t x z yaw" in the START's frame (walk past, turn, back up),
            // its last row moved onto the entry
            std::vector<std::array<float, 4>> Tk{ { 0, 0, 0, 0 }, { 0.2f * Seconds, 0.2f * Dx, 0.2f * Dz, Wrap(Way) * D2R }, { 0.6f * Seconds, 0.85f * Dx, 0.85f * Dz, Wrap(Way) * D2R }, { 0.75f * Seconds, Dx, Dz, Ryaw * D2R }, { Seconds, Dx, Dz, Ryaw * D2R } };
            if (pRoute && pRoute->size() >= 2) { Tk = *pRoute; Seconds = Tk.back()[0] + 0.5f; Tk.push_back({ Seconds, Dx, Dz, Ryaw * D2R }); Tk[Tk.size() - 2] = { Tk[Tk.size() - 2][0], Dx, Dz, Ryaw * D2R }; }
            // the clip's first frame where the take ends: Kimodo's normalized pose turned by Ryaw and moved to (Dx, Dz)
            const auto R = xanimation::details::AxisAngle(xmath::fvec3(0, 1, 0), Ryaw);
            auto E = SP[0];
            {
                const xmath::fvec3 V(E.m_Rot[0][0], E.m_Rot[0][1], E.m_Rot[0][2]); const float a = V.Length();
                const auto Q = a > 1e-8f ? xanimation::details::AxisAngle(V * (1.0f / a), a) : xmath::fquat::fromIdentity();
                const auto L = xanimation::details::LogQ((R * Q).NormalizeSafeCopy()); E.m_Rot[0][0] = L.m_X; E.m_Rot[0][1] = L.m_Y; E.m_Rot[0][2] = L.m_Z;
                const auto Rp = R * xmath::fvec3(E.m_Root[0], E.m_Root[1], E.m_Root[2]); E.m_Root[0] = Rp.m_X + Dx; E.m_Root[1] = Rp.m_Y; E.m_Root[2] = Rp.m_Z + Dz;
            }
            const int N = std::max(2, int(std::lround(Seconds * 30.0f)));
            std::vector<kimodo::constraint_set> Extra{ { "fullbody", { N - 1 }, { E }, { { E.m_Root[0], E.m_Root[2] } } } };
            if (pSeeds && !pSeeds->empty())        // CANDIDATES: each generated, put on preview and through the gate; the best stays on preview
            {
                struct cand { int m_Seed; int m_nFail; std::wstring m_Bvh; std::string m_Report; };
                std::vector<cand> C;
                for (const int Sd : *pSeeds)
                {
                    const auto G = KimodoGenerate(Prompt, Seconds, Sd, nullptr, 0, nullptr, &Tk, &Extra);
                    if (!G.ends_with("started")) { C.push_back({ Sd, 99, {}, G }); continue; }
                    bool Ok = false; std::string Msg; while (!m_K.m_Job.Poll(Ok, Msg)) Sleep(50);
                    if (!Ok) { C.push_back({ Sd, 99, {}, "the generation failed: " + Msg.substr(Msg.size() > 300 ? Msg.size() - 300 : 0) }); continue; }
                    KimodoShowBvh(m_K.m_Job.m_Bvh);
                    const auto V = InteractionValidate(PropName, Fx, Fz, FyawDeg);
                    const auto At = V.find("FAIL ("); C.push_back({ Sd, At == std::string::npos ? (V.find(": PASS") != std::string::npos ? 0 : 99) : std::atoi(V.c_str() + At + 6), m_K.m_Job.m_Bvh, V });
                }
                std::stable_sort(C.begin(), C.end(), [](const cand& a, const cand& b) { return a.m_nFail < b.m_nFail; });
                std::string Out = std::format("PrimitiveApproach: {} candidate(s) from ({:.2f}, {:.2f}, {:.0f} deg) of '{}', ranked by the gate (failed checks first last); the best is on preview (KimodoAccept keeps it)\n", C.size(), Fx, Fz, FyawDeg, PropName);
                for (const auto& c : C) Out += std::format("--- seed {}: {} failed check(s)\n{}\n", c.m_Seed, c.m_nFail, c.m_Report);
                if (!C.empty() && !C[0].m_Bvh.empty()) KimodoShowBvh(C[0].m_Bvh);
                return Out;
            }
            const auto Out = KimodoGenerate(Prompt, Seconds, Seed, nullptr, 0, nullptr, &Tk, &Extra);
            return std::format("PrimitiveApproach: from ({:.2f}, {:.2f}, {:.0f} deg) in the pivot frame of '{}': {:.2f} m to the clip's first frame, turning {:.0f} deg, {:.2f} s; the take must end at root {:.3f} {:.3f} {:.3f} (Kimodo space, m) - {}",
                               Fx, Fz, FyawDeg, PropName, Dist, Ryaw * D2R, Seconds, E.m_Root[0], E.m_Root[1], E.m_Root[2], Out);
        }

        std::string KimodoGenerate(const std::string& Prompt, float Seconds, int Seed, const float* pVx = nullptr, float Vz = 0, const float* pGoal = nullptr, const std::vector<std::array<float, 4>>* pTrack = nullptr, const std::vector<kimodo::constraint_set>* pExtra = nullptr, bool bLoop = false) noexcept
        {
            if (auto* pWhy = KimodoWhyNot()) return std::string("KimodoGenerate: ") + pWhy;
            if (m_K.m_Job.m_bRunning) return "KimodoGenerate: a generation is already running";
            const auto Exe = kimodo::FindExe();
            if (Exe.empty()) return "KimodoGenerate: xkimodo.exe not found (build dependencies/xKimodo, or set XKIMODO_EXE)";
            std::string Err;
            if (!KimodoResolveSkeleton(Err)) return "KimodoGenerate: " + Err;
            Seconds = std::clamp(Seconds, 0.5f, 60.0f);
            if (pVx || pGoal || (pTrack && !pTrack->empty()))
            {
                static int s_Count = 0;
                std::filesystem::create_directories(m_Document.m_TempDir);
                const auto Stem = std::format(L"{}\\kimodo_path_{}_{}", m_Document.m_TempDir, GetCurrentProcessId(), ++s_Count);
                const int N = std::max(2, int(std::lround(Seconds * 30.0f))) + (bLoop && pVx ? 1 : 0);     // (-Loop: one more frame - the next pass's second, for the velocity across the seam)
                kimodo::constraint_set Path{ "root2d", {}, {}, {} };
                for (int f = 0; f < N; ++f)
                {
                    const float t = float(f) / 30.0f;
                    if (pTrack && !pTrack->empty())       // (C132: path AND facing per frame, interpolated between the rows; past the ends: held)
                    {
                        const auto& Tk = *pTrack; std::size_t k = 0; while (k + 2 < Tk.size() && Tk[k + 1][0] <= t) ++k;
                        const auto& A = Tk[k]; const auto& B = Tk[std::min(k + 1, Tk.size() - 1)];
                        const float u = B[0] > A[0] ? std::clamp((t - A[0]) / (B[0] - A[0]), 0.0f, 1.0f) : 0.0f;
                        const float Yaw = (A[3] + (B[3] - A[3]) * u) * 0.017453293f;
                        Path.m_Frames.push_back(f); Path.m_Smooth.push_back({ A[1] + (B[1] - A[1]) * u, A[2] + (B[2] - A[2]) * u }); Path.m_Heading.push_back({ std::cos(Yaw), std::sin(Yaw) });
                        continue;
                    }
                    if (pGoal)          // (the goal: pinned at the start until from, at (x, z) from to; free in between - the motion decides the step)
                    {
                        if (t <= pGoal[2]) { Path.m_Frames.push_back(f); Path.m_Smooth.push_back({ 0.0f, 0.0f }); Path.m_Heading.push_back({ 1.0f, 0.0f }); }
                        else if (t >= pGoal[3]) { Path.m_Frames.push_back(f); Path.m_Smooth.push_back({ pGoal[0], pGoal[1] }); Path.m_Heading.push_back({ 1.0f, 0.0f }); }
                        continue;
                    }
                    Path.m_Frames.push_back(f); Path.m_Smooth.push_back({ *pVx * t, Vz * t }); Path.m_Heading.push_back({ 1.0f, 0.0f });      // (heading 0: facing +Z, Kimodo's atan2(dz, -dx) of right - left hip)
                }
                std::vector<kimodo::constraint_set> Sets{ Path }; if (pExtra) Sets.insert(Sets.end(), pExtra->begin(), pExtra->end());
                if (!kimodo::WriteConstraints(Stem + L".json", Sets, Err)) return "KimodoGenerate: " + Err;
                std::wstring P = xstrtool::To(Prompt);
                for (auto& c : P) if (c == L'"' || c == L'\n' || c == L'\r') c = L' ';
                // -Loop (MM-23: very slow walks the C127 baker refused): a first take, then the same request again with ITS first frame as
                // a full-body constraint on frame 0 and, moved on by the path over the take, on the last frame - the loop is generated
                // closed (the baker drops that last frame: the next pass's first). Only with a straight -Path (its root advance is known).
                if (bLoop && pVx)
                {
                    const auto Args1 = std::format(L"gen --prompt \"{}\" --frames {} --seed {} --constraints \"{}.json\" --bvh \"{}_pass1.bvh\"", P, N, Seed, Stem, Stem);
                    if (!kimodo::RunBlocking(Exe, Args1, Stem + L"_pass1.log", 300000, Err)) return "KimodoGenerate -Loop (first take): " + Err;
                    kimodo::bvh B; if (!B.Load(Stem + L"_pass1.bvh", Err)) return "KimodoGenerate -Loop: " + Err;
                    // frames 0 and 1 of the first take; frames N-2 and N-1 are them again, moved on by one period (N-2 frames): the pose AND its
                    // velocity close (the C127 baker refused a closed pose with a 58 deg/s jump: it tried to repair the seam and slid a foot)
                    auto Frame = [&](int f)
                    {
                        kimodo::soma_pose P;
                        for (int j = 0; j < 77; ++j)
                        {
                            int k = -1; for (int i = 0; i < B.nJoints(); ++i) if (B.m_Names[i] == kimodo::soma77_names_v[j]) { k = i; break; }
                            if (k < 0) continue;
                            float q[4]; kimodo::MatToQuat(&B.m_Rots[(std::size_t(f) * B.nJoints() + k) * 9], q);
                            const auto L = xanimation::details::LogQ(xmath::fquat(q[0], q[1], q[2], q[3]).NormalizeSafeCopy());
                            P.m_Rot[j][0] = L.m_X; P.m_Rot[j][1] = L.m_Y; P.m_Rot[j][2] = L.m_Z;
                        }
                        for (int a = 0; a < 3; ++a) P.m_Root[a] = B.m_Root[std::size_t(f) * 3 + a];
                        return P;
                    };
                    const auto P0 = Frame(0), Q0 = Frame(1); const float T = float(N - 2) / 30.0f;
                    auto Shift = [&](kimodo::soma_pose P) { P.m_Root[0] += *pVx * T; P.m_Root[2] += Vz * T; return P; };
                    const auto P1 = Shift(P0), Q1 = Shift(Q0);
                    Sets.push_back({ "fullbody", { 0, 1, N - 2, N - 1 }, { P0, Q0, P1, Q1 }, { { P0.m_Root[0], P0.m_Root[2] }, { Q0.m_Root[0], Q0.m_Root[2] }, { P1.m_Root[0], P1.m_Root[2] }, { Q1.m_Root[0], Q1.m_Root[2] } } });
                    if (!kimodo::WriteConstraints(Stem + L".json", Sets, Err)) return "KimodoGenerate: " + Err;
                }
                const auto Args = std::format(L"gen --prompt \"{}\" --frames {} --seed {} --constraints \"{}.json\" --bvh \"{}.bvh\"", P, N, Seed, Stem, Stem);
                if (!m_K.m_Job.StartArgs(Exe, Args, Stem + L".bvh", Stem + L".log", Err)) return "KimodoGenerate: " + Err;
            }
            else if (!m_K.m_Job.Start(Exe, m_Document.m_TempDir, Prompt, Seconds, Seed, Err)) return "KimodoGenerate: " + Err;
            m_K.m_PromptUsed = Prompt; m_K.m_SecondsUsed = Seconds; m_K.m_SeedUsed = Seed;
            m_K.m_VideoFramesPath.clear(); m_K.m_VideoTex.clear();
            m_K.m_Status = "generating..."; m_K.m_bStatusError = false;
            return "KimodoGenerate: started";
        }

        // E42 gate E: a video's main person as the take - xmocap capture (decode, detect + track, keypoints, body features, motion) as the
        // same kind of job, writing the same SOMA77 BVH Kimodo writes; the preview, the retarget and Accept are Kimodo's. Models: XMOCAP_MODELS
        std::string KimodoCapture(const std::string& Video, float Start, float Seconds) noexcept
        {
            if (auto* pWhy = KimodoWhyNot()) return std::string("KimodoCapture: ") + pWhy;
            if (m_K.m_Job.m_bRunning) return "KimodoCapture: a generation is already running";
            const auto Exe = kimodo::FindMocapExe();
            if (Exe.empty()) return "KimodoCapture: xmocap.exe not found (build dependencies/xmocap, or set XMOCAP_EXE)";
            const std::wstring V = xstrtool::To(Video);
            if (!std::filesystem::exists(V)) return "KimodoCapture: no such video: " + Video;
            std::string Err;
            if (!KimodoResolveSkeleton(Err)) return "KimodoCapture: " + Err;
            Seconds = std::clamp(Seconds, 0.5f, 60.0f);
            static int s_Count = 0;
            std::filesystem::create_directories(m_Document.m_TempDir);
            const auto Stem = std::format(L"{}\\xmocap_{}_{}", m_Document.m_TempDir, GetCurrentProcessId(), ++s_Count);
            std::wstring Args = std::format(L"capture --video \"{}\" --start {} --duration {} --bvh \"{}.bvh\" --frames-rgba \"{}.frames\"", V, Start, Seconds, Stem, Stem);
            m_K.m_VideoFramesPath = Stem + L".frames"; m_K.m_VideoTex.clear();
            if (const std::wstring M = xanimation::EnvW(L"XMOCAP_MODELS"); !M.empty()) Args += std::format(L" --models \"{}\"", M);    // (first: the job adds Kimodo's)
            if (!m_K.m_Job.StartArgs(Exe, Args, Stem + L".bvh", Stem + L".log", Err)) return "KimodoCapture: " + Err;
            m_K.m_PromptUsed = "Video " + std::filesystem::path(V).stem().string(); m_K.m_SecondsUsed = Seconds; m_K.m_SeedUsed = 0;
            m_K.m_Status = "capturing the video..."; m_K.m_bStatusError = false;
            return "KimodoCapture: started";
        }

        // a video capture's small frames into textures (one per 30 fps frame): the preview shows the video in sync beside the take
        void KimodoLoadVideoFrames() noexcept
        {
            m_K.m_VideoTex.clear(); m_K.m_VideoW = m_K.m_VideoH = 0;
            if (m_K.m_VideoFramesPath.empty() || !m_pDevice) return;
            std::ifstream f(m_K.m_VideoFramesPath, std::ios::binary);
            std::int32_t hdr[3] = {};
            if (!f.read((char*)hdr, sizeof(hdr)) || hdr[0] <= 0 || hdr[1] <= 0 || hdr[2] <= 0 || hdr[2] > 100000) return;
            std::vector<std::uint8_t> px(std::size_t(hdr[0]) * hdr[1] * 4);
            for (int i = 0; i < hdr[2] && f.read((char*)px.data(), std::streamsize(px.size())); ++i)
            {
                xbitmap Bm; Bm.CreateBitmap(std::uint32_t(hdr[0]), std::uint32_t(hdr[1]));
                std::memcpy(Bm.getMip<xcolori>(0).data(), px.data(), px.size());
                auto T = std::make_unique<xgpu::texture>();
                if (xgpu::tools::bitmap::Create(*T, *m_pDevice, Bm)) break;
                m_K.m_VideoTex.push_back(std::move(T));
            }
            m_K.m_VideoW = hdr[0]; m_K.m_VideoH = hdr[1];
        }

        // Once a frame: a finished generation becomes the preview
        void KimodoPoll() noexcept
        {
            bool Ok = false; std::string Msg;
            if (!m_K.m_Job.Poll(Ok, Msg)) return;
            m_K.m_bStatusError = !Ok;
            if (!Ok && Msg.size() > 600) Msg = "..." + Msg.substr(Msg.size() - 600);     // (the end of the log says why)
            m_K.m_Status = Msg.empty() ? (Ok ? "done" : "the generation failed (no message)") : Msg;
            if (!Ok) return;
            KimodoShowBvh(m_K.m_Job.m_Bvh);
        }
        // a generated BVH becomes the preview (what Accept keeps is m_K.m_Job.m_Bvh)
        void KimodoShowBvh(const std::wstring& Path) noexcept
        {
            m_K.m_Job.m_Bvh = Path;
            kimodo::bvh B; std::string Err;
            if (!B.Load(Path, Err)) { m_K.m_bStatusError = true; m_K.m_Status = "the generated BVH could not be read: " + Err; return; }
            auto* pSkel = m_K.m_SkeletonRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_K.m_SkeletonRef);
            if (!pSkel) { m_K.m_bStatusError = true; m_K.m_Status = "the SOMA skeleton is not loaded"; return; }
            m_K.m_BoneToJoint.assign(pSkel->getBones().size(), -1);
            int Missing = 0;
            for (int j = 0; j < B.nJoints(); ++j)
                if (const int b = pSkel->findBoneIndex(xstrtool::CRC32(B.m_Names[j])); b >= 0) m_K.m_BoneToJoint[b] = j;
            for (int v : m_K.m_BoneToJoint) Missing += v < 0;
            if (Missing) { m_K.m_bStatusError = true; m_K.m_Status = std::format("the SOMA skeleton has {} bones the generated motion does not (is the Retarget's Source Kimodo's skeleton?)", Missing); return; }
            m_K.m_Preview = std::move(B); m_K.m_bPreview = true; m_K.m_Time = 0.0f; m_K.m_bPlaying = true;
            KimodoLoadVideoFrames();
            std::snprintf(m_K.m_Name, sizeof(m_K.m_Name), "%s", kimodo::NameFromPrompt(m_K.m_PromptUsed).c_str());
            m_K.m_RetargetError.clear();
            if (!KimodoRetargetPreview(m_K.m_RetargetError)) m_K.m_Baked.clear();
        }

        // The generated motion moved onto this package's skeleton exactly as the compile will move it (xanim_package_compiler.cpp RetargetRaw):
        // the BVH's joints as the importer reads them (centimetres, OFFSET for the rest, the root's channels absolute), into the Retarget source
        // skeleton's space (its Pre/PostTransform), then baked by the Retarget's retargeter.
        // The package's Kimodo Retarget, read once: its mapping, the retargeter (SOMA -> this skeleton) and the reverse one (this skeleton -> SOMA)
        kimodo_state::retarget_ctx* KimodoRetargetCtx(std::string& Error) noexcept
        {
            auto* pDesc = Desc();
            const std::uint64_t Key = pDesc->m_Kimodo.m_Retarget.m_Instance.m_Value;
            if (!m_K.m_pRetarget || m_K.m_pRetarget->m_Key != Key)
            {
                auto Ctx = std::make_unique<kimodo_state::retarget_ctx>();
                const auto Path = ProjectPath() / std::format(L"Descriptors/Retarget/{:02X}/{:02X}/{:X}.desc/Descriptor.txt", Key & 0xff, (Key & 0xff00) >> 8, Key);
                xproperty::settings::context Context{};
                if (auto Err = Ctx->m_Descriptor.Serialize(true, Path.wstring(), Context); Err) { Error = "the Retarget could not be read"; return nullptr; }
                if (auto Err = xretarget_desc::MakeMapping(Ctx->m_Descriptor, Ctx->m_Mapping); Err) { Error = "the Retarget's mapping could not be made"; return nullptr; }
                Ctx->m_Retargeter.Init(Ctx->m_Mapping.sourceCalibrated(), Ctx->m_Mapping.destinationCalibrated(), Ctx->m_Mapping.m_Auto.m_Map);
                Ctx->m_ReverseMap = xanimation::ReverseMap(Ctx->m_Mapping.m_Auto.m_Map, int(Ctx->m_Descriptor.m_ResolvedSource.m_Bones.size()));
                Ctx->m_Reverse.Init(Ctx->m_Mapping.destinationCalibrated(), Ctx->m_Mapping.sourceCalibrated(), Ctx->m_ReverseMap);
                Ctx->m_Key = Key;
                m_K.m_pRetarget = std::move(Ctx);
            }
            return m_K.m_pRetarget.get();
        }

        bool KimodoRetargetPreview(std::string& Error) noexcept
        {
            if (!KimodoRetargetCtx(Error)) return false;
            auto& Ctx = *m_K.m_pRetarget;
            const auto& Src = Ctx.m_Descriptor.m_ResolvedSource;
            const auto& Dst = Ctx.m_Descriptor.m_ResolvedDestination;
            const int nSrc = int(Src.m_Bones.size()), nDst = int(Dst.m_Bones.size());
            auto* pSkel = xresource::g_Mgr.getResource(m_SkeletonRef);
            if (!pSkel || int(pSkel->getBones().size()) != nDst) { Error = "this package's skeleton is not loaded (compile the package once)"; return false; }

            const auto& B = m_K.m_Preview;
            std::vector<int> SrcToJoint(nSrc, -1);
            for (int s = 0; s < nSrc; ++s)
                for (int j = 0; j < B.nJoints(); ++j) if (B.m_Names[j] == Src.m_Bones[s].m_Name) { SrcToJoint[s] = j; break; }
            int iRoot = -1;
            for (int s = 0; s < nSrc; ++s) if (Src.m_Bones[s].m_iParent < 0) { iRoot = s; break; }
            if (iRoot < 0 || SrcToJoint[iRoot] < 0) { Error = "the Retarget's Source skeleton is not Kimodo's (no Hips)"; return false; }

            const int nFrames = B.m_nFrames;
            std::vector<xmath::transform3> Frames(std::size_t(nFrames) * nSrc);
            for (int f = 0; f < nFrames; ++f)
                for (int s = 0; s < nSrc; ++s)
                {
                    auto& T = Frames[std::size_t(f) * nSrc + s];
                    const auto& SB = Src.m_Bones[s];
                    const int j = SrcToJoint[s];
                    if (j < 0) { T = xmath::transform3{ .m_Scale = SB.m_RestScale, .m_Rotation = xmath::fquat(SB.m_RestRotX, SB.m_RestRotY, SB.m_RestRotZ, SB.m_RestRotW), .m_Position = SB.m_RestPosition }; continue; }
                    float q[4]; kimodo::MatToQuat(&B.m_Rots[(std::size_t(f) * B.nJoints() + j) * 9], q);
                    const float* p = (B.m_Parents[j] < 0 && B.m_bRootChannels) ? &B.m_Root[f * 3] : &B.m_Offsets[j * 3];
                    T = xmath::transform3{ .m_Scale = xmath::fvec3(1, 1, 1), .m_Rotation = xmath::fquat(q[0], q[1], q[2], q[3]), .m_Position = xmath::fvec3(p[0] * 100.0f, p[1] * 100.0f, p[2] * 100.0f) };
                }
            auto Corr = [](const xmath::fvec3& S, const xmath::fvec3& R, const xmath::fvec3& T) { xanimation::root_correction C; C.m_Scale = S; C.m_RotationDeg = R; C.m_Translation = T; return C; };
            xanimation::ToSkeletonSpace(Frames, nSrc, iRoot
                , Corr(Src.m_PostTransformScale, Src.m_PostTransformRotationDeg, Src.m_PostTransformTranslation)
                , Corr(Src.m_PreTransformScale,  Src.m_PreTransformRotationDeg,  Src.m_PreTransformTranslation));
            m_K.m_Baked = xanimation::BakeFrames(Ctx.m_Retargeter, xanimation::clip_view{ Frames, nSrc, nFrames, int(std::lround(1.0f / B.m_FrameTime)), false }, nDst);
            m_K.m_nDst = nDst;
            return true;
        }

        void KimodoEvaluateRetargeted() noexcept
        {
            auto* pSkel = xresource::g_Mgr.getResource(m_SkeletonRef);
            if (!pSkel) return;
            const auto Bones = pSkel->getBones();
            const int f = std::clamp(int(m_K.m_Time / m_K.m_Preview.m_FrameTime), 0, m_K.m_Preview.m_nFrames - 1);
            m_K.m_DstWorlds.resize(Bones.size()); m_K.m_DstBones.resize(Bones.size());
            for (int i = 0; i < int(Bones.size()); ++i)
            {
                const auto LocalMat = m_K.m_Baked[std::size_t(f) * m_K.m_nDst + i].toMatrix();
                m_K.m_DstWorlds[i] = Bones[i].m_iParent < 0 ? LocalMat : m_K.m_DstWorlds[Bones[i].m_iParent] * LocalMat;
                m_K.m_DstBones[i].m_Position = m_K.m_DstWorlds[i].ExtractPosition();
                m_K.m_DstBones[i].m_Right    = m_K.m_DstWorlds[i].Right();
                m_K.m_DstBones[i].m_Up       = m_K.m_DstWorlds[i].Up();
            }
        }

        void KimodoEvaluate() noexcept
        {
            auto& P = m_K.m_Preview;
            const int f = std::clamp(int(m_K.m_Time / P.m_FrameTime), 0, P.m_nFrames - 1);
            P.Pose(f, m_K.m_Pos, m_K.m_World);
            m_K.m_Bones.resize(m_K.m_BoneToJoint.size());
            for (std::size_t b = 0; b < m_K.m_Bones.size(); ++b)
            {
                const int j = m_K.m_BoneToJoint[b];
                const float* p = &m_K.m_Pos[j * 3]; const float* R = &m_K.m_World[j * 9];
                m_K.m_Bones[b].m_Position = xmath::fvec3(p[0], p[1], p[2]);
                m_K.m_Bones[b].m_Right    = xmath::fvec3(R[0], R[3], R[6]);
                m_K.m_Bones[b].m_Up       = xmath::fvec3(R[1], R[4], R[7]);
            }
        }

        //----------------------------------------------------------------------------------------
        // Suggest Pose (posing v2 step S): the handles (one moved, some pinned) at a key -> a Kimodo window around it with the key's hands and feet
        // as end-effector constraints, two sparse full-body anchors from the clip and the clip's root path -> Kimodo's pose at the key, brought
        // back to this skeleton and corrected by body_ik (pins exact, the moved handle as a goal, the skeleton's joint limits) -> a CANDIDATE with
        // its report. Rotation only: Pose layer keys do not carry the hips' translation, so the clip's translation is kept.
        //----------------------------------------------------------------------------------------

        std::string SuggestSignature() noexcept
        {
            auto* pOv = SelectedOv();
            return pOv ? std::format("{}:{}:{}", m_iSelectedSource, m_iSelectedDescriptorClip, LayerSignature(*pOv)) : std::string{};
        }

        // The selected clip as the authoring stack has it: its live composition, or its source frames when it has no layer on
        bool SuggestClipFrames(const std::vector<xmath::transform3>*& pFrames, int& FPS, int& nFrames, std::string& Error) noexcept
        {
            auto* pOv = SelectedOv(); auto* pS = SelectedSource();
            if (!pOv || !pS) { Error = "select a clip first (SelectClip)"; return false; }
            UpdateLiveLayers();
            if (!m_LayerError.empty() && m_LayerComposed.empty() && std::any_of(pOv->m_Layers.begin(), pOv->m_Layers.end(), [](const auto& L) { return L.m_bEnabled; })) { Error = m_LayerError; return false; }
            if (!m_LayerComposed.empty()) { pFrames = &m_LayerComposed; FPS = m_LayerComposedFPS; nFrames = m_LayerComposedFrames; return true; }
            const auto* pBase = FindLayerSource(pS->key(), pOv->m_OriginalName);
            if (!pBase) { Error = m_LayerSources.empty() ? "no layer sources yet: compile the package once" : "this clip is not in the layer sources: compile the package"; return false; }
            pFrames = &pBase->m_Frames; FPS = std::max(1, pBase->m_FPS); nFrames = pBase->m_nFrames;
            return true;
        }

        static std::vector<xmath::transform3> SamplePose(const std::vector<xmath::transform3>& Frames, int FPS, int nFrames, int nB, double Seconds) noexcept
        {
            const double FT = std::clamp(Seconds * FPS, 0.0, double(std::max(0, nFrames - 1)));
            const int A = int(FT), B = std::min(A + 1, nFrames - 1);
            const float T = float(FT - A);
            std::vector<xmath::transform3> P(nB);
            for (int i = 0; i < nB; ++i) P[i] = xmath::transform3::fromBlend(Frames[std::size_t(A) * nB + i], Frames[std::size_t(B) * nB + i], T);
            return P;
        }
        // the angle between two rotations: 2 atan2(|v|, |w|) of A * inverse(B), in double (2 acos(|dot|) in float cannot resolve angles under
        // ~0.07 deg: a dot one or two float steps below 1 already reads 0.04-0.07 deg - it made a bit-exact bake look 0.0685 deg off)
        static float AngleDeg(const xmath::fquat& A, const xmath::fquat& B) noexcept
        {
            const double ax = A.m_X, ay = A.m_Y, az = A.m_Z, aw = A.m_W, bx = -B.m_X, by = -B.m_Y, bz = -B.m_Z, bw = B.m_W;
            const double w = aw * bw - ax * bx - ay * by - az * bz;
            const double x = aw * bx + ax * bw + ay * bz - az * by, y = aw * by - ax * bz + ay * bw + az * bx, z = aw * bz + ax * by - ay * bx + az * bw;
            return float(2.0 * std::atan2(std::sqrt(x * x + y * y + z * z), std::abs(w)) * 57.29577951308232);
        }

        // Kimodo's space for a window of this skeleton's frames: the Retarget's links reversed into SOMA 77, the window's first root at the
        // origin facing +Z (Kimodo's generations start there)
        struct kimodo_space
        {
            xmath::fquat                    m_Norm, m_Denorm;
            xmath::fvec3                    m_Origin{ 0, 0, 0 };        // cm (the raw space)
            int                             m_iRoot = -1, m_nSrc = 0;
            xanimation::root_correction     m_Post, m_Pre;
        };
        bool ToKimodo(kimodo_state::retarget_ctx& Ctx, const std::vector<xmath::transform3>& Win, int W, int nB, kimodo_space& KS, std::vector<kimodo::soma_pose>& SP, std::string& Err) noexcept
        {
            const auto& Src = Ctx.m_Descriptor.m_ResolvedSource;
            const int nSrc = int(Src.m_Bones.size()); KS.m_nSrc = nSrc;
            auto Soma = xanimation::BakeFrames(Ctx.m_Reverse, xanimation::clip_view{ Win, nB, W, 30, false }, nSrc);
            KS.m_iRoot = -1;
            for (int s = 0; s < nSrc; ++s) if (Src.m_Bones[s].m_iParent < 0) { KS.m_iRoot = s; break; }
            if (KS.m_iRoot < 0) { Err = "the Retarget's Source skeleton has no root"; return false; }
            const int iRoot = KS.m_iRoot;
            auto Corr = [](const xmath::fvec3& S, const xmath::fvec3& R, const xmath::fvec3& T) { xanimation::root_correction C; C.m_Scale = S; C.m_RotationDeg = R; C.m_Translation = T; return C; };
            KS.m_Post = Corr(Src.m_PostTransformScale, Src.m_PostTransformRotationDeg, Src.m_PostTransformTranslation);
            KS.m_Pre  = Corr(Src.m_PreTransformScale,  Src.m_PreTransformRotationDeg,  Src.m_PreTransformTranslation);
            xanimation::FromSkeletonSpace(Soma, nSrc, iRoot, KS.m_Post, KS.m_Pre);
            const auto& R0 = Soma[iRoot];
            const auto F0 = R0.m_Rotation * xmath::fvec3(0, 0, 1);
            const float Heading = std::atan2(F0.m_X, F0.m_Z);
            KS.m_Norm = xanimation::details::AxisAngle(xmath::fvec3(0, 1, 0), -Heading); KS.m_Denorm = KS.m_Norm.ConjugateCopy();
            KS.m_Origin = xmath::fvec3(R0.m_Position.m_X, 0, R0.m_Position.m_Z);
            std::vector<int> SrcOfJoint(77, -1);
            for (int j = 0; j < 77; ++j) for (int s = 0; s < nSrc; ++s) if (Src.m_Bones[s].m_Name == kimodo::soma77_names_v[j]) { SrcOfJoint[j] = s; break; }
            if (SrcOfJoint[0] != iRoot) { Err = "the Retarget's Source is not Kimodo's SOMA 77 skeleton (its root is not Hips)"; return false; }
            SP.assign(W, {});
            for (int i = 0; i < W; ++i)
            {
                auto& P = SP[i];
                for (int j = 0; j < 77; ++j)
                {
                    const int s = SrcOfJoint[j];
                    if (s < 0) continue;
                    const auto& T = Soma[std::size_t(i) * nSrc + s];
                    const auto V = xanimation::details::LogQ(j == 0 ? (KS.m_Norm * T.m_Rotation) : T.m_Rotation);
                    P.m_Rot[j][0] = V.m_X; P.m_Rot[j][1] = V.m_Y; P.m_Rot[j][2] = V.m_Z;
                }
                const auto Rp = KS.m_Norm * (Soma[std::size_t(i) * nSrc + iRoot].m_Position - KS.m_Origin) * 0.01f;
                P.m_Root[0] = Rp.m_X; P.m_Root[1] = Rp.m_Y; P.m_Root[2] = Rp.m_Z;
            }
            return true;
        }
        // a generated BVH back on this skeleton ([frame][bone] local): Kimodo's frame undone, the compile's own retarget path
        std::vector<xmath::transform3> FromKimodo(kimodo_state::retarget_ctx& Ctx, const kimodo::bvh& B, const kimodo_space& KS, int nB) noexcept
        {
            const auto& Src = Ctx.m_Descriptor.m_ResolvedSource;
            const int nSrc = KS.m_nSrc;
            std::vector<int> SrcToJoint(nSrc, -1);
            for (int s = 0; s < nSrc; ++s) for (int j = 0; j < B.nJoints(); ++j) if (B.m_Names[j] == Src.m_Bones[s].m_Name) { SrcToJoint[s] = j; break; }
            std::vector<xmath::transform3> Gen(std::size_t(B.m_nFrames) * nSrc);
            for (int f = 0; f < B.m_nFrames; ++f)
                for (int s = 0; s < nSrc; ++s)
                {
                    auto& T = Gen[std::size_t(f) * nSrc + s];
                    const auto& SB = Src.m_Bones[s];
                    const int j = SrcToJoint[s];
                    if (j < 0) { T = xmath::transform3{ .m_Scale = SB.m_RestScale, .m_Rotation = xmath::fquat(SB.m_RestRotX, SB.m_RestRotY, SB.m_RestRotZ, SB.m_RestRotW), .m_Position = SB.m_RestPosition }; continue; }
                    float q[4]; kimodo::MatToQuat(&B.m_Rots[(std::size_t(f) * B.nJoints() + j) * 9], q);
                    xmath::fquat Q(q[0], q[1], q[2], q[3]);
                    const bool bRoot = B.m_Parents[j] < 0 && B.m_bRootChannels;
                    const float* p = bRoot ? &B.m_Root[f * 3] : &B.m_Offsets[j * 3];
                    xmath::fvec3 Pos(p[0] * 100.0f, p[1] * 100.0f, p[2] * 100.0f);
                    if (bRoot) { Q = KS.m_Denorm * Q; Pos = KS.m_Denorm * Pos + KS.m_Origin; }
                    T = xmath::transform3{ .m_Scale = xmath::fvec3(1, 1, 1), .m_Rotation = Q, .m_Position = Pos };
                }
            xanimation::ToSkeletonSpace(Gen, nSrc, KS.m_iRoot, KS.m_Post, KS.m_Pre);
            return xanimation::BakeFrames(Ctx.m_Retargeter, xanimation::clip_view{ Gen, nSrc, B.m_nFrames, 30, false }, nB);
        }

        //----------------------------------------------------------------------------------------
        // Kimodo layers (timeline T4): a layer whose motion is a generated take. Its accepted take is an import source (as KimodoAccept writes:
        // the BVH in the Kimodo folder, retargeted by the compile; its clip entry Delete: a layer source, not an output clip) sampled exactly
        // like a Clip layer; with none yet it contributes nothing. Its request (prompt, seed, steps, its span) makes the take; AcceptedSig =
        // the request when the take was accepted (request relation: matches or changed). Generation makes CANDIDATES (session only) until
        // KimodoAcceptCandidate. Three independent states: the accepted take, the request relation, the job.
        // Constraints rule (stated in every request): full-body poses of the stack below the layer at the segment's first and last frame and
        // at every Pose-layer key time inside it (at most 16), and the root path of the stack below over the whole segment.
        //----------------------------------------------------------------------------------------
        struct kimodo_layer_cand { int m_Seed = 1; std::wstring m_Bvh; std::vector<xmath::transform3> m_Frames; float m_SeamCm = 0; double m_Ms = 0; int m_iJob = -1; bool m_bDone = false; };
        struct kimodo_layer_state
        {
            std::uint64_t                   m_LayerId = 0;
            std::string                     m_Sig;              // the clip's layers when the candidates were made (stale after any layer edit)
            std::string                     m_ReqSig;           // the layer's request then
            kimodo_space                    m_KS;
            std::int64_t                    m_Start = 0;        // the candidates' frame 0 (clip ticks)
            int                             m_W = 0;            // frames (30 fps)
            std::vector<kimodo_layer_cand>  m_Cands;
            int                             m_iShow = -1;
            std::string                     m_Job = "idle";     // idle, running, candidate, failed, stale (a late result whose segment changed)
            std::string                     m_LastError;
            // the background run (T4b): seeds still to make, what each run needs, and the request it was made for (a late result binds only
            // to the same layer with the same request and span)
            std::vector<int>                m_Pending;
            std::wstring                    m_Exe, m_Stem, m_Prompt;
            int                             m_Steps = 25;
            std::vector<xmath::fvec3>       m_B0, m_B1;         // the stack below's first/last frame (the seam measure)
            std::string                     m_Text;             // the report so far
        } m_KL;
        // the seeds run side by side, at most this many clients at once (ponytail: 3, the warm server queues what it cannot run together),
        // each polled once a frame; a candidate appears as soon as its seed finishes
        static constexpr int                kimodo_jobs_v = 3;
        std::array<kimodo::job, kimodo_jobs_v> m_KLJobs;
        bool KimodoLayerDone(int c) const noexcept { return c >= 0 && c < int(m_KL.m_Cands.size()) && m_KL.m_Cands[c].m_bDone; }

        static std::string KimodoReqSig(const xanim_package_desc::clip_layer& L)
        {
            return std::format("{}|{}|{}|{:.3f}|{}|{}", L.m_Prompt, L.m_Seed, L.m_Steps, L.m_Seconds, L.m_Start, L.m_End);
        }
        std::string KimodoStatus(const xanim_package_desc::clip_layer& L) noexcept
        {
            std::string S = L.m_SourceKey.empty() ? "no take" : FindLayerSource(L.m_SourceKey, L.m_SourceClip) ? "take " + std::filesystem::path(L.m_SourceKey).stem().string() : "take not compiled yet";
            if (!L.m_SourceKey.empty()) S += KimodoReqSig(L) == L.m_AcceptedSig ? ", matches its request" : ", request changed";
            if (L.m_Id && m_KL.m_LayerId == L.m_Id)
            {
                if (m_KL.m_Job == "candidate") S += std::format(", {} candidate(s){}", std::count_if(m_KL.m_Cands.begin(), m_KL.m_Cands.end(), [](const auto& C) { return C.m_bDone; }), m_KL.m_Sig == LayersSigNow() ? "" : " (stale)");
                if (m_KL.m_Job == "failed") S += ", generation failed: " + m_KL.m_LastError;
                if (m_KL.m_Job == "running") S += std::format(", generating ({} done)...", std::count_if(m_KL.m_Cands.begin(), m_KL.m_Cands.end(), [](const auto& C) { return C.m_bDone; }));
                if (m_KL.m_Job == "stale") S += ", " + m_KL.m_LastError;
            }
            return S;
        }
        std::string KimodoLabel(const xanim_package_desc::clip_layer& L) noexcept
        {
            return std::format("\"{}\" - {}", L.m_Prompt.empty() ? "(no prompt)" : L.m_Prompt, KimodoStatus(L));
        }
        std::string LayersSigNow() noexcept { auto* pOv = SelectedOv(); return pOv ? std::format("{}:{}:{}", m_iSelectedSource, m_iSelectedDescriptorClip, LayerSignature(*pOv)) : std::string{}; }

        // a Kimodo row: hatched while it has no take or its request changed since the take; the candidates' span outlined
        void KimodoOverlay(const xeditor::timeline::row_desc& R, ImDrawList& D, const xeditor::timeline::draw_args& A) noexcept
        {
            auto* pOv = SelectedOv(); const auto It = m_TLRows.find(R.m_Id);
            if (!pOv || It == m_TLRows.end()) return;
            for (int m : TLMembers(R.m_Id))
            {
            const auto& L = pOv->m_Layers[m];
            if (L.m_Kind != xanim_package_desc::layer_kind::KIMODO) continue;
            const auto T0 = L.m_Start, T1 = L.m_End >= 0 ? L.m_End : TLClipTicks();
            const float y0 = A.m_Min.y + 3, y1 = A.m_Max.y - 3, x0 = A.X(T0), x1 = A.X(T1);
            if (L.m_SourceKey.empty() || KimodoReqSig(L) != L.m_AcceptedSig)
            {
                D.PushClipRect(ImVec2(x0, y0), ImVec2(x1, y1), true);
                for (float x = x0 - (y1 - y0); x < x1; x += 7) D.AddLine(ImVec2(x, y1), ImVec2(x + (y1 - y0), y0), IM_COL32(255, 255, 255, 60));
                D.PopClipRect();
            }
            if (L.m_Id && m_KL.m_LayerId == L.m_Id && m_KL.m_Job == "candidate" && m_KL.m_W > 1)
            {
                const auto C1 = m_KL.m_Start + std::int64_t(std::llround(double(m_KL.m_W - 1) / 30.0 * 6000.0));
                D.AddRect(ImVec2(A.X(m_KL.m_Start), y0 - 2), ImVec2(A.X(C1), y1 + 2), IM_COL32(120, 220, 255, 220), 2.0f, 0, 2.0f);
            }
            if (L.m_Id && m_KL.m_LayerId == L.m_Id && m_KL.m_Job == "running")     // generating in the background: a moving dash along the span
            {
                const float Ph = float(std::fmod(ImGui::GetTime() * 60.0, 12.0));
                for (float x = x0 - 12 + Ph; x < x1; x += 12) D.AddLine(ImVec2(std::max(x, x0), y1 + 1), ImVec2(std::min(x + 6, x1), y1 + 1), IM_COL32(120, 220, 255, 230), 2.0f);
            }
            }
        }

        // the stack as layer iLayer sees it (inside a group: the group's own sub-stack), every frame of the clip
        bool StackFramesFor(int iLayer, std::vector<xmath::transform3>& Out, int& FPS, int& nF, std::string& Error) noexcept
        {
            auto* pOv = SelectedOv(); auto* pS = SelectedSource(); auto* pDesc = Desc();
            const auto* pBase = (pOv && pS) ? FindLayerSource(pS->key(), pOv->m_OriginalName) : nullptr;
            if (!pBase) { Error = "this clip is not in the layer sources: compile the package"; return false; }
            auto FindSrc = [this](const std::wstring& K, const std::string& C) { return FindLayerSource(K, C); };
            std::vector<xmath::transform3> Full; xanim_package_layers::report R;
            Out.clear();
            // the layer itself must not count: compose with it disabled, ask for what it would see
            xanim_package_desc::clip Tmp = *pOv;
            Tmp.m_Layers[iLayer].m_SourceKey.clear();
            if (!xanim_package_layers::Compose(*pBase, Tmp, pDesc->m_ResolvedSkeletonBones, FindSrc, Full, R, Error, &Tmp.m_Layers[iLayer], &Out)) return false;
            if (Out.empty()) { xanim_package_desc::clip Below = *pOv; Below.m_Layers.resize(iLayer); if (!xanim_package_layers::Compose(*pBase, Below, pDesc->m_ResolvedSkeletonBones, FindSrc, Out, R, Error)) return false; }
            FPS = std::max(1, pBase->m_FPS); nF = pBase->m_nFrames;
            return true;
        }

        // an edit made straight on the descriptor, then recorded as ONE undo step (a snapshot edit); nothing changed: no step
        std::string DirectOneStep(const std::string& Label, const std::function<std::string(desc&)>& Fn) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return "nothing loaded";
            xproperty::settings::context C;
            auto Snap = [&] { return xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), C); };
            const auto Before = Snap();
            if (auto Err = Fn(*pDesc); !Err.empty()) { xproperty::ui::undo::ApplySnapshotFromString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), Before, C); return Err; }
            const auto After = Snap();
            if (After == Before) return "no change";
            xproperty::ui::undo::ApplySnapshotFromString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), Before, C);
            return m_Undo.Execute(std::format("SnapshotEdit -Label {} -Before {} -After {}", xeditor::Quote(Label), xeditor::Quote(Before), xeditor::Quote(After)));
        }
        static std::uint64_t NextLayerId(const desc& D) noexcept
        {
            std::uint64_t Id = 1;
            for (const auto& S : D.m_ImportSources) for (const auto& C : S.m_Clips) for (const auto& L : C.m_Layers) Id = std::max(Id, L.m_Id + 1);
            return Id;
        }

        std::string KimodoLayerAdd(const std::string& Prompt, double Seconds, double StartS, int Seed, std::string Name) noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) return "KimodoLayerAdd: select a clip first (SelectClip)";
            if (Seconds < 0.5 || Seconds > 10.0) return "KimodoLayerAdd: -Seconds is 0.5 .. 10 (one Kimodo take; a longer motion is several Kimodo layers, e.g. in a folder)";
            const int n = int(pOv->m_Layers.size());
            if (Name.empty()) Name = std::format("Kimodo {}", n);
            const auto T0 = std::int64_t(std::llround(std::max(0.0, StartS) * 6000.0)), T1 = T0 + std::int64_t(std::llround(Seconds * 6000.0));
            std::uint64_t Id = 0;
            const auto E = DirectOneStep(std::format("Add Kimodo layer '{}'", Name), [&](desc& D) -> std::string
            {
                auto* pO = SelectedOv();
                Id = NextLayerId(D);
                auto& L = pO->m_Layers.emplace_back();
                L.m_Id = Id; L.m_Name = Name; L.m_Kind = xanim_package_desc::layer_kind::KIMODO; L.m_Mode = xanim_package_desc::layer_mode::OVERRIDE;
                L.m_Start = T0; L.m_End = T1; L.m_Prompt = Prompt; L.m_Seed = Seed; L.m_Seconds = float(Seconds); L.m_Steps = 25;
                L.m_bRotation = true; L.m_bPosition = true;             // the take's hips height comes with it (the root still follows the stack below)
                return {};
            });
            if (!E.empty()) return "KimodoLayerAdd: " + E;
            m_iLayer = n;
            return std::format("KimodoLayerAdd: layer {} '{}' (id {}), {:.2f} .. {:.2f} s, \"{}\"; no take yet: KimodoRegenerate -Layer {}", n, Name, Id, T0 / 6000.0, T1 / 6000.0, Prompt, n);
        }

        std::string KimodoRegenerate(int iLayer, const std::string& Seeds) noexcept
        {
            using clock = std::chrono::steady_clock;
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || iLayer < 0 || iLayer >= int(pOv->m_Layers.size()) || pOv->m_Layers[iLayer].m_Kind != xanim_package_desc::layer_kind::KIMODO) return "KimodoRegenerate: -Layer is not a Kimodo layer of the selected clip";
            const auto L = pOv->m_Layers[iLayer];
            if (auto* pWhy = KimodoWhyNot()) return std::string("KimodoRegenerate: ") + pWhy;
            const auto Exe = kimodo::FindExe();
            if (Exe.empty()) return "KimodoRegenerate: xkimodo.exe not found (build dependencies/xKimodo, or set XKIMODO_EXE)";
            std::string Err;
            auto* pCtx = KimodoRetargetCtx(Err);
            if (!pCtx) return "KimodoRegenerate: " + Err;
            std::vector<xmath::transform3> Below; int FPS = 30, nF = 0;
            if (!StackFramesFor(iLayer, Below, FPS, nF, Err)) return "KimodoRegenerate: " + Err;
            const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size());
            if (nB == 0 || int(Below.size()) != nF * nB) return "KimodoRegenerate: the clip and the skeleton disagree (compile the package)";
            const double T0 = L.m_Start / 6000.0, T1 = (L.m_End >= 0 ? L.m_End : TLClipTicks()) / 6000.0;
            const int W = std::clamp(int(std::lround((T1 - T0) * 30.0)) + 1, 2, 301);
            std::vector<xmath::transform3> Win(std::size_t(W) * nB);
            for (int i = 0; i < W; ++i) { const auto P = SamplePose(Below, FPS, nF, nB, T0 + i / 30.0); std::copy(P.begin(), P.end(), Win.begin() + std::size_t(i) * nB); }
            kimodo_space KS; std::vector<kimodo::soma_pose> SP;
            if (!ToKimodo(*pCtx, Win, W, nB, KS, SP, Err)) return "KimodoRegenerate: " + Err;

            // the constraints rule
            std::vector<int> Full{ 0, W - 1 };
            for (const auto& O : pOv->m_Layers)
                if (O.m_Kind == xanim_package_desc::layer_kind::POSE && O.m_bEnabled)
                    for (const auto& K : O.m_Keys)
                    {
                        const int f = int(std::lround((K.m_Tick / 6000.0 - T0) * 30.0));
                        if (f > 0 && f < W - 1 && std::find(Full.begin(), Full.end(), f) == Full.end()) Full.push_back(f);
                    }
            std::sort(Full.begin(), Full.end());
            if (Full.size() > 16) { std::vector<int> F; for (int i = 0; i < 16; ++i) F.push_back(Full[std::size_t(std::lround(i * (Full.size() - 1) / 15.0))]); Full = F; }
            kimodo::constraint_set FB{ "fullbody", {}, {}, {} };
            for (int f : Full) { FB.m_Frames.push_back(f); FB.m_Poses.push_back(SP[f]); FB.m_Smooth.push_back({ SP[f].m_Root[0], SP[f].m_Root[2] }); }
            kimodo::constraint_set Path{ "root2d", {}, {}, {} };
            for (int i = 0; i < W; ++i) { Path.m_Frames.push_back(i); Path.m_Smooth.push_back({ SP[i].m_Root[0], SP[i].m_Root[2] }); }
            const std::vector<kimodo::constraint_set> Sets{ FB, Path };
            static int s_Count = 0;
            const auto Stem = std::format(L"{}\\kimlayer_{}_{}", m_Document.m_TempDir, GetCurrentProcessId(), ++s_Count);
            std::filesystem::create_directories(m_Document.m_TempDir);
            if (!kimodo::WriteConstraints(Stem + L".json", Sets, Err)) return "KimodoRegenerate: " + Err;

            std::string Text = std::format("KimodoRegenerate: layer {} '{}', {:.2f} .. {:.2f} s ({} frames at 30 fps), \"{}\", {} steps\n", iLayer, L.m_Name, T0, T1, W, L.m_Prompt, L.m_Steps);
            Text += std::format("  constraints: full-body poses of the stack below at frames {}; the root path of the stack below at all {} frames\n", [&] { std::string S; for (int f : Full) S += (S.empty() ? "" : " ") + std::to_string(f); return S; }(), W);
            // the seam: the candidate's first and last frame against the stack below (positions, the editor's FK)
            std::vector<std::int32_t> Parents(nB);
            for (int b = 0; b < nB; ++b) Parents[b] = pDesc->m_ResolvedSkeletonBones.m_Bones[b].m_iParent;
            xanimation::body_ik FK; FK.Setup(Parents);
            auto Pos = [&](const std::vector<xmath::transform3>& F, int f) { xanimation::pose P; P.resize(nB); for (int b = 0; b < nB; ++b) P.set(b, F[std::size_t(f) * nB + b]); FK.ComputeWorld(P); std::vector<xmath::fvec3> V(nB); for (int b = 0; b < nB; ++b) V[b] = FK.WorldPosition(b); return V; };
            const auto B0 = Pos(Win, 0), B1 = Pos(Win, W - 1);

            // in the background (T4b): the seeds run side by side (bounded) through the xkimodo client, polled once a frame; this returns at once
            for (auto& J : m_KLJobs) J.Cancel();
            m_KL = {};
            m_KL.m_LayerId = L.m_Id; m_KL.m_Sig = LayersSigNow(); m_KL.m_ReqSig = KimodoReqSig(L); m_KL.m_KS = KS; m_KL.m_Start = L.m_Start; m_KL.m_W = W;
            m_KL.m_Exe = Exe; m_KL.m_Stem = Stem; m_KL.m_Steps = std::clamp(L.m_Steps, 1, 200); m_KL.m_B0 = B0; m_KL.m_B1 = B1;
            m_KL.m_Prompt = xstrtool::To(L.m_Prompt.empty() ? std::string("A person.") : L.m_Prompt);
            for (auto& c : m_KL.m_Prompt) if (c == L'"' || c == L'\n' || c == L'\r') c = L' ';
            std::istringstream In(Seeds.empty() ? std::to_string(L.m_Seed) : Seeds); int Seed = 0;
            while (In >> Seed) m_KL.m_Pending.push_back(Seed);
            if (m_KL.m_Pending.empty()) return Text + "KimodoRegenerate: no seed";
            m_KL.m_Text = Text;
            const int nSeeds = int(m_KL.m_Pending.size());
            if (!KimodoLayerStartNext(Err)) return Text + "KimodoRegenerate: " + Err;
            return Text + std::format("  running in the background ({} seed(s), up to {} at once); the row shows it; KimodoRegenerate -Wait 1 waits", nSeeds, kimodo_jobs_v);
        }

        // starts pending seeds on every free client slot
        bool KimodoLayerStartNext(std::string& Err) noexcept
        {
            for (int j = 0; j < kimodo_jobs_v && !m_KL.m_Pending.empty(); ++j)
            {
                if (m_KLJobs[j].m_bRunning) continue;
                const int Seed = m_KL.m_Pending.front(); m_KL.m_Pending.erase(m_KL.m_Pending.begin());
                const auto Bvh = std::format(L"{}_s{}.bvh", m_KL.m_Stem, Seed);
                const auto Args = std::format(L"gen --prompt \"{}\" --frames {} --steps {} --seed {} --constraints \"{}.json\" --bvh \"{}\"", m_KL.m_Prompt, m_KL.m_W, m_KL.m_Steps, Seed, m_KL.m_Stem, Bvh);
                if (!m_KLJobs[j].StartArgs(m_KL.m_Exe, Args, Bvh, std::format(L"{}_s{}.log", m_KL.m_Stem, Seed), Err)) { m_KL.m_Text += std::format("  seed {}: {}\n", Seed, Err); continue; }
                m_KL.m_Job = "running";
                m_KL.m_Cands.push_back({ .m_Seed = Seed, .m_Bvh = Bvh, .m_iJob = j });     // its frames when it ends
            }
            if (m_KL.m_Job != "running") { m_KL.m_Job = "failed"; m_KL.m_LastError = Err.empty() ? "no seed could start" : Err; return false; }
            return true;
        }

        // Once a frame: a finished seed becomes a candidate - only for the same layer with the same request and span (a late result never
        // binds to a changed, moved or deleted segment: it is dropped as stale)
        void KimodoLayerPoll() noexcept
        {
            for (int j = 0; j < kimodo_jobs_v; ++j)
            {
                bool Ok = false; std::string Msg;
                if (!m_KLJobs[j].Poll(Ok, Msg) || m_KL.m_Job != "running") continue;
                int c = -1; for (int i = 0; i < int(m_KL.m_Cands.size()); ++i) if (m_KL.m_Cands[i].m_iJob == j && !m_KL.m_Cands[i].m_bDone) c = i;
                if (c >= 0) KimodoLayerFinish(c, Ok, Msg);
                if (m_KL.m_Job != "running") { for (auto& J : m_KLJobs) J.Cancel(); return; }      // stale: the other seeds are dropped too
            }
            if (m_KL.m_Job != "running") return;
            std::string Err;
            if (!m_KL.m_Pending.empty()) { KimodoLayerStartNext(Err); return; }
            bool bBusy = false; for (const auto& J : m_KLJobs) bBusy = bBusy || J.m_bRunning;
            if (bBusy) return;
            // all seeds ended: the candidates that made it (a failed seed stays listed, not done, never shown or accepted)
            if (std::none_of(m_KL.m_Cands.begin(), m_KL.m_Cands.end(), [](const auto& C) { return C.m_bDone; })) { m_KL.m_Job = "failed"; if (m_KL.m_LastError.empty()) m_KL.m_LastError = "no seed made a candidate"; return; }
            m_KL.m_Job = "candidate";
        }

        // one seed ended: its candidate (or why not); a late result for a changed segment makes the whole run stale
        void KimodoLayerFinish(int c, bool Ok, const std::string& Msg) noexcept
        {
            auto& C = m_KL.m_Cands[c];
            const int Slot = C.m_iJob; C.m_iJob = -1;
            const xanim_package_desc::clip_layer* pL = nullptr;
            if (auto* pOv = SelectedOv()) for (const auto& L : pOv->m_Layers) if (L.m_Id == m_KL.m_LayerId) pL = &L;
            if (!pL || KimodoReqSig(*pL) != m_KL.m_ReqSig) { m_KL.m_Job = "stale"; m_KL.m_LastError = "the segment changed while it generated (moved, edited or deleted): regenerate"; m_KL.m_Cands.clear(); m_KL.m_Pending.clear(); return; }
            std::string Err;
            auto* pCtx = KimodoRetargetCtx(Err); auto* pDesc = Desc();
            kimodo::bvh B;
            if (!Ok || !pCtx || !pDesc || !B.Load(C.m_Bvh, Err) || B.m_nFrames < m_KL.m_W)
            { m_KL.m_LastError = !Ok ? (Msg.empty() ? "xkimodo failed" : Msg) : Err.empty() ? "too few frames" : Err; m_KL.m_Text += std::format("  seed {}: {}\n", C.m_Seed, m_KL.m_LastError); return; }
            const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size()), W = m_KL.m_W;
            C.m_Frames = FromKimodo(*pCtx, B, m_KL.m_KS, nB); C.m_Frames.resize(std::size_t(W) * nB);
            std::vector<std::int32_t> Parents(nB);
            for (int b = 0; b < nB; ++b) Parents[b] = pDesc->m_ResolvedSkeletonBones.m_Bones[b].m_iParent;
            xanimation::body_ik FK; FK.Setup(Parents);
            auto Pos = [&](int f) { xanimation::pose P; P.resize(nB); for (int b = 0; b < nB; ++b) P.set(b, C.m_Frames[std::size_t(f) * nB + b]); FK.ComputeWorld(P); std::vector<xmath::fvec3> V(nB); for (int b = 0; b < nB; ++b) V[b] = FK.WorldPosition(b); return V; };
            const auto C0 = Pos(0), C1 = Pos(W - 1);
            if (int(m_KL.m_B0.size()) == nB) for (int b = 0; b < nB; ++b) C.m_SeamCm = std::max({ C.m_SeamCm, (C0[b] - m_KL.m_B0[b]).Length() * 100.0f, (C1[b] - m_KL.m_B1[b]).Length() * 100.0f });
            C.m_Ms = (kimodo::job::Now() - m_KLJobs[Slot].m_StartTime) * 1000.0;
            C.m_bDone = true;
            if (!KimodoLayerDone(m_KL.m_iShow)) m_KL.m_iShow = c;          // the first one ready is shown
            m_KL.m_Text += std::format("  candidate {} (seed {}): {:.0f} ms; the seam (first/last frame vs the stack below) max {:.2f} cm\n", c, C.m_Seed, C.m_Ms, C.m_SeamCm);
        }

        // a generated window into the clip's space: the root's channels un-normalized (Kimodo starts at the origin facing +Z), the rest kept
        static bool DenormalizeBvh(const std::wstring& Src, const std::wstring& Dst, const kimodo_space& KS, std::string& Err) noexcept
        {
            std::ifstream In{ std::filesystem::path(Src) };
            if (!In) { Err = "cannot open the generated BVH"; return false; }
            std::stringstream Head; std::string Line, RootChannels;
            bool bRoot = false;
            while (std::getline(In, Line))
            {
                Head << Line << '\n';
                if (!bRoot && Line.find("CHANNELS") != std::string::npos) { RootChannels = Line; bRoot = true; }
                if (Line.find("Frame Time") != std::string::npos) break;
            }
            std::istringstream CS(RootChannels); std::string Tok; int n = 0; CS >> Tok >> n;
            std::string Order; int nPos = 0;
            for (int i = 0; i < n; ++i) { CS >> Tok; if (Tok.find("position") != std::string::npos) ++nPos; else Order += char(std::toupper(Tok[0])); }
            if (Order.size() != 3 || nPos != 3) { Err = "the root's channels are not 3 positions + 3 rotations"; return false; }
            auto Ax = [](char A) { return A == 'X' ? 0 : A == 'Y' ? 1 : 2; };
            const int i0 = Ax(Order[0]), i1 = Ax(Order[1]), i2 = Ax(Order[2]);
            const float s = ((i1 - i0 + 3) % 3 == 1) ? 1.0f : -1.0f;                // cyclic order (XYZ, YZX, ZXY): +1
            // the denormalizing turn as a matrix (about Y)
            float Dm[9]; { const auto& q = KS.m_Denorm; const float x = q.m_X, y = q.m_Y, z = q.m_Z, w = q.m_W;
                Dm[0] = 1 - 2 * (y * y + z * z); Dm[1] = 2 * (x * y - z * w); Dm[2] = 2 * (x * z + y * w);
                Dm[3] = 2 * (x * y + z * w); Dm[4] = 1 - 2 * (x * x + z * z); Dm[5] = 2 * (y * z - x * w);
                Dm[6] = 2 * (x * z - y * w); Dm[7] = 2 * (y * z + x * w); Dm[8] = 1 - 2 * (x * x + y * y); }
            std::ofstream Out{ std::filesystem::path(Dst) };
            if (!Out) { Err = "cannot write the take"; return false; }
            Out << Head.str();
            Out.setf(std::ios::fixed); Out.precision(6);
            while (std::getline(In, Line))
            {
                if (Line.find_first_not_of(" \t\r") == std::string::npos) continue;
                std::istringstream LS(Line); std::vector<std::string> V; while (LS >> Tok) V.push_back(Tok);
                if (V.size() < 6) { Out << Line << '\n'; continue; }
                const float p[3] = { std::stof(V[0]), std::stof(V[1]), std::stof(V[2]) };
                float R[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
                for (int k = 0; k < 3; ++k) { float M[9]; kimodo::bvh::Axis(Order[k], std::stof(V[3 + k]), M); kimodo::bvh::Mul(R, M, R); }
                float R2[9]; kimodo::bvh::Mul(Dm, R, R2);
                const xmath::fvec3 P2 = KS.m_Denorm * xmath::fvec3(p[0], p[1], p[2]) + KS.m_Origin;
                // R2 = R_a(A) R_b(B) R_c(C) in the root's channel order
                auto M = [&](int r, int c) { return R2[r * 3 + c]; };
                const float B = std::asin(std::clamp(s * M(i0, i2), -1.0f, 1.0f));
                const float A = std::atan2(-s * M(i1, i2), M(i2, i2));
                const float C = std::atan2(-s * M(i0, i1), M(i0, i0));
                constexpr float D = 57.29577951f;
                Out << P2.m_X << ' ' << P2.m_Y << ' ' << P2.m_Z << ' ' << A * D << ' ' << B * D << ' ' << C * D;
                for (std::size_t k = 6; k < V.size(); ++k) Out << ' ' << V[k];
                Out << '\n';
            }
            return bool(Out);
        }

        std::string KimodoAcceptCandidate(int iCand) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || !pDesc) return "KimodoAcceptCandidate: select a clip first";
            if ((m_KL.m_Job != "candidate" && m_KL.m_Job != "running") || !KimodoLayerDone(iCand)) return "KimodoAcceptCandidate: no such candidate ready (KimodoRegenerate first, or wait for that seed)";
            for (auto& J : m_KLJobs) J.Cancel();                    // accepting ends the run: the seeds still generating are dropped
            int iL = -1;
            for (int i = 0; i < int(pOv->m_Layers.size()); ++i) if (pOv->m_Layers[i].m_Id == m_KL.m_LayerId) iL = i;
            if (iL < 0) return "KimodoAcceptCandidate: the layer is gone";
            if (m_KL.m_Sig != LayersSigNow()) return "KimodoAcceptCandidate: the candidate is stale (the clip's layers changed since): KimodoRegenerate again";
            const auto& C = m_KL.m_Cands[iCand];
            const auto& L = pOv->m_Layers[iL];
            const std::wstring Folder = pDesc->m_Kimodo.m_Folder;
            const auto Dir = ProjectPath() / Folder;
            std::error_code Ec; std::filesystem::create_directories(Dir, Ec);
            const auto Name = SafeFileName(kimodo::NameFromPrompt(L.m_Prompt.empty() ? std::string("take") : L.m_Prompt)) + "_take";
            std::wstring File = xstrtool::To(Name) + L".bvh";
            for (int i = 2; std::filesystem::exists(Dir / File); ++i) File = std::format(L"{}_{}.bvh", xstrtool::To(Name), i);
            std::string Err;
            if (!DenormalizeBvh(C.m_Bvh, (Dir / File).wstring(), m_KL.m_KS, Err)) return "KimodoAcceptCandidate: " + Err;
            {
                std::ofstream Info(Dir / (std::filesystem::path(File).stem().wstring() + L".kimodo.txt"));
                Info << "generator: NVIDIA Kimodo (Kimodo-SOMA-RP-v1.2) through xkimodo\nfor: Kimodo layer '" << L.m_Name << "' of clip '" << pOv->m_Name << "'\nprompt: " << L.m_Prompt
                     << "\nseed: " << C.m_Seed << "\nsteps: " << L.m_Steps << "\nframes: " << m_KL.m_W << " at 30 fps from clip tick " << m_KL.m_Start
                     << "\nconstraints: full-body poses of the stack below at the segment's ends and Pose-layer key times inside, the root path of the stack below\n";
            }
            const auto Rel = Folder + L"\\" + File;
            const auto Stem = xstrtool::To(std::filesystem::path(File).stem().wstring());
            const auto ReqSig = m_KL.m_ReqSig;
            const int Seed = C.m_Seed;
            const auto E = DirectOneStep(std::format("Accept Kimodo take for '{}'", L.m_Name), [&](desc& D) -> std::string
            {
                auto& S = D.m_ImportSources.emplace_back();
                S.m_Kind = xanim_package_desc::import_kind::DIFFERENT_SKELETON_ASSET; S.m_Path = Rel; S.m_Retarget = D.m_Kimodo.m_Retarget;
                auto& Cl = S.m_Clips.emplace_back(); Cl.m_OriginalName = "Motion"; Cl.m_Name = Stem; Cl.m_bDelete = true;       // a layer's source, not an output clip
                auto& LL = SelectedOv()->m_Layers[iL];
                LL.m_SourceKey = Rel; LL.m_SourceClip = "Motion"; LL.m_TrimIn = 0; LL.m_TrimOut = -1; LL.m_Rate = 1.0; LL.m_bReverse = false;
                LL.m_Seed = Seed; LL.m_AcceptedSig = KimodoReqSig(LL);
                (void)ReqSig;
                return {};
            });
            if (!E.empty()) return "KimodoAcceptCandidate: " + E;
            m_KAcceptedLayer = m_KL.m_LayerId; m_KAcceptedFrames = m_KL.m_Cands[iCand].m_Frames; m_KAcceptedW = m_KL.m_W;
            m_KL = {};
            (void)m_Undo.Query("Save");
            (void)m_Undo.Query("Compile");
            return std::format("KimodoAcceptCandidate: candidate {} (seed {}) is the take of layer {} ({}); one undo step; the package is compiling (the earlier take stays on disk)", iCand, Seed, iL, xstrtool::To(Rel));
        }

        // A Kimodo layer as an editable Pose layer: absolute keys (every Every frames) of what the clip plays over the segment, placed right
        // above it; the Kimodo layer is turned off (only one of the two plays) and the take is kept, with the provenance on the Pose layer
        std::string BakeToPose(int iLayer, int Every) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || iLayer < 0 || iLayer >= int(pOv->m_Layers.size()) || pOv->m_Layers[iLayer].m_Kind != xanim_package_desc::layer_kind::KIMODO) return "BakeToPose: -Layer is not a Kimodo layer of the selected clip";
            const auto L = pOv->m_Layers[iLayer];
            if (L.m_SourceKey.empty() || !L.m_bEnabled) return "BakeToPose: the layer has no take playing (accept a candidate, turn it on)";
            const std::vector<xmath::transform3>* pF = nullptr; int FPS = 30, nF = 0; std::string Err;
            if (!SuggestClipFrames(pF, FPS, nF, Err)) return "BakeToPose: " + Err;
            const auto Played = *pF;
            const auto& Man = pDesc->m_ResolvedSkeletonBones.m_Bones;
            const int nB = int(Man.size());
            std::vector<xmath::transform3> Below; int FPSb = 30, nFb = 0;
            if (!StackFramesFor(iLayer, Below, FPSb, nFb, Err)) return "BakeToPose: " + Err;
            const double T0 = L.m_Start / 6000.0, T1 = (L.m_End >= 0 ? L.m_End : TLClipTicks()) / 6000.0;
            Every = std::max(1, Every);
            // the keys on the clip's own frames (the composition samples there): keys between frames would be interpolated twice
            std::vector<double> Times;
            for (int f = int(std::ceil(T0 * FPS - 1e-6)); f / double(FPS) < T1 - 1e-6; f += Every) Times.push_back(f / double(FPS));
            if (Times.empty() || Times.front() > T0 + 1e-6) Times.insert(Times.begin(), T0);
            Times.push_back(T1);
            // the bones the layer changes (anywhere in the span), the root bone excluded (it carries the clip's motion)
            std::vector<char> Use(nB, 0);
            int iHips = -1;
            for (double t : Times)
            {
                const auto A = SamplePose(Played, FPS, nF, nB, t), B = SamplePose(Below, FPSb, nFb, nB, t);
                for (int b = 0; b < nB; ++b) if (Man[b].m_iParent >= 0 && AngleDeg(A[b].m_Rotation, B[b].m_Rotation) > 0.05f) Use[b] = 1;
            }
            for (int b = 0; b < nB && iHips < 0; ++b) if (Man[b].m_iParent >= 0 && Man[Man[b].m_iParent].m_iParent < 0) iHips = b;
            const auto Name = L.m_Name + " (baked)";
            int nKeys = 0;
            const auto E = DirectOneStep(std::format("Bake '{}' to a Pose layer", L.m_Name), [&](desc& D) -> std::string
            {
                auto* pO = SelectedOv();
                xanim_package_desc::clip_layer P;
                P.m_Id = NextLayerId(D); P.m_Name = Name; P.m_Kind = xanim_package_desc::layer_kind::POSE; P.m_Mode = xanim_package_desc::layer_mode::OVERRIDE;
                P.m_bSmooth = true; P.m_Falloff = 0.0f; P.m_Parent = L.m_Parent; P.m_Start = L.m_Start; P.m_End = L.m_End;
                P.m_Mask = L.m_Mask; P.m_SharedMask = L.m_SharedMask;
                for (double t : Times)
                {
                    const auto A = SamplePose(Played, FPS, nF, nB, t);
                    const auto Tick = std::int64_t(std::llround(t * 6000.0));
                    for (int b = 0; b < nB; ++b)
                    {
                        if (!Use[b] && b != iHips) continue;
                        xanim_package_desc::layer_pose_key K; K.m_Tick = Tick; K.m_Bone = Man[b].m_Name;
                        const auto Q = A[b].m_Rotation.NormalizeCopy(); K.m_X = Q.m_X; K.m_Y = Q.m_Y; K.m_Z = Q.m_Z; K.m_W = Q.m_W;
                        if (b == iHips) { K.m_bPosition = true; K.m_PX = A[b].m_Position.m_X; K.m_PY = A[b].m_Position.m_Y; K.m_PZ = A[b].m_Position.m_Z; }
                        P.m_Keys.push_back(K); ++nKeys;
                    }
                }
                xanim_package_desc::layer_take Tk; Tk.m_File = std::filesystem::path(L.m_SourceKey).stem().string(); Tk.m_Prompt = L.m_Prompt; Tk.m_Seed = L.m_Seed; Tk.m_Steps = L.m_Steps;
                Tk.m_Start = L.m_Start; Tk.m_End = L.m_End; Tk.m_Offset = L.m_Start; Tk.m_Why = std::format("baked from Kimodo layer '{}' ({})", L.m_Name, xstrtool::To(L.m_SourceKey));
                P.m_Takes.push_back(Tk);
                pO->m_Layers[iLayer].m_bEnabled = false;
                pO->m_Layers.insert(pO->m_Layers.begin() + iLayer + 1, std::move(P));
                return {};
            });
            if (!E.empty()) return "BakeToPose: " + E;
            // what the clip plays now against before (the keys reproduce it)
            std::string Note;
            if (SuggestClipFrames(pF, FPS, nF, Err))
            {
                float Max = 0, MaxAll = 0; std::string MB; double MT = 0;
                for (int f = int(std::ceil(T0 * FPS - 1e-6)); f / double(FPS) <= T1 + 1e-9; ++f)
                {
                    const double t = f / double(FPS);
                    const auto A = SamplePose(Played, FPS, nF, nB, t), B = SamplePose(*pF, FPS, nF, nB, t);
                    for (int b = 0; b < nB; ++b)
                    {
                        const float a = AngleDeg(A[b].m_Rotation, B[b].m_Rotation);
                        if (Use[b] && a > Max) { Max = a; MB = Man[b].m_Name; MT = t; }
                        MaxAll = std::max(MaxAll, a);
                    }
                }
                Note = std::format("; the clip now against before, every frame of the span ({} fps): max {:.4f} deg ({} at {:.4f} s), all bones {:.4f} deg", FPS, Max, MB, MT, MaxAll);
            }
            return std::format("BakeToPose: {} keys on new Pose layer '{}' (layer {}), the Kimodo layer off, its take kept; one undo step{}", nKeys, Name, iLayer + 1, Note);
        }

        // The refine's stored takes (a Pose layer's Takes) as Kimodo layers: their request (prompt, seed, steps, span), off and with no take
        // (their windows were made in Kimodo's own frame: KimodoRegenerate makes a take for the layer). Idempotent: a take already turned
        // into a layer (by its name) is skipped. Never both playing: the new layers are off.
        std::string KimodoTakesToLayers(int iLayer) noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv || iLayer < 0 || iLayer >= int(pOv->m_Layers.size())) return "KimodoTakesToLayers: -Layer is not a layer of the selected clip";
            const auto Takes = pOv->m_Layers[iLayer].m_Takes;
            if (Takes.empty()) return "KimodoTakesToLayers: that layer has no stored takes";
            // re-attach (T4b): each stored window (Kimodo's own frame) is re-oriented into the clip's space - the same turn and origin the refine
            // used, from the clip's root at the window's first frame - and becomes the accepted take of a segment; all the takes of this
            // layer are ONE row (their overlaps crossfade). The segments are off: the Pose layer's keys already play this motion (never both).
            auto* pDesc = Desc();
            std::string Err;
            auto* pCtx = KimodoRetargetCtx(Err);
            const std::vector<xmath::transform3>* pF = nullptr; int FPS = 30, nF = 0;
            const bool bFrames = pDesc && pCtx && SuggestClipFrames(pF, FPS, nF, Err);     // (the windows below read the skeleton of the descriptor)
            const auto TakeDir = ProjectPath() / L"Cache" / L"KimodoTakes" / std::format(L"{:016X}", m_Document.m_Guid.m_Instance.m_Value);
            const std::wstring Folder = pDesc ? pDesc->m_Kimodo.m_Folder : std::wstring(L"Assets\\Kimodo");
            const auto Dir = ProjectPath() / Folder;
            std::error_code Ec; std::filesystem::create_directories(Dir, Ec);
            struct attached { std::wstring m_Rel; std::string m_Stem; };
            std::vector<attached> Att(Takes.size());
            int nAtt = 0;
            for (std::size_t i = 0; i < Takes.size() && bFrames; ++i)
            {
                const auto& T = Takes[i];
                const auto Src = TakeDir / (xstrtool::To(T.m_File) + L".bvh");
                kimodo::bvh B;
                if (!std::filesystem::exists(Src) || !B.Load(Src.wstring(), Err)) continue;
                const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size()), W = B.m_nFrames;
                std::vector<xmath::transform3> Win(std::size_t(W) * nB);
                for (int f = 0; f < W; ++f) { const auto P = SamplePose(*pF, FPS, nF, nB, T.m_Offset / 6000.0 + f / 30.0); std::copy(P.begin(), P.end(), Win.begin() + std::size_t(f) * nB); }
                kimodo_space KS; std::vector<kimodo::soma_pose> SP;
                if (!ToKimodo(*pCtx, Win, W, nB, KS, SP, Err)) continue;
                std::wstring File = xstrtool::To(T.m_File) + L".bvh";
                if (!std::filesystem::exists(Dir / File) && !DenormalizeBvh(Src.wstring(), (Dir / File).wstring(), KS, Err)) continue;
                Att[i] = { Folder + L"\\" + File, T.m_File }; ++nAtt;
            }
            int nNew = 0;
            const std::uint64_t RowId = pOv->m_Layers[iLayer].m_Id ? pOv->m_Layers[iLayer].m_Id : 0x7A4E0000ull + std::uint64_t(iLayer);
            const auto E = DirectOneStep("Takes to Kimodo segments", [&](desc& D) -> std::string
            {
                auto* pO = SelectedOv();
                for (std::size_t i = 0; i < Takes.size(); ++i)
                {
                    const auto& T = Takes[i];
                    const auto Name = "Take " + T.m_File;
                    if (std::any_of(pO->m_Layers.begin(), pO->m_Layers.end(), [&](const auto& X) { return X.m_Name == Name; })) continue;
                    if (!Att[i].m_Rel.empty() && D.findImportSource(Att[i].m_Rel) == -1)
                    {
                        auto& S = D.m_ImportSources.emplace_back();
                        S.m_Kind = xanim_package_desc::import_kind::DIFFERENT_SKELETON_ASSET; S.m_Path = Att[i].m_Rel; S.m_Retarget = D.m_Kimodo.m_Retarget;
                        auto& Cl = S.m_Clips.emplace_back(); Cl.m_OriginalName = "Motion"; Cl.m_Name = Att[i].m_Stem; Cl.m_bDelete = true;    // a layer's source, not an output clip
                    }
                    pO = SelectedOv();
                    auto& L = pO->m_Layers.emplace_back();
                    L.m_Id = NextLayerId(D); L.m_Name = Name; L.m_Kind = xanim_package_desc::layer_kind::KIMODO; L.m_bEnabled = false;
                    L.m_Prompt = T.m_Prompt; L.m_Seed = T.m_Seed; L.m_Steps = T.m_Steps; L.m_Start = T.m_Start; L.m_End = std::max(T.m_End, T.m_Start + 1);
                    L.m_Seconds = float((L.m_End - L.m_Start) / 6000.0); L.m_bPosition = true; L.m_Row = RowId;
                    if (!Att[i].m_Rel.empty())
                    {
                        L.m_SourceKey = Att[i].m_Rel; L.m_SourceClip = "Motion";
                        L.m_TrimIn = std::max<std::int64_t>(0, T.m_Start - T.m_Offset);     // the take's frame 0 is clip time Offset
                        L.m_AcceptedSig = KimodoReqSig(L);
                    }
                    ++nNew;
                }
                return {};
            });
            if (!E.empty() && E != "no change") return "KimodoTakesToLayers: " + E;
            if (nAtt) { (void)m_Undo.Query("Save"); (void)m_Undo.Query("Compile"); }
            return std::format("KimodoTakesToLayers: {} new Kimodo segment(s) in one row, {} with their stored take re-attached (off: the Pose layer's keys play this motion; never both){}; {} already there"
                , nNew, nAtt, nAtt ? "; the package is compiling" : "", int(Takes.size()) - nNew);
        }

        std::string KimodoTakeCheck() noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || !pDesc || m_KAcceptedFrames.empty()) return "KimodoTakeCheck: no accepted candidate this session";
            const xanim_package_desc::clip_layer* pL = nullptr;
            for (const auto& L : pOv->m_Layers) if (L.m_Id == m_KAcceptedLayer) pL = &L;
            if (!pL || pL->m_SourceKey.empty()) return "KimodoTakeCheck: the layer or its take is gone";
            const auto* pSrc = FindLayerSource(pL->m_SourceKey, pL->m_SourceClip);
            if (!pSrc) return "KimodoTakeCheck: the take is not in the layer sources yet (compile)";
            const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size());
            const int n = std::min(m_KAcceptedW, pSrc->m_nFrames);
            float Max = 0, Pos = 0; std::string MB;
            for (int f = 0; f < n; ++f)
                for (int b = 0; b < nB; ++b)
                {
                    const auto& A = m_KAcceptedFrames[std::size_t(f) * nB + b]; const auto& B = pSrc->m_Frames[std::size_t(f) * nB + b];
                    const float a = AngleDeg(A.m_Rotation, B.m_Rotation);
                    if (a > Max) { Max = a; MB = pDesc->m_ResolvedSkeletonBones.m_Bones[b].m_Name; }
                    if (pDesc->m_ResolvedSkeletonBones.m_Bones[b].m_iParent >= 0) Pos = std::max(Pos, (A.m_Position - B.m_Position).Length());
                }
            return std::format("KimodoTakeCheck: {} frames (take {}, candidate {}): rotations max {:.4f} deg ({}), positions max {:.5f}", n, pSrc->m_nFrames, m_KAcceptedW, Max, MB, Pos);
        }

        // the shown candidate, drawn as the pose at the playhead when it is inside the candidate's span
        void KimodoPreviewBones() noexcept
        {
            if ((m_KL.m_Job != "candidate" && m_KL.m_Job != "running") || !KimodoLayerDone(m_KL.m_iShow)) return;
            const int f = int(std::lround((m_TimeSeconds - m_KL.m_Start / 6000.0) * 30.0));
            if (f < 0 || f >= m_KL.m_W) return;
            std::string Err;
            if (!PoseRig(Err) || int(m_PoseBones.size()) != m_PT.m_Rig.count()) return;
            const int nB = m_PT.m_Rig.count();
            const auto& Fr = m_KL.m_Cands[m_KL.m_iShow].m_Frames;
            if (int(Fr.size()) < (f + 1) * nB) return;
            xanimation::pose C; C.resize(nB);
            for (int b = 0; b < nB; ++b) C.set(b, Fr[std::size_t(f) * nB + b]);
            xanimation::pose Now; xmath::fvec3 Off(0, 0, 0);
            if (PoseAt(m_TimeSeconds, Now, Err)) { xanimation::body_ik FK; FK.Setup(m_PT.m_Rig.m_Par); FK.ComputeWorld(Now); Off = m_PoseBones[0].m_Position - FK.WorldPosition(0); }
            PoseToBones(C, Off);
        }

        std::string SuggestPose(double Seconds, const std::string& Move, const std::string& Pins, const std::string& Seeds, const std::string& Prompt) noexcept
        {
            using clock = std::chrono::steady_clock;
            const auto t0 = clock::now();
            auto ms = [](clock::time_point a, clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
            auto* pDesc = Desc();
            if (!pDesc) return "SuggestPose: nothing loaded";
            if (auto* pWhy = KimodoWhyNot()) return std::string("SuggestPose: ") + pWhy;
            const auto Exe = kimodo::FindExe();
            if (Exe.empty()) return "SuggestPose: xkimodo.exe not found (build dependencies/xKimodo, or set XKIMODO_EXE)";
            std::string Err;
            auto* pCtx = KimodoRetargetCtx(Err);
            if (!pCtx) return "SuggestPose: " + Err;
            auto& Ctx = *pCtx;
            const std::vector<xmath::transform3>* pFrames = nullptr; int FPS = 30, nF = 0;
            if (!SuggestClipFrames(pFrames, FPS, nF, Err)) return "SuggestPose: " + Err;

            // this skeleton
            const auto& Man = pDesc->m_ResolvedSkeletonBones.m_Bones;
            const int nB = int(Man.size());
            if (nB == 0 || int(pFrames->size()) != nF * nB || int(Ctx.m_Descriptor.m_ResolvedDestination.m_Bones.size()) != nB) return "SuggestPose: the clip, the skeleton and the Retarget disagree on the bones (compile the package)";
            std::vector<std::int32_t> Parents(nB); std::vector<std::string> Names(nB); std::vector<std::string_view> Views(nB); xanimation::pose Rest; Rest.resize(nB);
            for (int b = 0; b < nB; ++b)
            {
                Parents[b] = Man[b].m_iParent; Names[b] = Man[b].m_Name;
                Rest.m_Position[b] = Man[b].m_RestPosition; Rest.m_Scale[b] = Man[b].m_RestScale;
                Rest.m_Rotation[b] = xmath::fquat(Man[b].m_RestRotX, Man[b].m_RestRotY, Man[b].m_RestRotZ, Man[b].m_RestRotW).NormalizeSafeCopy();
            }
            for (int b = 0; b < nB; ++b) Views[b] = Names[b];
            const xanimation::skeleton_view SV{ Parents };
            const auto Slots = xanimation::details::BuildSlots(SV, Views, Rest);
            auto SlotBone = [&](xanimation::bone_slot S, xanimation::bone_side D) { const auto It = Slots.m_Bones.find({ S, D }); return It == Slots.m_Bones.end() ? -1 : It->second[0]; };
            auto Handle = [&](std::string_view N) -> int
            {
                using xanimation::bone_slot; using xanimation::bone_side;
                if (N == "LeftHand")  return SlotBone(bone_slot::HAND, bone_side::LEFT);
                if (N == "RightHand") return SlotBone(bone_slot::HAND, bone_side::RIGHT);
                if (N == "LeftFoot")  return SlotBone(bone_slot::FOOT, bone_side::LEFT);
                if (N == "RightFoot") return SlotBone(bone_slot::FOOT, bone_side::RIGHT);
                for (int b = 0; b < nB; ++b) if (Names[b] == N) return b;
                return -1;
            };
            const int LH = Handle("LeftHand"), RH = Handle("RightHand"), LF = Handle("LeftFoot"), RF = Handle("RightFoot");
            if (LH < 0 || RH < 0 || LF < 0 || RF < 0) return "SuggestPose: this skeleton's hands and feet were not recognized from the bone names";

            // the request: the key pose, the moved handle and the pins
            const auto P0 = SamplePose(*pFrames, FPS, nF, nB, Seconds);
            xanimation::body_ik Solver;
            std::vector<xanimation::joint_limit> Limits;
            if (auto* pSk = xresource::g_Mgr.getResource(m_SkeletonRef); pSk && int(pSk->getJoints().size()) == nB)
            {
                Limits.resize(nB);
                for (int b = 0; b < nB; ++b) Limits[b] = xskeleton_joints::FromRuntime(pSk->getJoints()[b], Rest.m_Rotation[b]);
            }
            std::vector<xanimation::two_bone_chain> Limbs;
            for (int E : { LH, RH, LF, RF }) if (const int p = Parents[E]; p >= 0 && Parents[p] >= 0) Limbs.push_back({ Parents[p], p, E });
            Solver.Setup(Parents, Limits, {}, Limbs);
            std::vector<std::uint8_t> Owned(nB, 0);
            for (int t = 0; t < nB; ++t) Owned[t] = t < int(Ctx.m_Mapping.m_Auto.m_Map.m_SourceOf.size()) && Ctx.m_Mapping.m_Auto.m_Map.m_SourceOf[t] >= 0;
            xanimation::pose Pose0; Pose0.resize(nB); for (int b = 0; b < nB; ++b) Pose0.set(b, P0[b]);
            Solver.ComputeWorld(Pose0);

            std::vector<xanimation::ik_task> Tasks; std::vector<std::string> TaskName;
            int iMoved = -1; xmath::fvec3 Target(0, 0, 0);
            if (!Move.empty())
            {
                char Bone[128] = {}; float d[3] = {};
                if (xanimation::Scan(Move.c_str(), "%127s %f %f %f", Bone, &d[0], &d[1], &d[2]) != 4) return "SuggestPose: -Move is \"Bone dx dy dz\" (centimetres)";
                iMoved = Handle(Bone);
                if (iMoved < 0) return std::format("SuggestPose: no bone or handle '{}'", Bone);
                Target = Solver.WorldPosition(iMoved) + xmath::fvec3(d[0], d[1], d[2]) * 0.01f;
                xanimation::ik_task T; T.m_Bone = iMoved; T.m_bPosition = true; T.m_Position = Target;
                Tasks.push_back(T); TaskName.push_back(std::format("{} (moved)", Names[iMoved]));
            }
            if (Pins != "none")
            {
                std::istringstream In(Pins); std::string N;
                while (In >> N)
                {
                    const int b = Handle(N);
                    if (b < 0) return std::format("SuggestPose: no bone or handle '{}' to pin", N);
                    if (b == iMoved) continue;
                    xanimation::ik_task T; T.m_Bone = b; T.m_bPosition = true; T.m_Position = Solver.WorldPosition(b);
                    T.m_bOrientation = true; T.m_Orientation = Solver.WorldRotation(b); T.m_bHard = true;
                    Tasks.push_back(T); TaskName.push_back(std::format("{} (pinned)", Names[b]));
                }
            }
            if (Tasks.empty()) return "SuggestPose: nothing to do (no -Move and no pins)";
            std::vector<xanimation::ik_task_report> Rep(Tasks.size());
            xanimation::pose PoseIK;
            const auto ResIK = Solver.Solve(Pose0, Owned, Tasks, Rep, PoseIK);
            const auto t1 = clock::now();

            // the Kimodo window: 2 s at 30 fps centred on the key (clamped at the clip's ends: those frames repeat the first / last pose)
            constexpr int W = 60, K = 30, A0 = K - 22, A1 = K + 22;
            std::vector<xmath::transform3> Win(std::size_t(W) * nB);
            int nClamped = 0;
            const double Len = double(std::max(1, nF - 1)) / FPS;
            for (int i = 0; i < W; ++i)
            {
                const double t = Seconds + double(i - K) / 30.0;
                nClamped += t < 0 || t > Len;
                const auto P = i == K ? std::vector<xmath::transform3>{} : SamplePose(*pFrames, FPS, nF, nB, t);
                for (int b = 0; b < nB; ++b) Win[std::size_t(i) * nB + b] = i == K ? PoseIK.get(b) : P[b];
            }
            kimodo_space KS; std::vector<kimodo::soma_pose> SP;
            if (!ToKimodo(Ctx, Win, W, nB, KS, SP, Err)) return "SuggestPose: " + Err;
            const int iRoot = KS.m_iRoot;
            std::vector<kimodo::constraint_set> Sets;
            for (const char* Type : { "left-hand", "right-hand", "left-foot", "right-foot" })
                Sets.push_back({ Type, { K }, { SP[K] }, { { SP[K].m_Root[0], SP[K].m_Root[2] } } });
            Sets.push_back({ "fullbody", { A0, A1 }, { SP[A0], SP[A1] }, { { SP[A0].m_Root[0], SP[A0].m_Root[2] }, { SP[A1].m_Root[0], SP[A1].m_Root[2] } } });
            kimodo::constraint_set Path{ "root2d", {}, {}, {} };
            for (int i = 0; i < W; ++i) { Path.m_Frames.push_back(i); Path.m_Smooth.push_back({ SP[i].m_Root[0], SP[i].m_Root[2] }); }
            Sets.push_back(std::move(Path));
            static int s_Count = 0;
            const auto Stem = std::format(L"{}\\suggest_{}_{}", m_Document.m_TempDir, GetCurrentProcessId(), ++s_Count);
            std::filesystem::create_directories(m_Document.m_TempDir);
            if (!kimodo::WriteConstraints(Stem + L".json", Sets, Err)) return "SuggestPose: " + Err;
            const auto t2 = clock::now();

            std::string Text = std::format("SuggestPose at {:.3f} s ({} fps clip, {} bones; {} of them keyable)\n", Seconds, FPS, nB, std::count(Owned.begin(), Owned.end(), 1));
            Text += std::format("request (Kimodo, SOMA 77, 2 s at 30 fps, key = frame {}{}):\n", K, nClamped ? std::format("; {} frames past the clip's ends repeat its first/last pose", nClamped) : "");
            Text += std::format("  explicit: left-hand, right-hand, left-foot, right-foot at frame {} from the IK-only pose (moved: {}; pinned: {})\n", K, iMoved >= 0 ? Names[iMoved] : "none", Pins);
            Text += std::format("  implicit: root path (x, z) at all {} frames from the clip; root height and heading at the key from the hand/foot sets; full-body anchors at frames {} and {} (+-0.73 s) from the clip\n", W, A0, A1);
            Text += std::format("  prompt: {}; 10 steps; raw output (no foot clean-up)\n", Prompt.empty() ? "(none)" : "\"" + Prompt + "\"");
            Text += std::format("IK-only pose (the baseline): {} iterations, all reached {}\n", ResIK.m_Iterations, ResIK.m_bAllReached);

            // the candidates
            m_Suggest = {};
            m_Suggest.m_Owned = Owned; m_Suggest.m_Original = P0; m_Suggest.m_Time = Seconds; m_Suggest.m_Sig = SuggestSignature();
            m_Suggest.m_MovedBone = iMoved >= 0 ? Names[iMoved] : ""; m_Suggest.m_Target = Target;
            for (int t = 0; t < nB && m_Suggest.m_iHips < 0; ++t) if (t < int(Ctx.m_Mapping.m_Auto.m_Map.m_SourceOf.size()) && Ctx.m_Mapping.m_Auto.m_Map.m_SourceOf[t] == iRoot) m_Suggest.m_iHips = t;
            xanimation::body_ik_settings CorrSet; CorrSet.m_TranslateBone = m_Suggest.m_iHips;     // the correction may shift the hips too (they are keyed)
            std::istringstream SeedIn(Seeds); int Seed = 0;
            while (SeedIn >> Seed)
            {
                const auto s0 = clock::now();
                const auto Bvh = std::format(L"{}_s{}.bvh", Stem, Seed);
                std::wstring P = xstrtool::To(Prompt.empty() ? std::string("A person.") : Prompt);
                for (auto& c : P) if (c == L'"' || c == L'\n' || c == L'\r') c = L' ';
                const auto Args = std::format(L"gen --prompt \"{}\" --frames {} --steps 10 --seed {} --no-postprocess --constraints \"{}.json\" --bvh \"{}\"", P, W, Seed, Stem, Bvh);
                if (!kimodo::RunBlocking(Exe, Args, Stem + L".log", 180000, Err)) return Text + "SuggestPose: " + Err;
                const auto s1 = clock::now();
                kimodo::bvh B;
                if (!B.Load(Bvh, Err)) return Text + "SuggestPose: the generated BVH could not be read: " + Err;
                if (B.m_nFrames <= K) return Text + "SuggestPose: the generated window is too short";

                // back: Kimodo's frame undone, into the SOMA skeleton's space, retargeted by the compile's own path, frame K
                const auto Back = FromKimodo(Ctx, B, KS, nB);

                // Kimodo's rotations and its hip shift (positioned keys carry it), then corrected on this skeleton
                xanimation::pose Kim = Pose0;
                for (int b = 0; b < nB; ++b) if (Owned[b]) Kim.m_Rotation[b] = Back[std::size_t(K) * nB + b].m_Rotation;
                if (m_Suggest.m_iHips >= 0) Kim.m_Position[m_Suggest.m_iHips] = Back[std::size_t(K) * nB + m_Suggest.m_iHips].m_Position;
                Solver.ComputeWorld(Kim);
                std::vector<float> KimMiss(Tasks.size());
                for (std::size_t t = 0; t < Tasks.size(); ++t) KimMiss[t] = (Solver.WorldPosition(Tasks[t].m_Bone) - Tasks[t].m_Position).Length();
                xanimation::pose Fixed;
                const auto ResC = Solver.Solve(Kim, Owned, Tasks, Rep, Fixed, CorrSet);
                float CMax = 0, CSum = 0; int CN = 0; std::string CBone;
                for (int b = 0; b < nB; ++b) if (Owned[b]) { const float a = AngleDeg(Kim.m_Rotation[b], Fixed.m_Rotation[b]); CSum += a; ++CN; if (a > CMax) { CMax = a; CBone = Names[b]; } }

                // continuity: the key frame replaced in the clip; the second difference (acceleration) around it against the clip's own
                auto Positions = [&](const xanimation::pose& P) { Solver.ComputeWorld(P); std::vector<xmath::fvec3> V(nB); for (int b = 0; b < nB; ++b) V[b] = Solver.WorldPosition(b); return V; };
                auto PoseAt = [&](double t) { xanimation::pose P; P.resize(nB); const auto S = SamplePose(*pFrames, FPS, nF, nB, t); for (int b = 0; b < nB; ++b) P.set(b, S[b]); return P; };
                const double dt = 1.0 / FPS;
                const auto Pm = Positions(PoseAt(Seconds - dt)), Pp = Positions(PoseAt(Seconds + dt)), Po = Positions(Pose0), Pc = Positions(Fixed);
                float AccO = 0, AccC = 0, Jump = 0; std::string AccBone;
                for (int b = 0; b < nB; ++b)
                {
                    if (!Owned[b]) continue;
                    const float ao = (Pp[b] - Po[b] * 2.0f + Pm[b]).Length() / float(dt * dt), ac = (Pp[b] - Pc[b] * 2.0f + Pm[b]).Length() / float(dt * dt);
                    AccO = std::max(AccO, ao);
                    if (ac > AccC) { AccC = ac; AccBone = Names[b]; }
                    Jump = std::max(Jump, (Pc[b] - Po[b]).Length());
                }
                const auto s2 = clock::now();

                suggest_candidate C; C.m_Seed = Seed;
                C.m_Pose.resize(nB); for (int b = 0; b < nB; ++b) C.m_Pose[b] = Fixed.get(b);
                std::string R = std::format("candidate {} (seed {}): Kimodo {:.0f} ms, back + correction {:.0f} ms\n", m_Suggest.m_Candidates.size(), Seed, ms(s0, s1), ms(s1, s2));
                for (std::size_t t = 0; t < Tasks.size(); ++t)
                    R += std::format("  {}: Kimodo's pose misses by {:.2f} cm; after correction {:.3f} cm{}\n", TaskName[t], KimMiss[t] * 100.0f, Rep[t].m_PosMiss * 100.0f
                        , Rep[t].m_Status == xanimation::ik_status::REACHED ? "" : std::format(" (MISSED, reasons {})", int(Rep[t].m_Reasons)));
                R += std::format("  correction: max {:.1f} deg ({}), mean {:.2f} deg over {} bones; all reached {}\n", CMax, CBone, CN ? CSum / CN : 0.0f, CN, ResC.m_bAllReached);
                R += std::format("  continuity: the key's acceleration (key replaced, neighbours from the clip) {:.1f} m/s^2 at {} (the clip's own: {:.1f}); largest move from the clip's pose {:.1f} cm\n", AccC, AccBone, AccO, Jump * 100.0f);
                C.m_Report = R;
                Text += R;
                m_Suggest.m_Candidates.push_back(std::move(C));
            }
            if (m_Suggest.m_Candidates.empty()) return Text + "SuggestPose: no seed given";
            Text += std::format("stages: IK-only {:.0f} ms, request {:.0f} ms, total {:.0f} ms. A candidate is nothing yet: SuggestPoseAccept -Layer n writes it.", ms(t0, t1), ms(t1, t2), ms(t0, clock::now()));
            return Text;
        }

        std::string m_AccAt;      // where the last MaxAcceleration found its largest value
        // the bones' model positions (metres: the skeleton's scales applied) of one frame
        std::vector<xmath::fvec3> ModelPositions(const xmath::transform3* pFrame) noexcept
        {
            const auto& Man = Desc()->m_ResolvedSkeletonBones.m_Bones; const int nB = int(Man.size());
            std::vector<std::int32_t> Par(nB); for (int b = 0; b < nB; ++b) Par[b] = Man[b].m_iParent;
            xanimation::body_ik FK; FK.Setup(Par);
            xanimation::pose P; P.resize(nB); for (int b = 0; b < nB; ++b) P.set(b, pFrame[b]);
            FK.ComputeWorld(P);
            std::vector<xmath::fvec3> V(nB); for (int b = 0; b < nB; ++b) V[b] = FK.WorldPosition(b);
            return V;
        }
        // max acceleration (m/s^2, model positions, owned bones) over the frames [f0, f1]: of the clip A, or (B given) of the motion A adds to B
        float MaxAcceleration(const std::vector<xmath::transform3>& A, int FPS, int nF, int f0, int f1, const std::vector<xmath::transform3>* pB = nullptr, int OnlyBone = -1) noexcept
        {
            const int nB = int(Desc()->m_ResolvedSkeletonBones.m_Bones.size());
            auto At = [&](int f)
            {
                auto V = ModelPositions(&A[std::size_t(f) * nB]);
                if (pB) { const auto W = ModelPositions(&(*pB)[std::size_t(f) * nB]); for (int b = 0; b < nB; ++b) V[b] = V[b] - W[b]; }
                return V;
            };
            f0 = std::max(1, f0); f1 = std::min(nF - 2, f1);
            float Max = 0; const float dt = 1.0f / float(FPS);
            if (f1 < f0) return 0;
            auto Pm = At(f0 - 1), Po = At(f0);
            for (int f = f0; f <= f1; ++f)
            {
                auto Pp = At(f + 1);
                for (int b = 0; b < nB; ++b) if (OnlyBone >= 0 ? b == OnlyBone : (m_Suggest.m_Owned.empty() || m_Suggest.m_Owned[b])) { const float a = (Pp[b] - Po[b] * 2.0f + Pm[b]).Length() / (dt * dt); if (a > Max) { Max = a; m_AccAt = std::format("frame {} {}", f, Desc()->m_ResolvedSkeletonBones.m_Bones[b].m_Name); } }
                Pm = std::move(Po); Po = std::move(Pp);
            }
            return Max;
        }

        // Refine Motion (automatic after an accept): Kimodo regenerates +-0.5 s around the key so the motion there looks natural, not just
        // interpolated. Constraints: the accepted key pose and the clip's poses at and beyond the window's edges (full body), the feet over
        // their contact frames, the root path; 25 steps, raw. Brought back, the feet pinned per frame where in contact (body_ik), written as
        // absolute keys every 3 frames on the same layer (rotations of the keyable bones + the hips' position) with the window's edges keyed
        // at the pose below (neutral), so the layer joins the clip exactly there. Writes into the layer directly: the caller makes it part of
        // its one undo step. Report: skate in contact and acceleration in the window, before and after; residuals; time.
        // Scope: [Key - Lo, Key + Hi] seconds (the adaptive caller grows it). Every other key of this layer inside the scope is an anchor:
        // a full-body constraint, kept exactly (never rewritten), and the blend meets it. The Kimodo window is stored as a take
        // (Cache\KimodoTakes\<package>\) and listed on the layer (provenance).
        int m_nPreservedFootFrames = 0;     // (C88 (2): the swing frames the last refine kept on the feet's own paths)
        int m_nPinnedIkFrames = 0; std::string m_PinnedIkNote;      // (superset item 2: pinned IK intervals sent to Kimodo; effectors Kimodo has no handle for)
        bool m_bInbetween = false;      // (KimodoInbetween running SuggestRefine: no anchor at the scope's centre)

        // The Inbetweener, step 1: Kimodo regenerates the
        // motion BETWEEN two times of a Pose layer at fixed timing - Refine Motion over that span with both edges anchored (the poses there and
        // beyond) and the middle free; every key of the layer inside the span is kept (an anchor); outside the span nothing changes; ONE undo
        // step; the report gives the skate and acceleration before and after. Another seed: Ctrl+Z, then again with -Seed.
        // Inbetweener step 2: CANDIDATES before anything is written. Each seed is generated inside a transaction that is rolled back; the
        // candidate keeps the document's before/after snapshots, its report and its SEAM at both edges (the worst bone's change of angular
        // speed across the edge frame on the composed clip, deg/s per frame, next to the same measure inside the span before the edit).
        // KimodoInbetweenAccept writes one candidate as ONE undo step - refused when the document changed since (a stale candidate).
        struct inbetween_candidate { int m_Seed = 0; std::string m_Before, m_After, m_Report; float m_SeamIn = 0, m_SeamOut = 0, m_SeamRef = 0, m_RefIn = 0, m_RefOut = 0; };
        std::pair<double, double> m_IbBand { -1.0, -1.0 };
        // the span 'Regenerate between keys' works on: the two keys around the playhead on the selected key's layer (else the top Pose layer); nullptr = ok, else why not
        const char* IbSpan(int& iL, double& A, double& B) noexcept
        {
            auto* pOv = SelectedOv(); iL = -1; A = B = -1;
            for (const auto& r : m_TLView.m_Selection) if (const auto It = m_TLRows.find(r.m_Row); It != m_TLRows.end() && It->second.m_iLayer >= 0) { iL = It->second.m_iLayer; break; }
            if (pOv && iL < 0) for (int i = int(pOv->m_Layers.size()) - 1; i >= 0; --i) if (pOv->m_Layers[std::size_t(i)].m_Kind == xanim_package_desc::layer_kind::POSE) { iL = i; break; }
            if (!pOv || iL < 0 || iL >= int(pOv->m_Layers.size())) return "No Pose layer: add one (LayerAdd -Kind Pose) and key the two poses to keep";
            const double T = m_TimeSeconds;
            for (const auto& k : pOv->m_Layers[std::size_t(iL)].m_Keys) { const double t = double(k.m_Tick) / double(xanim_package_layers::ToTick(1.0)); if (t <= T && t > A) A = t; if (t > T && (B < 0 || t < B)) B = t; }
            if (A < 0 || B < 0) return "Put the playhead between two keys of the layer: the motion between them is regenerated";
            if (B - A < 0.2) return "The two keys are closer than 0.2 s";
            if (m_K.m_Job.m_bRunning) return "Kimodo is busy";
            return nullptr;
        }
        const char* IbWhyNoUse(int i) const noexcept
        {
            if (i >= int(m_IbCands.size())) return "No such candidate: Regenerate between keys first";
            if (m_Undo.GetUndoIndex() != m_IbUndoAt) return "These candidates are out of date: the clip changed after they were made. Regenerate between keys again.";
            if (m_IbCands[std::size_t(i)].m_After.empty()) return "This candidate failed (see its report)";
            return nullptr;
        }
        std::vector<inbetween_candidate> m_IbCands; double m_IbFrom = 0, m_IbTo = 0; int m_IbLayer = -1; int m_IbUndoAt = -1; int m_IbNextSeed = 1;
        int m_IbShown = -1; int m_IbPending = 0;      // (the candidate previewed on the clip, -1 none; the button's 'Regenerating...' frames: 1 drawn, 2 run next)
        // UX 3: preview a candidate on the clip without writing it (no undo step); -1 puts the clip back as it was
        void IbShow(int i) noexcept
        {
            if (i == m_IbShown || m_IbCands.empty()) return;
            xproperty::settings::context C;
            const auto& Snap = i >= 0 ? m_IbCands[std::size_t(i)].m_After : m_IbCands[0].m_Before;
            if (!Snap.empty()) xproperty::ui::undo::ApplySnapshotFromString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), Snap, C);
            m_IbShown = i;
        }
        std::string IbDiscard() noexcept { if (m_IbCands.empty()) return "KimodoInbetweenDiscard: no candidates"; IbShow(-1); m_IbCands.clear(); return "KimodoInbetweenDiscard: candidates dropped, the clip is as it was"; }

        float SeamAt(double T) noexcept      // the worst bone's |second difference of rotation| at T, deg per frame^2 (x fps^2 = deg/s^2)
        {
            const std::vector<xmath::transform3>* pF = nullptr; int Fps = 30, n = 0; std::string E;
            if (!SuggestClipFrames(pF, Fps, n, E) || n < 3) return -1;
            auto* pDesc = Desc(); const int nB = pDesc ? int(pDesc->m_ResolvedSkeletonBones.m_Bones.size()) : 0; if (nB <= 0) return -1;
            const int f = std::clamp(int(std::lround(T * Fps)), 1, n - 2); float Worst = 0;
            for (int b = 0; b < nB; ++b)
            {
                const auto& q0 = (*pF)[std::size_t(f - 1) * nB + b].m_Rotation; const auto& q1 = (*pF)[std::size_t(f) * nB + b].m_Rotation; const auto& q2 = (*pF)[std::size_t(f + 1) * nB + b].m_Rotation;
                Worst = std::max(Worst, std::fabs(AngleDeg(q1, q2) - AngleDeg(q0, q1)));
            }
            return Worst;
        }
        std::string KimodoInbetweenCandidates(int iLayer, double From, double To, const std::vector<int>& Seeds) noexcept
        {
            auto* pDesc = Desc(); if (!pDesc) return "KimodoInbetween: nothing loaded";
            xproperty::settings::context C;
            auto Snap = [&] { return xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), C); };
            const auto Before = Snap();
            const float Ref = std::max(SeamAt(0.5 * (From + To)), 0.0f), RefIn = std::max(SeamAt(From), 0.0f), RefOut = std::max(SeamAt(To), 0.0f);     // (the take's own at the edges: the fair yardstick)
            IbShow(-1); m_IbCands.clear(); m_IbFrom = From; m_IbTo = To; m_IbLayer = iLayer;
            std::string Out = std::format("KimodoInbetween: {} candidate(s) for {:.2f}-{:.2f} s (nothing written; KimodoInbetweenAccept -Candidate i). Seam = the worst bone's jump in angular speed at the edge (deg/s per frame); the take before at the edges: in {:.2f}, out {:.2f}\n", Seeds.size(), From, To, RefIn * 30.0f, RefOut * 30.0f);
            for (const int Seed : Seeds)
            {
                const int UndoAt = m_Undo.GetUndoIndex();
                const auto R = KimodoInbetween(iLayer, From, To, Seed);
                inbetween_candidate Cd; Cd.m_Seed = Seed; Cd.m_Before = Before; Cd.m_Report = R; Cd.m_SeamRef = Ref; Cd.m_RefIn = RefIn; Cd.m_RefOut = RefOut;
                if (R.starts_with("KimodoInbetween: done")) { Cd.m_After = Snap(); Cd.m_SeamIn = SeamAt(From); Cd.m_SeamOut = SeamAt(To); }
                while (m_Undo.GetUndoIndex() > UndoAt) m_Undo.Undo();      // (rolled back: a candidate is never written)
                xproperty::ui::undo::ApplySnapshotFromString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), Before, C);
                const bool bOk = !Cd.m_After.empty();
                Out += std::format("  candidate {}: seed {} - {}{}\n", m_IbCands.size(), Seed, bOk ? std::format("seam in {:.2f}, out {:.2f} - {}", Cd.m_SeamIn * 30.0f, Cd.m_SeamOut * 30.0f, Cd.m_SeamIn <= std::max(1.5f * RefIn, RefIn + 2.0f / 30.0f) && Cd.m_SeamOut <= std::max(1.5f * RefOut, RefOut + 2.0f / 30.0f) ? "seams PASS" : "seams FAIL (over 1.5x the take's own at that edge)") : "FAILED: ", bOk ? "" : R);
                m_IbCands.push_back(std::move(Cd));
            }
            m_IbUndoAt = m_Undo.GetUndoIndex();
            return Out;
        }
        std::string KimodoInbetweenAccept(int i) noexcept
        {
            if (i < 0 || i >= int(m_IbCands.size()) || m_IbCands[std::size_t(i)].m_After.empty()) return "KimodoInbetweenAccept: no such candidate (KimodoInbetween -Seeds first)";
            IbShow(-1);
            xproperty::settings::context C;
            const auto Now = xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), C);
            const auto& Cd = m_IbCands[std::size_t(i)];
            if (Now != Cd.m_Before) return "KimodoInbetweenAccept: the candidate is stale - the clip changed since it was made; run KimodoInbetween again";
            const auto R = m_Undo.Execute(std::format("SnapshotEdit -Label {} -Before {} -After {}", xeditor::Quote(std::format("In-between {:.2f}-{:.2f} s (seed {})", m_IbFrom, m_IbTo, Cd.m_Seed)), xeditor::Quote(Cd.m_Before), xeditor::Quote(Cd.m_After)));
            m_IbCands.clear(); m_IbShown = -1;
            return std::format("KimodoInbetweenAccept: candidate {} written (one undo step){}", i, R.empty() ? "" : " - " + R);
        }

        std::string KimodoInbetween(int iLayer, double From, double To, int Seed) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || !pDesc) return "KimodoInbetween: select a clip first";
            if (iLayer < 0 || iLayer >= int(pOv->m_Layers.size())) return "KimodoInbetween: no such layer";
            if (To - From < 0.2) return "KimodoInbetween: the span is shorter than 0.2 s - select two keys further apart";
            std::string Err; auto* pCtx = KimodoRetargetCtx(Err); if (!pCtx) return "KimodoInbetween: " + Err;
            const auto& Man = pDesc->m_ResolvedSkeletonBones.m_Bones; const int nB = int(Man.size());
            std::vector<xmath::transform3> Own; { const std::vector<xmath::transform3>* pF = nullptr; int Fps = 30, n = 0; if (!SuggestClipFrames(pF, Fps, n, Err)) return "KimodoInbetween: " + Err; Own = *pF; }
            const auto Keep = m_Suggest;
            m_Suggest = {}; m_Suggest.m_Time = 0.5 * (From + To); m_Suggest.m_Owned.assign(std::size_t(nB), 0);
            for (int t = 0; t < nB; ++t) m_Suggest.m_Owned[t] = t < int(pCtx->m_Mapping.m_Auto.m_Map.m_SourceOf.size()) && pCtx->m_Mapping.m_Auto.m_Map.m_SourceOf[t] >= 0;
            {   // the hips (Kimodo's root drives their translation): by slot
                std::vector<std::int32_t> Par(nB); std::vector<std::string> Names(nB); std::vector<std::string_view> V(nB); xanimation::pose Rest; Rest.resize(nB);
                for (int b = 0; b < nB; ++b) { Par[b] = Man[b].m_iParent; Names[b] = Man[b].m_Name; Rest.m_Position[b] = Man[b].m_RestPosition; Rest.m_Scale[b] = Man[b].m_RestScale; Rest.m_Rotation[b] = xmath::fquat(Man[b].m_RestRotX, Man[b].m_RestRotY, Man[b].m_RestRotZ, Man[b].m_RestRotW).NormalizeSafeCopy(); }
                for (int b = 0; b < nB; ++b) V[b] = Names[b];
                const auto Sl = xanimation::details::BuildSlots(xanimation::skeleton_view{ Par }, V, Rest);
                if (const auto It = Sl.m_Bones.find({ xanimation::bone_slot::HIPS, xanimation::bone_side::NONE }); It != Sl.m_Bones.end()) m_Suggest.m_iHips = It->second[0];
            }
            if (m_Suggest.m_iHips < 0) { m_Suggest = Keep; return "KimodoInbetween: the hips were not recognized from the bone names"; }
            std::string Report;
            m_bInbetween = true;
            const auto R = DirectOneStep(std::format("In-between {:.2f}-{:.2f} s", From, To), [&](desc&) -> std::string
            { return SuggestRefine(iLayer, Seed, 0.5 * (To - From), 0.5 * (To - From), std::format("in-between {:.2f}-{:.2f} s (seed {})", From, To, Seed), Own, Report, Err) ? std::string() : Err; });
            m_bInbetween = false; m_Suggest = Keep;
            return std::format("KimodoInbetween: {} {:.2f}-{:.2f} s, seed {}{}\n{}", R.empty() || R == "no change" ? "done" : R, From, To, Seed, R == "no change" ? " (no change)" : "", Report);
        }

        bool SuggestRefine(int iLayer, int Seed, double Lo, double Hi, const std::string& Why, const std::vector<xmath::transform3>& Own, std::string& Report, std::string& Err) noexcept
        {
            using clock = std::chrono::steady_clock;
            const auto t0 = clock::now();
            auto ms = [](clock::time_point a, clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
            auto* pOv = SelectedOv(); auto* pS = SelectedSource(); auto* pDesc = Desc();
            if (!pOv || !pS || !pDesc) { Err = "select a clip first"; return false; }
            const auto Exe = kimodo::FindExe();
            if (Exe.empty()) { Err = "xkimodo.exe not found"; return false; }
            auto* pCtx = KimodoRetargetCtx(Err);
            if (!pCtx) return false;
            const std::vector<xmath::transform3>* pFrames = nullptr; int FPS = 30, nF = 0;
            if (!SuggestClipFrames(pFrames, FPS, nF, Err)) return false;
            const auto Accepted = *pFrames;                                   // the clip with the accepted key (before the refine)
            const auto& Man = pDesc->m_ResolvedSkeletonBones.m_Bones;
            const int nB = int(Man.size());
            std::vector<std::int32_t> Parents(nB); std::vector<std::string> Names(nB); std::vector<std::string_view> Views(nB); xanimation::pose Rest; Rest.resize(nB);
            for (int b = 0; b < nB; ++b)
            {
                Parents[b] = Man[b].m_iParent; Names[b] = Man[b].m_Name;
                Rest.m_Position[b] = Man[b].m_RestPosition; Rest.m_Scale[b] = Man[b].m_RestScale;
                Rest.m_Rotation[b] = xmath::fquat(Man[b].m_RestRotX, Man[b].m_RestRotY, Man[b].m_RestRotZ, Man[b].m_RestRotW).NormalizeSafeCopy();
            }
            for (int b = 0; b < nB; ++b) Views[b] = Names[b];
            const auto Slots = xanimation::details::BuildSlots(xanimation::skeleton_view{ Parents }, Views, Rest);
            auto SlotBone = [&](xanimation::bone_slot S, xanimation::bone_side D) { const auto It = Slots.m_Bones.find({ S, D }); return It == Slots.m_Bones.end() ? -1 : It->second[0]; };
            const int Feet[2] = { SlotBone(xanimation::bone_slot::FOOT, xanimation::bone_side::LEFT), SlotBone(xanimation::bone_slot::FOOT, xanimation::bone_side::RIGHT) };
            if (Feet[0] < 0 || Feet[1] < 0) { Err = "the feet were not recognized from the bone names"; return false; }
            const int iHips = m_Suggest.m_iHips;

            // the window at 30 fps: the scope [A, B] around the key K plus a 0.5 s margin each side; every frame keyed (the feet held)
            constexpr int Mg = 15, Step = 1;
            int Rl = std::max(2, int(std::lround(Lo * 30.0))), Rh = std::max(2, int(std::lround(Hi * 30.0)));
            // a window longer than Kimodo's limit is generated as overlapping windows, stitched (below)
            const int W = Rl + Rh + 2 * Mg + 1, K = Mg + Rl, A = K - Rl, B = K + Rh;
            const double Key = m_Suggest.m_Time;
            // the layer's other keys inside the scope: anchors (kept, constrained, met by the blend)
            std::set<std::int64_t> UserTicks; std::vector<int> Anchors = m_bInbetween ? std::vector<int>{ A, B } : std::vector<int>{ A, K, B };     // (KimodoInbetween: the span's middle is free)
            for (const auto& k : pOv->m_Layers[iLayer].m_Keys)
            {
                const int f = K + int(std::lround((double(k.m_Tick) / double(xanim_package_layers::ToTick(1.0)) - Key) * 30.0));
                if (std::abs(double(k.m_Tick) / double(xanim_package_layers::ToTick(1.0)) - Key) < 1e-6) continue;   // the accepted key
                if (f <= A || f >= B) continue;
                UserTicks.insert(k.m_Tick); Anchors.push_back(f);
            }
            std::sort(Anchors.begin(), Anchors.end()); Anchors.erase(std::unique(Anchors.begin(), Anchors.end()), Anchors.end());
            std::vector<xmath::transform3> Win(std::size_t(W) * nB);
            for (int i = 0; i < W; ++i)
            {
                const auto P = SamplePose(Accepted, FPS, nF, nB, Key + double(i - K) / 30.0);
                std::copy(P.begin(), P.end(), Win.begin() + std::size_t(i) * nB);
            }
            // the feet's model positions over the window, in hip heights (the contacts' units)
            xanimation::body_ik FK; FK.Setup(Parents);
            auto World = [&](const xmath::transform3* pF, std::vector<xmath::fvec3>& P, std::vector<xmath::fquat>* pR = nullptr)
            {
                xanimation::pose Q; Q.resize(nB); for (int b = 0; b < nB; ++b) Q.set(b, pF[b]);
                FK.ComputeWorld(Q); P.resize(nB); if (pR) pR->resize(nB);
                for (int b = 0; b < nB; ++b) { P[b] = FK.WorldPosition(b); if (pR) (*pR)[b] = FK.WorldRotation(b); }
            };
            std::vector<xmath::fvec3> P; World(&Win[std::size_t(K) * nB], P);
            const float HipH = std::max(1e-3f, iHips >= 0 ? P[iHips].m_Y - std::min(P[Feet[0]].m_Y, P[Feet[1]].m_Y) : 1.0f);
            std::vector<std::vector<std::uint8_t>> InContact(2, std::vector<std::uint8_t>(W, 0));
            std::vector<xmath::fvec3> FootPos[2]; std::vector<xmath::fquat> FootRot[2];
            for (int s = 0; s < 2; ++s) { FootPos[s].resize(W); FootRot[s].resize(W); }
            for (int i = 0; i < W; ++i)
            {   // the feet where the clip itself had them (before the accept: its falloff slides them), the pins and the contacts
                const auto Po = Own.size() == Accepted.size() ? SamplePose(Own, FPS, nF, nB, Key + double(i - K) / 30.0) : std::vector<xmath::transform3>(Win.begin() + std::size_t(i) * nB, Win.begin() + std::size_t(i + 1) * nB);
                std::vector<xmath::fquat> Rw; World(Po.data(), P, &Rw); for (int s = 0; s < 2; ++s) { FootPos[s][i] = P[Feet[s]]; FootRot[s][i] = Rw[Feet[s]]; }
            }
            // superset item 2, INTERVAL constraints on any handle: an IK key with Pinned holds its effector until that effector's next key;
            // inside the scope those frames go to Kimodo as an end-effector constraint (hands, feet, hips: Kimodo's handles), so the body
            // is generated reaching for it; any other effector (head, ...) is held by the IK compose after, and the report says so
            struct pin_span { const char* m_Kimodo; int m_F0, m_F1; };
            std::vector<pin_span> PinSpans; m_PinnedIkNote.clear();
            {
                const std::pair<int, const char*> Ee[] = { { Feet[0], "LeftFoot" }, { Feet[1], "RightFoot" }, { SlotBone(xanimation::bone_slot::HAND, xanimation::bone_side::LEFT), "LeftHand" }
                                                         , { SlotBone(xanimation::bone_slot::HAND, xanimation::bone_side::RIGHT), "RightHand" }, { iHips, "Hips" } };
                auto ToF = [&](std::int64_t Tick) { return K + int(std::lround((double(Tick) / double(xanim_package_layers::ToTick(1.0)) - Key) * 30.0)); };
                for (const auto& L : pOv->m_Layers)
                    for (const auto& k : L.m_IkKeys)
                    {
                        if (!k.m_bPinned) continue;
                        std::int64_t Next = std::numeric_limits<std::int64_t>::max();
                        for (const auto& k2 : L.m_IkKeys) if (k2.m_Effector == k.m_Effector && k2.m_Tick > k.m_Tick) Next = std::min(Next, k2.m_Tick);
                        const int f0 = std::max(A, ToF(k.m_Tick)), f1 = std::min(B, Next == std::numeric_limits<std::int64_t>::max() ? B : ToF(Next) - 1);
                        if (f0 > f1) continue;
                        const auto It = std::find(Names.begin(), Names.end(), k.m_Effector); const int b = It == Names.end() ? -1 : int(It - Names.begin());
                        const char* pK = nullptr; for (const auto& [eb, en] : Ee) if (eb >= 0 && eb == b) pK = en;
                        if (pK) PinSpans.push_back({ pK, f0, f1 });
                        else if (m_PinnedIkNote.find(k.m_Effector) == std::string::npos) m_PinnedIkNote += (m_PinnedIkNote.empty() ? "" : ", ") + k.m_Effector;
                    }
            }
            auto Skate = [&](const std::vector<xmath::fvec3>& Pos, std::vector<std::uint8_t>* pMark) -> float     // mean skate (hip heights/s) of the contacts inside the refined frames
            {
                std::vector<xmath::fvec3> N(Pos.size()); for (std::size_t i = 0; i < Pos.size(); ++i) N[i] = Pos[i] * (1.0f / HipH);
                float Sum = 0; int n = 0;
                for (const auto& C : xanimation::FindContacts(N, 30.0f))
                {
                    if (pMark) for (int f = C.m_First; f <= C.m_Last; ++f) (*pMark)[f] = 1;
                    if (C.m_Last < A || C.m_First > B) continue;
                    Sum += C.m_Skate; ++n;
                }
                return n ? Sum / n : 0.0f;
            };
            const float SkateBefore = 0.5f * (Skate(FootPos[0], &InContact[0]) + Skate(FootPos[1], &InContact[1]));

            // the clip's own poses every 0.5 s away from the key: constraints AND blend anchors (Kimodo meets a constraint with a local jerk;
            // anchored, the motion meets the clip there smoothly), so a wide scope keeps the clip's intent instead of drifting into another motion
            const auto KeyAnchors = Anchors;                                               // the edges, the key, the user's other keys
            for (int f = A + 15; f < B - 7; f += 15) if (std::abs(f - K) >= 15) Anchors.push_back(f);
            std::sort(Anchors.begin(), Anchors.end()); Anchors.erase(std::unique(Anchors.begin(), Anchors.end()), Anchors.end());

            // The windows: one when the scope fits Kimodo's limit, else overlapping windows (a quarter of a window of overlap, at most 2 s),
            // each generated on its own (the constraints of the frames it covers, its own Kimodo space) and stored as a take; the overlaps
            // crossfade with a zero-slope weight. Kimodo's 10 s is per take, never per result.
            const int MaxW = std::max(30, m_RefineMaxFrames);
            std::vector<std::pair<int, int>> Chunks;
            if (W <= MaxW) Chunks.push_back({ 0, W });
            else
            {
                const int Ov = std::min(60, MaxW / 4), Stride = MaxW - Ov;
                for (int c0 = 0;; c0 += Stride) { const int s = std::min(c0, W - MaxW); Chunks.push_back({ s, s + MaxW }); if (s + MaxW >= W) break; }
            }
            static int s_Count = 0;
            m_nPreservedFootFrames = 0; m_nPinnedIkFrames = 0;
            std::filesystem::create_directories(m_Document.m_TempDir);
            const auto t1 = clock::now();
            std::vector<std::vector<xmath::transform3>> Gen(Chunks.size());
            int nFootFrames = 0;
            for (std::size_t ci = 0; ci < Chunks.size(); ++ci)
            {
                const int c0 = Chunks[ci].first, c1 = Chunks[ci].second, n = c1 - c0;
                const std::vector<xmath::transform3> Wc(Win.begin() + std::size_t(c0) * nB, Win.begin() + std::size_t(c1) * nB);
                kimodo_space KS; std::vector<kimodo::soma_pose> SP;
                if (!ToKimodo(*pCtx, Wc, n, nB, KS, SP, Err)) return false;
                // C88 (2) preserve-trajectory: the clip before the edit over the same frames, in the same Kimodo space (its first frame is outside
                // the edit's scope, so the space matches; checked), so a swinging foot is constrained to where it went before the edit
                std::vector<kimodo::soma_pose> SPo; bool bPreserve = false;
                if (m_PT.m_bPreserveFeet && Own.size() == Accepted.size())
                {
                    std::vector<xmath::transform3> Wo(std::size_t(n) * nB);
                    for (int i = 0; i < n; ++i) { const auto Po = SamplePose(Own, FPS, nF, nB, Key + double(c0 + i - K) / 30.0); std::copy(Po.begin(), Po.end(), Wo.begin() + std::size_t(i) * nB); }
                    kimodo_space KSo; std::string E2;
                    bPreserve = ToKimodo(*pCtx, Wo, n, nB, KSo, SPo, E2) && (KSo.m_Origin - KS.m_Origin).Length() < 0.01f && std::abs(KSo.m_Norm.Dot(KS.m_Norm)) > 0.9999f;
                }
                auto Root2 = [&](int i) { return std::array<float, 2>{ SP[i].m_Root[0], SP[i].m_Root[2] }; };
                std::vector<kimodo::constraint_set> Sets;
                // full body inside this window, at most 20 (Kimodo's guidance): the edges just outside the scope, the key and the user's keys
                // first, then the clip every 0.5 s
                std::vector<int> Full;
                for (int f : { A - 3, B + 3 }) if (f >= c0 && f < c1) Full.push_back(f);
                for (int f : KeyAnchors) if (f >= c0 && f < c1) Full.push_back(f);
                for (int f : Anchors) if (f >= c0 && f < c1 && Full.size() < 20) Full.push_back(f);
                std::sort(Full.begin(), Full.end()); Full.erase(std::unique(Full.begin(), Full.end()), Full.end());
                kimodo::constraint_set FB{ "fullbody", {}, {}, {} };
                for (int f : Full) { FB.m_Frames.push_back(f - c0); FB.m_Poses.push_back(SP[f - c0]); FB.m_Smooth.push_back(Root2(f - c0)); }
                if (!FB.m_Frames.empty()) Sets.push_back(std::move(FB));
                const int a = std::max(A, c0), b = std::min(B, c1 - 1);
                const int FootStride = std::max(2, (b - a) / 16 + 1);                      // at most ~16 contact frames per foot (Kimodo's guidance)
                for (int s = 0; s < 2; ++s)
                {
                    kimodo::constraint_set Set{ s ? "right-foot" : "left-foot", {}, {}, {} };
                    const bool bKeep = bPreserve && K >= c0 && K < c1 && (FootPos[s][K] - [&] { std::vector<xmath::fvec3> Q; World(&Win[std::size_t(K) * nB], Q); return Q[Feet[s]]; }()).Length() < 0.01f;
                    for (int f = a; f <= b && Set.m_Frames.size() < 16; f += FootStride)
                    {
                        if (f == K) continue;
                        if (InContact[s][f]) { Set.m_Frames.push_back(f - c0); Set.m_Poses.push_back(SP[f - c0]); Set.m_Smooth.push_back(Root2(f - c0)); }
                        else if (bKeep) { Set.m_Frames.push_back(f - c0); Set.m_Poses.push_back(SPo[f - c0]); Set.m_Smooth.push_back(Root2(f - c0)); ++m_nPreservedFootFrames; }
                    }
                    nFootFrames += int(Set.m_Frames.size());
                    if (!Set.m_Frames.empty()) Sets.push_back(std::move(Set));
                }
                for (const auto& Ps : PinSpans)      // (the pinned IK intervals in this window, at most ~16 frames each: Kimodo's guidance)
                {
                    kimodo::constraint_set Set{ "end-effector", {}, {}, {} }; Set.m_Joints = { Ps.m_Kimodo };
                    const int p0 = std::max(Ps.m_F0, c0), p1 = std::min(Ps.m_F1, c1 - 1), St = std::max(1, (p1 - p0) / 16 + 1);
                    for (int f = p0; f <= p1; f += St) if (f != K) { Set.m_Frames.push_back(f - c0); Set.m_Poses.push_back(SP[f - c0]); Set.m_Smooth.push_back(Root2(f - c0)); }
                    m_nPinnedIkFrames += int(Set.m_Frames.size());
                    if (!Set.m_Frames.empty()) Sets.push_back(std::move(Set));
                }
                kimodo::constraint_set Path{ "root2d", {}, {}, {} };
                for (int i = 0; i < n; ++i) { Path.m_Frames.push_back(i); Path.m_Smooth.push_back(Root2(i)); }
                Sets.push_back(std::move(Path));
                const auto Stem = std::format(L"{}\\refine_{}_{}", m_Document.m_TempDir, GetCurrentProcessId(), ++s_Count);
                if (!kimodo::WriteConstraints(Stem + L".json", Sets, Err)) return false;
                const auto Bvh = Stem + L".bvh";
                const int TakeSeed = std::max(1, Seed) + int(ci);
                const auto Args = std::format(L"gen --prompt \"A person.\" --frames {} --steps 25 --seed {} --no-postprocess --constraints \"{}.json\" --bvh \"{}\"", n, TakeSeed, Stem, Bvh);
                if (!kimodo::RunBlocking(Exe, Args, Stem + L".log", 180000, Err)) return false;
                kimodo::bvh Bv;
                if (!Bv.Load(Bvh, Err)) return false;
                if (Bv.m_nFrames < n) { Err = "the generated window is too short"; return false; }
                Gen[ci] = FromKimodo(*pCtx, Bv, KS, nB);

                // the window is a take: stored (never regenerated) and listed on the layer (provenance; the Kimodo layer kind shows it later)
                const auto Dir = ProjectPath() / L"Cache" / L"KimodoTakes" / std::format(L"{:016X}", m_Document.m_Guid.m_Instance.m_Value);
                std::error_code Ec; std::filesystem::create_directories(Dir, Ec);
                const auto Name = std::format("refine_{:%Y%m%d_%H%M%S}_{}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()), s_Count);
                std::filesystem::copy_file(Bvh, Dir / (xstrtool::To(Name) + L".bvh"), std::filesystem::copy_options::overwrite_existing, Ec);
                std::filesystem::copy_file(Stem + L".json", Dir / (xstrtool::To(Name) + L".json"), std::filesystem::copy_options::overwrite_existing, Ec);
                const double T0 = Key + double(c0 - K) / 30.0, Ta = Key + double(a - K) / 30.0, Tb = Key + double(b - K) / 30.0;
                xanim_package_desc::layer_take Tk;
                Tk.m_File = Name; Tk.m_Prompt = "A person."; Tk.m_Seed = TakeSeed; Tk.m_Steps = 25;
                Tk.m_Start = xanim_package_layers::ToTick(std::max(0.0, Ta)); Tk.m_End = xanim_package_layers::ToTick(Tb);
                Tk.m_Offset = xanim_package_layers::ToTick(T0);
                Tk.m_Why = Chunks.size() > 1 ? std::format("{} (window {} of {}, stitched)", Why, ci + 1, Chunks.size()) : Why;
                if (std::FILE* fp = xanimation::OpenW((Dir / (xstrtool::To(Name) + L".take.txt")).c_str(), L"wb"))
                {
                    const auto T = std::format("prompt: {}\nseed: {}\nsteps: {}\nframes: {} at 30 fps (frame 0 = clip {:.3f} s)\nkeys made: clip {:.3f} .. {:.3f} s\nclip: {}\nwhy: {}\n"
                        , Tk.m_Prompt, Tk.m_Seed, Tk.m_Steps, n, T0, Ta, Tb, pOv->m_OriginalName, Tk.m_Why);
                    std::fwrite(T.data(), 1, T.size(), fp); std::fclose(fp);
                }
                if (Ec) { Err = std::format("the take could not be stored in {}: {}", xstrtool::To(Dir.wstring()), Ec.message()); return false; }
                pOv->m_Layers[iLayer].m_Takes.push_back(Tk);
            }
            const auto t2 = clock::now();
            // stitched: a frame covered by two windows crossfades from the earlier to the later with a zero-slope (smootherstep) weight
            std::vector<xmath::transform3> Back(std::size_t(W) * nB);
            for (int f = 0; f < W; ++f)
            {
                int j = 0; while (j + 1 < int(Chunks.size()) && Chunks[j + 1].first <= f) ++j;
                const auto* pB = &Gen[j][std::size_t(f - Chunks[j].first) * nB];
                auto* pOut = &Back[std::size_t(f) * nB];
                if (j > 0 && f < Chunks[j - 1].second)
                {
                    const int s = Chunks[j].first, e = Chunks[j - 1].second;
                    float u = float(f - s + 1) / float(e - s + 1); u = u * u * u * (u * (u * 6.0f - 15.0f) + 10.0f);
                    const auto* pA = &Gen[j - 1][std::size_t(f - Chunks[j - 1].first) * nB];
                    for (int b = 0; b < nB; ++b)
                    {
                        pOut[b] = pB[b];
                        pOut[b].m_Rotation = xmath::fquat::Slerp(pA[b].m_Rotation, pB[b].m_Rotation, u).NormalizeCopy();
                        pOut[b].m_Position = pA[b].m_Position + (pB[b].m_Position - pA[b].m_Position) * u;
                    }
                }
                else std::copy(pB, pB + nB, pOut);
            }

            // per refined frame: Kimodo's rotations (keyable bones) and hips, the feet pinned where in contact
            xanimation::body_ik Solver;
            std::vector<xanimation::two_bone_chain> Limbs;
            for (int E : Feet) if (const int p = Parents[E]; p >= 0 && Parents[p] >= 0) Limbs.push_back({ Parents[p], p, E });
            Solver.Setup(Parents, {}, {}, Limbs);
            xanimation::body_ik_settings Set;     // the hips stay: a per-frame hips solve jitters (each pinned frame alone); the legs reach
            const auto& Owned = m_Suggest.m_Owned;
            auto& Keys = pOv->m_Layers[iLayer].m_Keys;
            auto PutKey = [&](const std::string& Bone, std::int64_t Tick, const xmath::fquat& Q, const xmath::fvec3* pPos)
            {
                xanim_package_desc::layer_pose_key* pK = nullptr;
                for (auto& k : Keys) if (k.m_Bone == Bone && k.m_Tick == Tick) { pK = &k; break; }
                if (!pK) { Keys.emplace_back(); pK = &Keys.back(); pK->m_Tick = Tick; pK->m_Bone = Bone; }
                const auto N = Q.NormalizeCopy();
                pK->m_X = N.m_X; pK->m_Y = N.m_Y; pK->m_Z = N.m_Z; pK->m_W = N.m_W; pK->m_bOffset = false; pK->m_bStep = false;
                if (pPos) { pK->m_bPosition = true; pK->m_PX = pPos->m_X; pK->m_PY = pPos->m_Y; pK->m_PZ = pPos->m_Z; }
            };
            // The refined motion before the pins, frames [A, B] (the rest of Ref is the clip):
            // 1. offset blending: Kimodo's constraints are soft (cm off the anchors); its error at the anchors (the edges, the key, the user's
            //    other keys) is spread between them linearly, then the difference is faded in from each anchor with a zero-slope envelope, so
            //    the motion keeps Kimodo's shape and meets every anchor exactly;
            // 2. the difference smoothed in time ([1 2 1]/4, 3 passes, the anchors held): raw diffusion frames jitter, and a second
            //    difference (acceleration) amplifies that
            std::vector<xmath::transform3> Ref = Win;
            {
                auto Smooth5 = [](float u) { u = std::clamp(u, 0.0f, 1.0f); return u * u * u * (u * (u * 6.0f - 15.0f) + 10.0f); };
                std::vector<std::uint8_t> IsAnchor(W, 0); for (int f : Anchors) IsAnchor[f] = 1;
                for (int b = 0; b < nB; ++b)
                {
                    if (!Owned[b] && b != iHips) continue;
                    std::vector<xmath::fvec3> E(W), EP(W), D(W), DP(W);
                    for (int f = A; f <= B; ++f)
                    {
                        const auto& Bb = Back[std::size_t(f) * nB + b]; const auto& Wb = Win[std::size_t(f) * nB + b];
                        E[f] = xanimation::details::LogQ(Bb.m_Rotation * Wb.m_Rotation.ConjugateCopy()); EP[f] = Bb.m_Position - Wb.m_Position;
                    }
                    for (std::size_t s = 0; s + 1 < Anchors.size(); ++s)
                    {
                        const int a = Anchors[s], c = Anchors[s + 1];
                        for (int f = a; f <= c; ++f)
                        {
                            const float u = float(f - a) / float(std::max(1, c - a));
                            const float Env = Smooth5(u / 0.4f) * Smooth5((1.0f - u) / 0.4f);
                            D[f]  = (E[f]  - E[a]  * (1.0f - u) - E[c]  * u) * (Owned[b] ? Env : 0.0f);
                            DP[f] = (EP[f] - EP[a] * (1.0f - u) - EP[c] * u) * (b == iHips ? Env : 0.0f);
                        }
                    }
                    // the hips much smoother (~0.13 s): Kimodo's hip path jitters more than the clip's momentum allows; the limbs keep its detail
                    const int nPass = b == iHips ? 40 : 3;
                    for (int pass = 0; pass < nPass; ++pass)
                    {
                        auto D2 = D, DP2 = DP;
                        for (int f = A + 1; f < B; ++f)
                        {
                            if (IsAnchor[f]) continue;
                            D2[f] = (D[f - 1] + D[f] * 2.0f + D[f + 1]) * 0.25f; DP2[f] = (DP[f - 1] + DP[f] * 2.0f + DP[f + 1]) * 0.25f;
                        }
                        D = D2; DP = DP2;
                    }
                    for (int f = A + 1; f < B; ++f)
                    {
                        if (IsAnchor[f]) continue;
                        auto& O = Ref[std::size_t(f) * nB + b]; const auto& Wb = Win[std::size_t(f) * nB + b];
                        if (Owned[b]) O.m_Rotation = (xanimation::details::ExpV(D[f]) * Wb.m_Rotation).NormalizeCopy();
                        if (b == iHips) O.m_Position = Wb.m_Position + DP[f];
                    }
                }
            }
            // Balance (big edits): on quasi-static frames whose centre of mass falls outside the planted feet, the hips move horizontally to
            // bring it over them (aiming 15 % past the nearest edge); the shift smoothed in time and zero at every anchor - the key (its lean
            // is the user's intent), the user's keys, the clip's anchors and the edges. A few passes: the legs' IK takes part of the shift.
            int nBalanced = 0; float MaxShift = 0;
            if (iHips >= 0 && Parents[iHips] >= 0)
            {
                const auto Rig = xanimation::MakeHumanoidRealismRig(xanimation::skeleton_view{ Parents }, Views, Rest);
                std::vector<std::uint8_t> IsAnchor(W, 0); for (int f : Anchors) IsAnchor[f] = 1;
                // the centre of mass of a pose (model space) and how far it falls outside the planted feet at frame f (0 inside)
                auto ComOf = [&](const std::vector<xmath::fvec3>& Pp) { xmath::fvec3 C(0, 0, 0); float M = 0; for (int b = 0; b < nB; ++b) if (Rig.m_Mass[b] > 0) { C = C + (Rig.m_MassTip[b] >= 0 ? (Pp[b] + Pp[Rig.m_MassTip[b]]) * 0.5f : Pp[b]) * Rig.m_Mass[b]; M += Rig.m_Mass[b]; } return M > 0 ? C * (1.0f / M) : C; };
                auto Outside = [&](int f, const std::vector<xmath::fvec3>& Pp, const xmath::fvec3& C, std::array<float, 2>* pNr)
                {
                    std::vector<std::array<float, 2>> Pts;
                    for (int s = 0; s < 2; ++s) if (InContact[s][f]) { Pts.push_back({ FootPos[s][f].m_X, FootPos[s][f].m_Z }); if (Rig.m_Toes[s] >= 0) Pts.push_back({ Pp[Rig.m_Toes[s]].m_X, Pp[Rig.m_Toes[s]].m_Z }); }
                    return Pts.empty() ? 0.0f : xanimation::details::OutsideHull(Pts, { C.m_X, C.m_Z }, pNr);
                };
                // the clip's own imbalance at each frame (a walk leans out of its support by itself: only what the edit adds is corrected)
                std::vector<float> ClipOut(W, 0.0f);
                if (Own.size() == Accepted.size())
                    for (int f = A; f <= B; ++f) { const auto Po = SamplePose(Own, FPS, nF, nB, Key + double(f - K) / 30.0); std::vector<xmath::fvec3> Pp; World(Po.data(), Pp); ClipOut[f] = Outside(f, Pp, ComOf(Pp), nullptr); }
                if (int(Rig.m_Mass.size()) == nB)
                    for (int it = 0; it < 3; ++it)
                    {
                        std::vector<std::vector<xmath::fvec3>> Pw(W); std::vector<std::vector<xmath::fquat>> Rw(W); std::vector<xmath::fvec3> Com(W, xmath::fvec3(0, 0, 0));
                        for (int f = 0; f < W; ++f) { World(&Ref[std::size_t(f) * nB], Pw[f], &Rw[f]); Com[f] = ComOf(Pw[f]); }
                        std::vector<xmath::fvec3> S(W, xmath::fvec3(0, 0, 0));
                        int nOut = 0;
                        for (int f = std::max(A, 1); f <= std::min(B, W - 2); ++f)
                        {
                            if (IsAnchor[f]) continue;
                            const auto Ac = (Com[f + 1] - Com[f] * 2.0f + Com[f - 1]) * (900.0f / HipH);
                            if (std::hypot(Ac.m_X, Ac.m_Z) > 0.5f) continue;                       // not quasi-static (the realism measure's rule)
                            std::array<float, 2> Nr{};
                            const float Out = Outside(f, Pw[f], Com[f], &Nr), Excess = Out - ClipOut[f] - 0.02f * HipH;
                            if (Excess <= 0) continue;                                           // no worse than the clip there
                            const auto Dir = xmath::fvec3(Nr[0] - Com[f].m_X, 0, Nr[1] - Com[f].m_Z) * (1.0f / std::max(1e-6f, Out));
                            S[f] = Dir * (Excess * 1.15f);
                            ++nOut;
                        }
                        if (!nOut) break;
                        nBalanced = std::max(nBalanced, nOut);
                        for (int pass = 0; pass < 40; ++pass)               // smooth (~0.13 s, like the hips' path), the anchors held at zero
                        {
                            auto S2 = S;
                            for (int f = A + 1; f < B; ++f) if (!IsAnchor[f]) S2[f] = (S[f - 1] + S[f] * 2.0f + S[f + 1]) * 0.25f;
                            S = S2;
                        }
                        for (int f = A + 1; f < B; ++f)
                        {
                            if (IsAnchor[f] || S[f].LengthSq() < 1e-12f) continue;
                            MaxShift = std::max(MaxShift, S[f].Length());
                            // world -> the hips' local units: its parent's rotation, and the scale between its local offset and its world offset
                            auto& H = Ref[std::size_t(f) * nB + iHips];
                            const int p = Parents[iHips];
                            const float Lw = (Pw[f][iHips] - Pw[f][p]).Length(), Ll = H.m_Position.Length();
                            const float Sc = (Lw > 1e-6f && Ll > 1e-6f) ? Lw / Ll : 1.0f;
                            H.m_Position = H.m_Position + Rw[f][p].ConjugateCopy() * (S[f] * (1.0f / Sc));
                        }
                    }
            }

            if (m_bInbetween)       // (Inbetweener: a seam budget INSIDE the span - the first and last 4 frames ease from the take as it plays to the
                                    // generated motion, smoothstep; the entry seam was about twice the take's own without it, 2026-11-26)
                for (int f = A + 1; f < B; ++f)
                {
                    constexpr int Kb = 4; const int d = std::min(f - A, B - f); if (d > Kb) continue;
                    const float u = float(d) / float(Kb + 1), w = u * u * (3.0f - 2.0f * u);
                    const auto Po = SamplePose(Accepted, FPS, nF, nB, Key + double(f - K) / 30.0);
                    for (int b = 0; b < nB; ++b) { auto& O = Ref[std::size_t(f) * nB + b]; O.m_Rotation = xmath::fquat::Slerp(Po[b].m_Rotation, O.m_Rotation, w).NormalizeSafeCopy(); O.m_Position = Po[b].m_Position + (O.m_Position - Po[b].m_Position) * w; }
                }
            float PinMax = 0; int nKeys = 0, nFrames = 0;
            for (int f = A; f <= B; f += Step)
            {
                const double t = Key + double(f - K) / 30.0;
                if (t < 0.0) continue;                                           // before the clip's start
                const auto Tick = xanim_package_layers::ToTick(t);
                if ((f == K && !m_bInbetween) || UserTicks.count(Tick)) continue;     // the accepted key and the user's keys stay as they are (an in-between has no key at its centre)
                if (f == A || f == B)
                {   // the edges: the motion as it plays there now (the layer joins it exactly)
                    for (int b = 0; b < nB; ++b) if (Owned[b] || b == iHips) { const auto& Wb = Win[std::size_t(f) * nB + b]; PutKey(Names[b], Tick, Wb.m_Rotation, b == iHips ? &Wb.m_Position : nullptr); ++nKeys; }
                    continue;
                }
                xanimation::pose Kim; Kim.resize(nB); for (int b = 0; b < nB; ++b) Kim.set(b, Ref[std::size_t(f) * nB + b]);
                std::vector<xanimation::ik_task> Tasks;
                for (int s = 0; s < 2; ++s)
                    if (InContact[s][f]) { xanimation::ik_task T; T.m_Bone = Feet[s]; T.m_bPosition = true; T.m_Position = FootPos[s][f]; T.m_bOrientation = true; T.m_Orientation = FootRot[s][f]; T.m_bHard = true; Tasks.push_back(T); }
                xanimation::pose Fixed = Kim;
                if (!Tasks.empty())
                {
                    std::vector<xanimation::ik_task_report> Rep(Tasks.size());
                    Solver.Solve(Kim, Owned, Tasks, Rep, Fixed, Set);
                    for (const auto& r : Rep) PinMax = std::max(PinMax, r.m_PosMiss);
                }
                for (int b = 0; b < nB; ++b) if (Owned[b] || b == iHips) { PutKey(Names[b], Tick, Fixed.m_Rotation[b], b == iHips ? &Fixed.m_Position[b] : nullptr); ++nKeys; }
                ++nFrames;
            }
            const auto t3 = clock::now();

            // after: the clip as the stack plays it now
            const std::vector<xmath::transform3>* pAfter = nullptr; int FPSa = 30, nFa = 0;
            if (!SuggestClipFrames(pAfter, FPSa, nFa, Err)) return false;
            std::vector<xmath::fvec3> AfterFeet[2];
            for (int s = 0; s < 2; ++s) AfterFeet[s].resize(W);
            float KeyMiss = 0;
            for (int i = 0; i < W; ++i)
            {
                const auto Pp = SamplePose(*pAfter, FPSa, nFa, nB, Key + double(i - K) / 30.0);
                World(Pp.data(), P);
                for (int s = 0; s < 2; ++s) AfterFeet[s][i] = P[Feet[s]];
                if (i == K) for (int b = 0; b < nB; ++b) if (Owned[b]) KeyMiss = std::max(KeyMiss, AngleDeg(Pp[b].m_Rotation, Win[std::size_t(K) * nB + b].m_Rotation));
            }
            const float SkateAfter = 0.5f * (Skate(AfterFeet[0], nullptr) + Skate(AfterFeet[1], nullptr));
            Report = std::format("refine scope -{:.2f} .. +{:.2f} s ({} frames as {} Kimodo window(s) of up to {} frames{}, 25 steps, {} anchors): {} frames keyed ({} keys), feet pinned on {} contact frames (pins within {:.3f} cm), {} swing frames kept on their own paths; "
                                 "skate in contact {:.4f} -> {:.4f} hip heights/s; the key kept within {:.4f} deg; balance: the hips shifted on {} still frames (max {:.1f} cm); time: request {:.0f} ms, Kimodo {:.0f} ms, back + keys {:.0f} ms{}"
                , double(K - A) / 30.0, double(B - K) / 30.0, W, Chunks.size(), MaxW, Chunks.size() > 1 ? ", stitched" : "", Anchors.size(), nFrames, nKeys, nFootFrames - m_nPreservedFootFrames, PinMax * 100.0f, m_nPreservedFootFrames, SkateBefore, SkateAfter, KeyMiss, nBalanced, MaxShift * 100.0f, ms(t0, t1), ms(t1, t2), ms(t2, t3)
                , (m_nPinnedIkFrames ? std::format("; pinned IK intervals: {} frames sent to Kimodo", m_nPinnedIkFrames) : std::string()) + (m_PinnedIkNote.empty() ? std::string() : "; pinned " + m_PinnedIkNote + " held by IK after (Kimodo's handles are the hands, feet and hips)"));
            return true;
        }

        // A candidate as keys on a Pose layer: every keyable bone it turns by more than 0.05 degrees from the pose below that layer, and the
        // hips' translation (Kimodo's shift). One undo step. The layer's falloff and smooth curve blend the change in and out.
        std::string SuggestPoseAccept(int iLayer, int iCand, bool bRefine = true) noexcept
        {
            auto* pOv = SelectedOv(); auto* pDesc = Desc();
            if (!pOv || !pDesc) return "SuggestPoseAccept: select a clip first";
            if (iCand < 0 || iCand >= int(m_Suggest.m_Candidates.size())) return "SuggestPoseAccept: no such candidate (SuggestPose first)";
            if (m_Suggest.m_Sig != SuggestSignature()) return "SuggestPoseAccept: the candidate is stale (the clip or its layers changed since): SuggestPose again";
            if (iLayer < 0 || iLayer >= int(pOv->m_Layers.size()) || pOv->m_Layers[iLayer].m_Kind != xanim_package_desc::layer_kind::POSE) return "SuggestPoseAccept: -Layer is not a Pose layer of the selected clip";
            if (iLayer != int(pOv->m_Layers.size()) - 1) return "SuggestPoseAccept: the Pose layer must be the clip's top layer (a layer above it would change the result)";
            const auto& C = m_Suggest.m_Candidates[iCand];
            const auto& Man = pDesc->m_ResolvedSkeletonBones.m_Bones;
            const int nB = int(Man.size());
            if (int(C.m_Pose.size()) != nB) return "SuggestPoseAccept: the skeleton changed since the candidate";
            // One undo step for the whole accept: the keys are written one by one (each reads the stack the previous ones made), then those
            // steps are rolled back and replayed as one snapshot edit (the snapshot keeps enums since C57)
            // the motion around the key before the keys (for the continuity report)
            std::vector<xmath::transform3> FramesBefore; int FPSb = 30, nFb = 0;
            { const std::vector<xmath::transform3>* pF = nullptr; std::string E0; if (SuggestClipFrames(pF, FPSb, nFb, E0)) FramesBefore = *pF; }
            const int UndoAt = m_Undo.GetUndoIndex();
            xproperty::settings::context SnapCtx;
            const auto Before = xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), SnapCtx);
            int nSteps = 0;
            int nKeys = 0; std::string Err;
            for (int b = 0; b < nB; ++b)
            {
                if (!m_Suggest.m_Owned[b]) continue;
                xmath::fquat Below;
                if (!RotationBelow(iLayer, b, m_Suggest.m_Time, Below, Err)) return "SuggestPoseAccept: " + Err;
                if (AngleDeg(Below, C.m_Pose[b].m_Rotation) < 0.05f) continue;
                const auto R = PoseKey(iLayer, Man[b].m_Name, m_Suggest.m_Time, (C.m_Pose[b].m_Rotation * Below.ConjugateCopy()).NormalizeCopy(), false);
                if (!R.starts_with("PoseKey: layer")) return "SuggestPoseAccept: " + R;
                ++nKeys; nSteps += R.find(" added ") != std::string::npos ? 7 : 4;      // PoseKey's SetProperty steps (a new key: size, tick, bone, x y z w)
            }
            std::string HipsNote;
            if (const int h = m_Suggest.m_iHips; h >= 0 && h < nB)
            {
                xmath::fquat BQ; xmath::fvec3 BP;
                if (!TransformBelow(iLayer, h, m_Suggest.m_Time, BQ, BP, Err)) return "SuggestPoseAccept: " + Err;
                const auto Move = C.m_Pose[h].m_Position - BP;                       // local units (the rig's: cm on a 0.01-scaled rig)
                // the same shift in model space (metres): the candidate with its hips and with the position below
                auto With = C.m_Pose; With[h].m_Position = BP;
                const float Model = (ModelPositions(C.m_Pose.data())[h] - ModelPositions(With.data())[h]).Length();
                if (Model > 1e-5f)
                {
                    const auto R = PoseKey(iLayer, Man[h].m_Name, m_Suggest.m_Time, (C.m_Pose[h].m_Rotation * BQ.ConjugateCopy()).NormalizeCopy(), false, &Move);
                    if (!R.starts_with("PoseKey: layer")) return "SuggestPoseAccept: " + R;
                    HipsNote = std::format("; hips moved {:.2f} cm", Model * 100.0f);
                }
            }
            // the motion around the key made natural (Kimodo), in the same undo step
            // the motion around the key made natural (Kimodo), as far as realism needs: the smallest scope (+-0.5 s, +-1, +-2, the whole
            // clip) whose motion is no worse than the clip's own (skate, acceleration, the hips' momentum, joint limits; balance advisory)
            std::string RefineNote;
            bool bRefined = false;
            {
                std::vector<std::int32_t> Par(nB); std::vector<std::string> Nm(nB); std::vector<std::string_view> Vw(nB); xanimation::pose RestP; RestP.resize(nB);
                for (int b = 0; b < nB; ++b)
                {
                    Par[b] = Man[b].m_iParent; Nm[b] = Man[b].m_Name; RestP.m_Position[b] = Man[b].m_RestPosition; RestP.m_Scale[b] = Man[b].m_RestScale;
                    RestP.m_Rotation[b] = xmath::fquat(Man[b].m_RestRotX, Man[b].m_RestRotY, Man[b].m_RestRotZ, Man[b].m_RestRotW).NormalizeSafeCopy();
                }
                for (int b = 0; b < nB; ++b) Vw[b] = Nm[b];
                const xanimation::skeleton_view SV{ Par };
                // the joint limits: the skeleton's own compiled limits when it has them (JointLimits On), else the Humanoid v1 preset
                std::vector<xanimation::joint_limit> Lim;
                std::string LimitsFrom = xanimation::humanoid_v1_name_v;
                if (auto* pSk = m_SkeletonRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_SkeletonRef); pSk && pSk->m_nJoints == nB && pSk->m_nBones == nB)
                {
                    Lim.resize(nB);
                    for (int b = 0; b < nB; ++b) Lim[b] = xskeleton_joints::FromRuntime(pSk->m_pJoints[b], pSk->m_pBoneRests[b].m_RestPose.m_Rotation.NormalizeSafeCopy());
                    LimitsFrom = "the skeleton's own";
                }
                else Lim = xanimation::HumanoidJointPresetV1(SV, Vw, RestP);
                const auto Rig = xanimation::MakeHumanoidRealismRig(SV, Vw, RestP, std::move(Lim));
                const double Key = m_Suggest.m_Time, Dur = double(std::max(1, nFb - 1)) / double(std::max(1, FPSb));
                const int fk = int(std::lround(Key * FPSb));
                const auto OwnFrames = FramesBefore.empty() ? xanimation::realism_frames{} : xanimation::MeasureRealismFrames(Rig, FramesBefore, nB, nFb, float(FPSb));
                // judged frame by frame against the clip at the same moment (+-3 frames): a wider scope cannot hide the edit's own fault
                // behind a worse moment elsewhere in the clip. Margins: 25 % + a floor (noise, not realism).
                const bool bOwnLimits = LimitsFrom != xanimation::humanoid_v1_name_v;     // reviewed limits decide; the unreviewed preset only informs
                float LastScore = 0;                                                     // how far the last judged scope is from passing (0: passes)
                auto Judge = [&](double Lo, double Hi, std::string& Line) -> std::vector<std::string>
                {
                    const std::vector<xmath::transform3>* pA = nullptr; int FPSa = 30, nFa = 0; std::string E1;
                    std::vector<std::string> Fails;
                    if (FramesBefore.empty() || !SuggestClipFrames(pA, FPSa, nFa, E1) || nFa != nFb) { Line = "not measured"; return Fails; }
                    const int f0 = fk - int(std::lround(Lo * FPSb)) - 3, f1 = fk + int(std::lround(Hi * FPSb)) + 3;
                    // the user's key is intent: what its pose itself asks for (a joint excess, a lean) is allowed within the layer's 0.5 s
                    // falloff of it; the refine must not add to it
                    const auto Cmp = xanimation::CompareRealism(xanimation::MeasureRealismFrames(Rig, *pA, nB, nFa, float(FPSa)), OwnFrames, f0, f1, {}, fk, int(std::lround(0.5 * FPSb)));
                    auto M = [&](const xanimation::realism_margin& m) { return m.m_Frame < 0 ? std::string("-") : std::format("{:.3f} vs {:.3f} at {:.2f} s", m.m_Edit, m.m_Clip, double(m.m_Frame) / FPSb); };
                    Line = std::format("worst against the clip at the same moment - skate {} hip h/s, acceleration {} m/s^2, hips {} m/s^2, limits ({}) {} deg, balance [advisory] {} hip h"
                        , M(Cmp.m_Skate), M(Cmp.m_Acc), M(Cmp.m_Hips), LimitsFrom, M(Cmp.m_Limit), M(Cmp.m_Balance));
                    if (!bOwnLimits) Line += " (limits from the preset, not reviewed for this skeleton: advisory)";
                    LastScore = 0;
                    auto Fail = [&](const xanimation::realism_margin& m, float Floor, const char* pName) { if (m.m_Value > 0) { Fails.push_back(pName); LastScore += m.m_Value / Floor; } };
                    const xanimation::realism_floors Fl;
                    Fail(Cmp.m_Skate, Fl.m_Skate, "foot skate");
                    Fail(Cmp.m_Acc, Fl.m_Acc, "acceleration");
                    Fail(Cmp.m_Hips, Fl.m_Hips, "hips momentum");
                    if (bOwnLimits) Fail(Cmp.m_Limit, Fl.m_Limit, "joint limits");
                    Fail(Cmp.m_Balance, Fl.m_Balance, "balance");
                    return Fails;
                };
                auto Join = [](const std::vector<std::string>& V) { std::string S; for (const auto& s : V) S += (S.empty() ? "" : ", ") + s; return S; };
                if (!bRefine)
                {
                    std::string Line; const auto F = Judge(0.5, 0.5, Line);
                    RefineNote = std::format("; no refine; +-0.5 s: {}{}", Line, F.empty() ? "" : " - worse than the clip: " + Join(F));
                }
                else
                {
                    const auto KeysBefore = pOv->m_Layers[iLayer].m_Keys; const auto TakesBefore = pOv->m_Layers[iLayer].m_Takes;
                    struct scope { double Lo, Hi; std::string Name; };
                    std::vector<scope> Scopes;
                    for (double r : { 0.5, 1.0, 2.0 }) if (r < Key || r < Dur - Key) Scopes.push_back({ std::min(r, Key), std::min(r, Dur - Key), std::format("+-{} s", r) });
                    Scopes.push_back({ Key, Dur - Key, "the whole clip" });
                    std::string Why;
                    std::size_t Best = 0; float BestScore = 1e30f; std::string BestFails;
                    for (std::size_t i = 0; i < Scopes.size(); ++i)
                    {
                        const auto& S = Scopes[i];
                        pOv->m_Layers[iLayer].m_Keys = KeysBefore; pOv->m_Layers[iLayer].m_Takes = TakesBefore;      // each scope from the accepted state
                        std::string Rep, RErr, Line;
                        if (!SuggestRefine(iLayer, C.m_Seed, S.Lo, S.Hi, std::format("refine after Suggest Pose at {:.2f} s, scope {}{}", Key, S.Name, Why), FramesBefore, Rep, RErr))
                        {
                            pOv->m_Layers[iLayer].m_Keys = KeysBefore; pOv->m_Layers[iLayer].m_Takes = TakesBefore;
                            RefineNote += "; refine skipped: " + RErr; bRefined = false; break;
                        }
                        bRefined = true;
                        const auto F = Judge(S.Lo, S.Hi, Line);
                        RefineNote += std::format("; scope {}: {} - {} [{}]", S.Name, F.empty() ? "passes" : "worse than the clip: " + Join(F), Line, Rep);
                        if (F.empty()) { RefineNote += std::format("; chosen scope: {}", S.Name); break; }
                        if (LastScore < BestScore) { BestScore = LastScore; Best = i; BestFails = Join(F); }
                        Why = " (a smaller scope failed: " + Join(F) + ")";
                        if (i + 1 == Scopes.size())
                        {   // no scope passes: the least worse one (wider is not better when the refine itself adds the fault)
                            if (Best != i)
                            {
                                pOv->m_Layers[iLayer].m_Keys = KeysBefore; pOv->m_Layers[iLayer].m_Takes = TakesBefore;
                                std::string Rep2, RErr2;
                                if (!SuggestRefine(iLayer, C.m_Seed, Scopes[Best].Lo, Scopes[Best].Hi, std::format("refine after Suggest Pose at {:.2f} s, scope {} (no scope passed: the least worse)", Key, Scopes[Best].Name), FramesBefore, Rep2, RErr2))
                                { pOv->m_Layers[iLayer].m_Keys = KeysBefore; pOv->m_Layers[iLayer].m_Takes = TakesBefore; RefineNote += "; refine skipped: " + RErr2; bRefined = false; break; }
                            }
                            RefineNote += std::format("; chosen scope: {} (no scope passes; the least worse: {})", Scopes[Best].Name, BestFails);
                        }
                    }
                }
            }
            if (m_Undo.GetUndoIndex() > UndoAt || bRefined)
            {
                const auto After = xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), SnapCtx);
                while (m_Undo.GetUndoIndex() > UndoAt) m_Undo.Undo();
                xproperty::ui::undo::ApplySnapshotFromString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), Before, SnapCtx);    // the refine wrote outside the history
                if (auto E = m_Undo.Execute(std::format("SnapshotEdit -Label {} -Before {} -After {}", xeditor::Quote(std::format("Suggest Pose: {} keys", nKeys)), xeditor::Quote(Before), xeditor::Quote(After))); !E.empty())
                    return "SuggestPoseAccept: the keys could not be made one undo step: " + E;
                nSteps = 1;
            }
            // what the stack now plays at the key, against the candidate
            const std::vector<xmath::transform3>* pFrames = nullptr; int FPS = 30, nF = 0;
            if (!SuggestClipFrames(pFrames, FPS, nF, Err)) return std::format("SuggestPoseAccept: {} keys written ({} undo steps); the check could not run: {}", nKeys, nSteps, Err);
            const auto Now = SamplePose(*pFrames, FPS, nF, nB, m_Suggest.m_Time);
            float Max = 0; std::string MaxBone;
            for (int b = 0; b < nB; ++b) if (m_Suggest.m_Owned[b]) { const float a = AngleDeg(Now[b].m_Rotation, C.m_Pose[b].m_Rotation); if (a > Max) { Max = a; MaxBone = Man[b].m_Name; } }
            float HipsMiss = 0;
            if (const int h = m_Suggest.m_iHips; h >= 0 && h < nB) HipsMiss = (ModelPositions(Now.data())[h] - ModelPositions(C.m_Pose.data())[h]).Length();
            // continuity: the largest acceleration within +-1 s of the key, before and after, and that of the motion the layer adds (its falloff
            // and smooth curve ease the change in and out)
            const int fk = int(std::lround(m_Suggest.m_Time * FPS));
            const bool bSame = FramesBefore.size() == pFrames->size();
            const float AccB = bSame ? MaxAcceleration(FramesBefore, FPSb, nFb, fk - FPSb, fk + FPSb) : -1.0f;
            const float AccA = MaxAcceleration(*pFrames, FPS, nF, fk - FPS, fk + FPS);
            const float AccD = bSame ? MaxAcceleration(*pFrames, FPS, nF, fk - FPS, fk + FPS, &FramesBefore) : -1.0f;
            const std::string AccDAt = m_AccAt;
            int iMovedBone = -1; for (int b = 0; b < nB; ++b) if (Man[b].m_Name == m_Suggest.m_MovedBone) iMovedBone = b;
            // locality: the largest change of any bone more than 0.6 s from the key (the falloff keeps a pose local; the old ramp reached the clip's ends)
            float Far = 0;
            if (bSame)
                for (int f = 0; f < nF; ++f)
                {
                    if (std::abs(f - fk) <= int(0.6 * FPS)) continue;
                    const auto Pa = ModelPositions(&(*pFrames)[std::size_t(f) * nB]), Pb = ModelPositions(&FramesBefore[std::size_t(f) * nB]);
                    for (int b = 0; b < nB; ++b) Far = std::max(Far, (Pa[b] - Pb[b]).Length());
                }
            std::string Moved = std::format("; change beyond 0.6 s of the key {:.3f} cm", Far * 100.0f);
            if (bSame && iMovedBone >= 0)
                Moved += std::format("; the moved {}: added motion max {:.2f} m/s^2 ({}), the clip's own {:.2f}", m_Suggest.m_MovedBone, MaxAcceleration(*pFrames, FPS, nF, fk - FPS, fk + FPS, &FramesBefore, iMovedBone), m_AccAt
                                   , MaxAcceleration(FramesBefore, FPSb, nFb, fk - FPSb, fk + FPSb, nullptr, iMovedBone));
            m_Suggest.m_Sig = SuggestSignature();      // the keys just written are the candidate's own
            return std::format("SuggestPoseAccept: {} keys on layer {} ({} undo steps){}; the stack at the key against the candidate: max {:.4f} deg ({}), hips {:.3f} cm; acceleration within 1 s of the key: before {:.1f}, after {:.1f} m/s^2; of the added motion {:.1f} m/s^2 ({}; key frame {})"
                , nKeys, iLayer, nSteps, HipsNote, Max, MaxBone, HipsMiss * 100.0f, AccB, AccA, AccD, AccDAt, fk) + Moved + RefineNote;
        }

        //----------------------------------------------------------------------------------------
        // Posing (posing v2 P1/P2): handles in the viewport at hands, feet, head and hips; a drag is full-body IK from the pose at the
        // playhead (feet in contact pinned, the pins held, the skeleton's limits when it has them), released = keys on the top Pose layer
        // (made when missing), ONE undo step (SuggestPoseAccept's key writer, no refine: the user's pose exactly; the layer's smooth curve and
        // falloff blend it in). A bone's tip handle turns that bone alone (FK). S = Suggest Pose for the same handles; Tab / Enter / Esc.
        //----------------------------------------------------------------------------------------
        struct pose_rig
        {
            std::vector<std::int32_t>               m_Par;
            std::vector<std::string>                m_Names;
            xanimation::pose                        m_Rest;
            int                                     m_LH = -1, m_RH = -1, m_LF = -1, m_RF = -1, m_Head = -1, m_Hips = -1;
            std::vector<std::uint8_t>               m_Owned;        // the bones a drag may turn: all but the roots
            std::vector<xanimation::joint_limit>    m_Lim;          // the skeleton's compiled limits (JointLimits On), else empty: free
            std::vector<xanimation::two_bone_chain> m_Limbs;
            std::vector<xmath::fvec3>               m_AttachM;      // a handle's point in its bone's frame, model units (palm, sole; 0: the joint)
            std::vector<xmath::fvec3>               m_AttachB;      // the same in the bone's own units (body_ik's ik_task::m_Attach: scaled like the bone)
            std::vector<xanimation::solid_part>     m_Parts;        // the solid body while posing: a capsule per part of a person (trunk, head, limbs, hands, feet), else made from the bones (PartsFromBones); empty: not solid
            bool                                    m_bBoneParts = false;   // the parts were made from the bones (not a person's)
            bool                                    m_bRagdollParts = false;    // the parts are the character's own ragdoll's shapes (fitted to its skin)
            std::vector<xmath::fvec3>               m_ScaleW;       // each bone's model-space scale at rest (a grabbed point's model units into the bone's own)
            int count() const noexcept { return int(m_Par.size()); }
            int Find(std::string_view N) const noexcept
            {
                if (N == "LeftHand") return m_LH; if (N == "RightHand") return m_RH; if (N == "LeftFoot") return m_LF; if (N == "RightFoot") return m_RF;
                if (N == "Head") return m_Head; if (N == "Hips") return m_Hips;
                for (int b = 0; b < count(); ++b) if (m_Names[b] == N) return b;
                return -1;
            }
            const char* Alias(int b) const noexcept
            {
                return b == m_LH ? "LeftHand" : b == m_RH ? "RightHand" : b == m_LF ? "LeftFoot" : b == m_RF ? "RightFoot" : b == m_Head ? "Head" : b == m_Hips ? "Hips" : nullptr;
            }
            std::string Name(int b) const { const char* a = Alias(b); return a ? a : (b >= 0 && b < count() ? m_Names[b] : std::string("?")); }
            std::vector<int> Effectors() const { std::vector<int> E; for (int b : { m_LH, m_RH, m_LF, m_RF, m_Head, m_Hips }) if (b >= 0) E.push_back(b); return E; }
        };
        struct pose_tool
        {
            bool                                m_bOn = false;
            pose_rig                            m_Rig; std::size_t m_RigKey = 0;
            std::set<int>                       m_Pins;                 // handles pinned by the user
            bool                                m_bAutoPins = true;     // the feet in contact at the playhead pinned too
            bool                                m_bSolid = true;        // the body solid while posing: no part in the floor or in another part (solid_pose)
            xanimation::solid_pose_report       m_SolidRep;             // the last solid solve's
            bool                                m_bWarmSolve = false;   // PoseSolve's solid solve starts from the last one's keep-outs (set by a drag's frames)
            xmath::fvec3                        m_LastTarget{ 1e30f, 0, 0 };    // the target the drag's last solve had (no solve again while it stays)
            bool                                m_bNewDrag = true;      // the next drag frame is a new drag's first (cold, its times counted afresh)
            int                                 m_DragSolves = 0;       // this drag's solves, their time (ms) and the slowest
            double                              m_DragMs = 0, m_DragMaxMs = 0, m_LastSolveMs = 0;
            xanimation::solid_pose              m_Solid;
            // grab anywhere: a press on a part of the body (not a handle) becomes a drag of that point once the mouse moves; a click selects the bone
            int                                 m_Press = -1;           // the part pressed (into m_Rig.m_Parts), until the mouse moves or is released
            ImVec2                              m_PressAt{ 0, 0 };
            xmath::fvec3                        m_PressAttachM{ 0, 0, 0 };   // the point pressed, in its bone's frame (model units)
            bool                                m_bGrabPoint = false;   // the drag holds m_GrabAttachB of the bone, not its handle
            xmath::fvec3                        m_GrabAttachB{ 0, 0, 0 };
            int                                 m_PartHover = -1;       // the part under the mouse (drawn lit)
            xmath::fvec3                        m_PartHit{ 0, 0, 0 };   // where, drawn space
            xmath::fvec3                        m_PartA{ 0, 0, 0 }, m_PartB{ 0, 0, 0 };    // its segment, drawn space
            bool                                m_bPreserveFeet = true; // C88 (2): an edit's refine keeps each foot on its own path while it swings (contacts stay pinned) - the hips move, the feet keep stepping
            int                                 m_Drag = -1;            // the handle being dragged
            bool                                m_bFK = false;          // the drag turns that one bone (its tip handle)
            int                                 m_FKBone = -1;          // the bone selected for FK
            xanimation::pose                    m_Base;                 // the pose at the playhead when the drag began
            std::set<int>                       m_DragPins;
            double                              m_Time = 0;
            xmath::fvec3                        m_Offset{ 0, 0, 0 };    // drawn - model (root motion shown)
            xmath::fvec3                        m_Plane{ 0, 0, 0 }, m_Normal{ 0, 0, 1 }, m_Start{ 0, 0, 0 }, m_Target{ 0, 0, 0 };    // drawn space
            xanimation::pose                    m_Preview; bool m_bPreview = false;
            double                              m_PreviewTime = 0;      // where the preview pose would be keyed (C88 (3): the edit scope)
            std::string                         m_Note;                 // the last drag: reached / missed by x cm: why
            int                                 m_LastEff = -1;
            std::vector<xmath::transform3>      m_Copy;
            int                                 m_Cand = -1;            // the Suggest candidate previewed
            char                                m_Prompt[128] = "";
            int                                 m_Hover = -1; bool m_bHoverTip = false;
            std::vector<std::pair<int, ImVec2>> m_Screen;               // the handles as drawn last frame (bone, screen)
            ImVec2                              m_TipScreen{ -1, -1 };
            std::string                         m_ContactText;          // the contacts found (feet), for the info
            std::set<int>                       m_Unpinned;             // feet in contact the user unpinned (auto pins they override)
            std::vector<std::pair<int, std::pair<ImVec2, ImVec2>>> m_PinBoxes;   // the pin icons as drawn last frame (handle, box)
            int                                 m_PinHover = -1;
            std::map<int, xmath::fvec3>         m_HandleAt;             // the handles as drawn (drawn space: palm, sole, else the joint)
            bool                                m_bAutoKey = true;      // edits write keys; off: an edit is a pending pose (shown) that K keys
            xanimation::pose                    m_PendingPose; bool m_bPending = false; double m_PendingTime = 0;
            bool                                m_bGizmo = true;        // the selected bone's rotate gizmo
            bool                                m_bGizmoUsing = false, m_bGizmoCancelled = false;
            xanimation::pose                    m_GizmoBase; double m_GizmoTime = 0;
        } m_PT;

        // The compiled ragdoll fitted to the PreviewSkin (the project's Ragdoll descriptors name their skin), else none
        // The compiled ragdoll fitted to the character (the project's Ragdoll descriptors name their skin: the PreviewSkin's, else one whose skin is
        // bound to this package's skeleton; two of them: the first by name, the same one every time), else none
        const xragdoll::ragdoll* RagdollForPose(const auto* pDesc, bool& bPending) noexcept
        {
            bPending = false; if (!pDesc) return nullptr;
            if (m_PoseRagdollRef.empty())
            {
                const std::uint64_t Preview = pDesc->m_PreviewSkin.m_Instance.m_Value, Bones = m_SkeletonRef.m_Instance.m_Value;
                if (!Preview && !Bones) return nullptr;
                std::vector<std::pair<std::filesystem::path, std::uint64_t>> All; std::error_code Ec;      // (each ragdoll and its skin)
                for (auto It = std::filesystem::recursive_directory_iterator(ProjectPath() / L"Descriptors" / L"Ragdoll", Ec); !Ec && It != std::filesystem::recursive_directory_iterator(); It.increment(Ec))
                {
                    if (It->path().filename() != L"Descriptor.txt") continue;
                    std::ifstream In(It->path()); std::string L;
                    while (std::getline(In, L)) if (L.find("\"Ragdoll/Skin\"") != std::string::npos)
                    {   // ;full_guid #<instance> #<type>
                        const auto p = L.find("full_guid #"); std::uint64_t Skin = 0; if (p != std::string::npos) { const char* q = L.data() + p + 11; (void)std::from_chars(q, L.data() + L.size(), Skin, 16); }
                        if (Skin) All.push_back({ It->path().parent_path(), Skin }); break;
                    }
                }
                std::sort(All.begin(), All.end());
                std::uint64_t Skin = 0; for (const auto& [P, S] : All) if (Preview && S == Preview) { Skin = S; break; }
                if (!Skin && Bones) for (const auto& [P, S] : All)
                {
                    xrsc::geom_skin R; R.m_Instance.m_Value = S; bool bOurs = false;
                    if (auto* pG = xresource::g_Mgr.getResource(R))
                    {   // (its skeleton is ours, or one with our bones by name in our order: a skin that imported its own copy of the skeleton - Lily's)
                        auto Sk = pG->getSkeletonRef(); bOurs = Sk.m_Instance.m_Value == Bones; xresource::g_Mgr.ReleaseRef(R);
                        if (!bOurs && !Sk.empty())
                        {
                            const auto& Man = pDesc->m_ResolvedSkeletonBones.m_Bones; xrsc::skeleton K; K.m_Instance = Sk.m_Instance;
                            if (auto* pK = xresource::g_Mgr.getResource(K)) { const auto N = pK->getBoneNames(); bOurs = N.size() == Man.size() && !Man.empty(); for (std::size_t b = 0; bOurs && b < N.size(); ++b) bOurs = N[b].m_NameHash == Man[b].m_NameHash; xresource::g_Mgr.ReleaseRef(K); }
                            else { bPending = true; if (std::none_of(m_PoseSkelTries.begin(), m_PoseSkelTries.end(), [&](const auto& T) { return T.m_Instance.m_Value == K.m_Instance.m_Value; })) m_PoseSkelTries.push_back(K); else xresource::g_Mgr.ReleaseRef(K); }
                        }
                    }
                    else { bPending = true; if (std::none_of(m_PoseSkinTries.begin(), m_PoseSkinTries.end(), [&](const auto& T) { return T.m_Instance.m_Value == S; })) m_PoseSkinTries.push_back(R); else xresource::g_Mgr.ReleaseRef(R); }      // (not loaded yet: asked again next picture. Lily's skin was not, and she posed with a person's capsules)
                    if (bOurs) { Skin = S; break; }
                }
                if (!Skin) { if (m_PoseRagdollWait % 60 == 0) { std::printf("[Pose] no ragdoll for this character yet (%d of the project's, %s)\n", int(All.size()), bPending ? "skins still loading" : "none fitted to its skin"); std::fflush(stdout); } return nullptr; }
                for (const auto& [P, S] : All) if (S == Skin)
                {
                    std::uint64_t Id = 0; const auto N = P.stem().string(); (void)std::from_chars(N.data(), N.data() + N.size(), Id, 16);
                    if (Id) { m_PoseRagdollRef.m_Instance.m_Value = Id; break; }
                }
                if (m_PoseRagdollRef.empty()) return nullptr;
            }
            for (auto& R : m_PoseSkinTries) xresource::g_Mgr.ReleaseRef(R); m_PoseSkinTries.clear(); for (auto& R : m_PoseSkelTries) xresource::g_Mgr.ReleaseRef(R); m_PoseSkelTries.clear();
            const auto* p = xresource::g_Mgr.getResource(m_PoseRagdollRef); bPending = !p;
            if (m_PoseRagdollWait % 60 == 0) { std::printf("[Pose] the character's ragdoll: %016llX, %s\n", (unsigned long long)m_PoseRagdollRef.m_Instance.m_Value, p ? "loaded" : "still loading"); std::fflush(stdout); }
            return p;
        }

        bool PoseRig(std::string& Err) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) { Err = "nothing loaded"; return false; }
            const auto& Man = pDesc->m_ResolvedSkeletonBones.m_Bones;
            const int nB = int(Man.size());
            if (nB == 0) { Err = "the skeleton's bones are not known yet (compile the package)"; return false; }
            auto* pSk = m_SkeletonRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_SkeletonRef);
            const std::size_t Key = std::size_t(nB) * 1000003u + std::size_t(pSk ? pSk->m_nJoints : 0) + std::hash<std::string>{}(Man[0].m_Name);
            if (m_PT.m_RigKey == Key && m_PT.m_Rig.count() == nB) return true;
            pose_rig R; bool bRagPending = false;
            R.m_Par.resize(nB); R.m_Names.resize(nB); R.m_Rest.resize(nB);
            for (int b = 0; b < nB; ++b)
            {
                R.m_Par[b] = Man[b].m_iParent; R.m_Names[b] = Man[b].m_Name;
                R.m_Rest.m_Position[b] = Man[b].m_RestPosition; R.m_Rest.m_Scale[b] = Man[b].m_RestScale;
                R.m_Rest.m_Rotation[b] = xmath::fquat(Man[b].m_RestRotX, Man[b].m_RestRotY, Man[b].m_RestRotZ, Man[b].m_RestRotW).NormalizeSafeCopy();
            }
            std::vector<std::string_view> Views(R.m_Names.begin(), R.m_Names.end());
            const auto Slots = xanimation::details::BuildSlots(xanimation::skeleton_view{ R.m_Par }, Views, R.m_Rest);
            auto Slot = [&](xanimation::bone_slot S, xanimation::bone_side D) { const auto It = Slots.m_Bones.find({ S, D }); return It == Slots.m_Bones.end() ? -1 : It->second[0]; };
            using xanimation::bone_slot; using xanimation::bone_side;
            R.m_LH = Slot(bone_slot::HAND, bone_side::LEFT); R.m_RH = Slot(bone_slot::HAND, bone_side::RIGHT);
            R.m_LF = Slot(bone_slot::FOOT, bone_side::LEFT); R.m_RF = Slot(bone_slot::FOOT, bone_side::RIGHT);
            R.m_Head = Slot(bone_slot::HEAD, bone_side::NONE); R.m_Hips = Slot(bone_slot::HIPS, bone_side::NONE);
            R.m_Owned.assign(nB, 0);
            for (int b = 0; b < nB; ++b) R.m_Owned[b] = R.m_Par[b] >= 0;
            if (pSk && pSk->m_nJoints == nB && pSk->m_nBones == nB)
            {
                R.m_Lim.resize(nB);
                for (int b = 0; b < nB; ++b) R.m_Lim[b] = xskeleton_joints::FromRuntime(pSk->m_pJoints[b], pSk->m_pBoneRests[b].m_RestPose.m_Rotation.NormalizeSafeCopy());
            }
            for (int E : { R.m_LH, R.m_RH, R.m_LF, R.m_RF }) if (E >= 0) if (const int p = R.m_Par[E]; p >= 0 && R.m_Par[p] >= 0) R.m_Limbs.push_back({ R.m_Par[p], p, E });
            // the handles where a hand or a foot is held: the palm (halfway to the middle finger) and the sole (between the foot and its toe,
            // at the toe's height: the ground), when the skeleton has those bones; else the joint itself
            {
                R.m_AttachM.assign(nB, xmath::fvec3(0, 0, 0)); R.m_AttachB.assign(nB, xmath::fvec3(0, 0, 0));
                std::vector<xmath::fquat> Rw; std::vector<xmath::fvec3> Pw, Sc;
                xanimation::details::WorldRPS(xanimation::skeleton_view{ R.m_Par }, R.m_Rest, Rw, Pw, Sc);
                auto Child = [&](int b, const char* pPrefer) { int First = -1; for (int c = b + 1; c < nB; ++c) if (R.m_Par[c] == b) { if (First < 0) First = c; if (pPrefer && xstrtool::findI(R.m_Names[c], pPrefer) != std::string::npos) return c; } return First; };
                auto Set = [&](int b, const xmath::fvec3& Point)
                {
                    const auto A = Rw[b].ConjugateCopy() * (Point - Pw[b]);
                    R.m_AttachM[b] = A;
                    R.m_AttachB[b] = xmath::fvec3(A.m_X / std::max(1e-9f, Sc[b].m_X), A.m_Y / std::max(1e-9f, Sc[b].m_Y), A.m_Z / std::max(1e-9f, Sc[b].m_Z));
                };
                for (int F : { R.m_LF, R.m_RF }) if (F >= 0) if (const int T = Child(F, "toe"); T >= 0) { auto P = (Pw[F] + Pw[T]) * 0.5f; P.m_Y = Pw[T].m_Y; Set(F, P); }
                for (int H : { R.m_LH, R.m_RH })                // the middle finger's base, else the fingers' bases' centre: the palm halfway there
                {
                    if (H < 0) continue;
                    xmath::fvec3 Sum(0, 0, 0); int n = 0, Mid = -1;
                    for (int c = H + 1; c < nB; ++c) if (R.m_Par[c] == H) { Sum = Sum + Pw[c]; ++n; if (xstrtool::findI(R.m_Names[c], "middle") != std::string::npos) Mid = c; }
                    if (n) Set(H, Pw[H] + ((Mid >= 0 ? Pw[Mid] : Sum * (1.0f / n)) - Pw[H]) * 0.5f);
                }
                // the solid body (posing a solid body, 2026-12-30): a person's parts as capsules, sized from the leg's length (a person's
                // proportions; the ragdoll's shapes fitted to the skin come next). A body without two legs, hips and a head stays as it was
                R.m_ScaleW = Sc;
                const auto ToLocal = [&](int b, const xmath::fvec3& P) { const auto A = Rw[b].ConjugateCopy() * (P - Pw[b]); return xmath::fvec3(A.m_X / std::max(1e-9f, Sc[b].m_X), A.m_Y / std::max(1e-9f, Sc[b].m_Y), A.m_Z / std::max(1e-9f, Sc[b].m_Z)); };
                // the character's own ragdoll first (the one the project fitted to the PreviewSkin, compiled): its shapes are the body as it is,
                // a thin arm thin and a wide hip wide (XLION_POSE_RAGDOLL=0: the person's capsules below, as before)
                if (const auto Ri = RagdollForPose(pDesc, bRagPending); Ri && Ri->m_nBones == std::uint32_t(nB) && !(xanimation::Env("XLION_POSE_RAGDOLL") && xanimation::Env("XLION_POSE_RAGDOLL")[0] == '0'))
                {
                    std::vector<xanimation::rigid> Rr(static_cast<std::size_t>(nB)); std::vector<float> Rs(static_cast<std::size_t>(nB));
                    xanimation::RigidBoneWorlds(xanimation::skeleton_view{ R.m_Par }, R.m_Rest, xanimation::rigid{}, 1.0f, Rr, Rs);
                    const auto G = xragdoll::ToBodyGraph(*Ri, Rr);
                    float k = 1; if (R.m_Head >= 0 && R.m_LF >= 0) { const float a = (Rr[std::size_t(R.m_Head)].m_P - Rr[std::size_t(R.m_LF)].m_P).Length(); if (a > 1e-6f) k = (Pw[R.m_Head] - Pw[R.m_LF]).Length() / a; }      // (the ragdoll's metres in the model's units)
                    if (G.m_Graph.m_bOk) for (auto P : xanimation::PartsFromBodies(G.m_Graph, nB))
                    {
                        const auto& F = Rr[std::size_t(P.m_Bone)]; P.m_A = ToLocal(P.m_Bone, (F.m_P + F.m_Q * P.m_A) * k); P.m_B = ToLocal(P.m_Bone, (F.m_P + F.m_Q * P.m_B) * k); P.m_Radius *= k; R.m_Parts.push_back(P);
                    }
                    R.m_bRagdollParts = !R.m_Parts.empty();
                    std::printf("[Pose] the solid body from the character's ragdoll: %d parts (%s)\n", int(R.m_Parts.size()), R.m_bRagdollParts ? "its shapes" : "none: a person's capsules"); std::fflush(stdout);
                }
                float Leg = 0;
                for (const auto& L : R.m_Limbs) if (L.m_End == R.m_LF || L.m_End == R.m_RF) Leg = std::max(Leg, (Pw[L.m_Root] - Pw[L.m_Mid]).Length() + (Pw[L.m_Mid] - Pw[L.m_End]).Length());
                // (a person: two hands too, and stands up - the head above the hips by half a leg or more; a fox or a horse has hips, a head and
                // two feet that are its hind ones: their front legs had no parts until this - 2026-12-30)
                const bool bUpright = R.m_Hips >= 0 && R.m_Head >= 0 && Leg > 0 && Pw[R.m_Head].m_Y - Pw[R.m_Hips].m_Y > 0.5f * Leg;
                if (R.m_Parts.empty() && Leg > 0 && R.m_Hips >= 0 && R.m_Head >= 0 && R.m_LF >= 0 && R.m_RF >= 0 && R.m_LH >= 0 && R.m_RH >= 0 && bUpright)
                {
                    auto Add = [&](int b, const xmath::fvec3& A, const xmath::fvec3& B, float Rad) { xanimation::solid_part P; P.m_Bone = b; P.m_A = ToLocal(b, A); P.m_B = ToLocal(b, B); P.m_Radius = Rad * Leg; R.m_Parts.push_back(P); };
                    // the trunk: hips to head, each bone to the next on the way (the neck thinner), the head a ball above its joint
                    std::vector<int> Up; int a0 = R.m_Head; for (; a0 >= 0 && a0 != R.m_Hips; a0 = R.m_Par[a0]) Up.push_back(a0);
                    if (a0 != R.m_Hips) Up.clear();         // (the head is not above the hips: no trunk)
                    std::reverse(Up.begin(), Up.end());     // the first bone above the hips ... the head
                    int Below = R.m_Hips;
                    for (int a : Up) { Add(Below, Pw[Below], Pw[a], xstrtool::findI(R.m_Names[Below], "neck") != std::string::npos ? 0.06f : 0.14f); Below = a; }
                    const auto Dir = (Pw[R.m_Head] - Pw[R.m_Par[R.m_Head] >= 0 ? R.m_Par[R.m_Head] : R.m_Head]).NormalizeSafeCopy();
                    Add(R.m_Head, Pw[R.m_Head] + Dir * (0.08f * Leg), Pw[R.m_Head] + Dir * (0.14f * Leg), 0.11f);
                    // the limbs: upper and lower, then the hand to its palm and past it, the foot along its sole
                    for (const auto& L : R.m_Limbs)
                    {
                        const bool bLeg = L.m_End == R.m_LF || L.m_End == R.m_RF;
                        Add(L.m_Root, Pw[L.m_Root], Pw[L.m_Mid], bLeg ? 0.08f : 0.055f);
                        Add(L.m_Mid, Pw[L.m_Mid], Pw[L.m_End], bLeg ? 0.055f : 0.045f);
                        const auto Grip = Pw[L.m_End] + Rw[L.m_End] * R.m_AttachM[L.m_End];
                        if (!bLeg) { Add(L.m_End, Pw[L.m_End], Pw[L.m_End] + (Grip - Pw[L.m_End]) * 2.0f, 0.04f); continue; }
                        const float r = 0.045f * Leg; const int T = Child(L.m_End, "toe");
                        const auto Toe = T >= 0 ? Pw[T] : Grip; const float SoleY = Grip.m_Y;
                        Add(L.m_End, xmath::fvec3(Pw[L.m_End].m_X, SoleY + r, Pw[L.m_End].m_Z), xmath::fvec3(Toe.m_X, SoleY + r, Toe.m_Z), 0.045f);
                    }
                }
                // any other body (an animal, a creature, a person without a head): parts made from its bones alone
                if (R.m_Parts.empty()) { R.m_Parts = xanimation::PartsFromBones(R.m_Par, Views, R.m_Rest); R.m_bBoneParts = !R.m_Parts.empty(); }
            }
            m_PT.m_Rig = std::move(R); m_PT.m_RigKey = Key;
            if (bRagPending && ++m_PoseRagdollWait < 600) m_PT.m_RigKey = 0;      // (its ragdoll or a skin still loading: made again next picture, for ten seconds at most)
            return true;
        }

        // where a handle is (its palm or sole when it has one), model space
        xmath::fvec3 HandleModel(const xanimation::body_ik& FK, int b) const noexcept
        {
            const auto& R = m_PT.m_Rig;
            return FK.WorldPosition(b) + (b >= 0 && b < int(R.m_AttachM.size()) ? FK.WorldRotation(b) * R.m_AttachM[b] : xmath::fvec3(0, 0, 0));
        }

        // a point in a bone's frame, model units -> the bone's own units (ik_task::m_Attach)
        xmath::fvec3 PoseAttachB(int b, const xmath::fvec3& M) const noexcept
        {
            const auto& R = m_PT.m_Rig; if (b < 0 || b >= int(R.m_ScaleW.size())) return M;
            const auto& S = R.m_ScaleW[b]; return xmath::fvec3(M.m_X / std::max(1e-9f, S.m_X), M.m_Y / std::max(1e-9f, S.m_Y), M.m_Z / std::max(1e-9f, S.m_Z));
        }

        // the part of the body under the mouse (into m_Rig.m_Parts; -1: none): the nearest capsule the ray from the eye meets, in pose P drawn
        // with Offset (drawn - model). HitM: where, in the part's bone frame (model units); HitDrawn: where, drawn space
        int PosePartAt(const xanimation::pose& P, const xmath::fvec3& Offset, const ImVec2& Mouse, xmath::fvec3& HitM, xmath::fvec3& HitDrawn) noexcept
        {
            const auto& R = m_PT.m_Rig; if (R.m_Parts.empty() || P.count() != R.count()) return -1;
            xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(P);
            const auto Eye = m_Viewport.m_Scene.m_View.getPosition() - Offset;      // (model space)
            const auto Ray = m_Viewport.m_Scene.m_View.RayFromScreen(Mouse.x, Mouse.y).NormalizeSafeCopy();
            int Best = -1; float BestT = 1e30f;
            for (int i = 0; i < int(R.m_Parts.size()); ++i)
            {
                const auto& Pt = R.m_Parts[i];
                const auto A = FK.WorldHandle(Pt.m_Bone, Pt.m_A), B = FK.WorldHandle(Pt.m_Bone, Pt.m_B);
                // closest approach of the ray (t >= 0) and the segment (s in 0..1), then back along the ray to the surface
                const auto d = B - A, w = Eye - A; const float a = d.Dot(d), b = d.Dot(Ray), e = d.Dot(w), c = Ray.Dot(w);
                const float Den = a - b * b; float s = a > 1e-12f ? (Den > 1e-9f ? std::clamp((e - b * c) / Den, 0.0f, 1.0f) : 0.0f) : 0.0f;
                float t = std::max(0.0f, b * s - c);
                if (a > 1e-12f) s = std::clamp((t * b + e) / a, 0.0f, 1.0f);
                t = std::max(0.0f, (A + d * s - Eye).Dot(Ray));
                const float D = (Eye + Ray * t - (A + d * s)).Length();
                if (D > Pt.m_Radius) continue;
                const float tHit = std::max(0.0f, t - std::sqrt(std::max(0.0f, Pt.m_Radius * Pt.m_Radius - D * D)));
                if (tHit < BestT) { BestT = tHit; Best = i; }
            }
            if (Best < 0) return -1;
            const auto& Pt = R.m_Parts[Best]; const auto W = Eye + Ray * BestT;
            HitM = FK.WorldRotation(Pt.m_Bone).ConjugateCopy() * (W - FK.WorldPosition(Pt.m_Bone));
            HitDrawn = W + Offset;
            m_PT.m_PartA = FK.WorldHandle(Pt.m_Bone, Pt.m_A) + Offset; m_PT.m_PartB = FK.WorldHandle(Pt.m_Bone, Pt.m_B) + Offset;
            return Best;
        }

        bool PoseAt(double Seconds, xanimation::pose& P, std::string& Err) noexcept
        {
            if (m_PT.m_bPending && std::abs(Seconds - m_PT.m_PendingTime) < 1e-4) { P = m_PT.m_PendingPose; return true; }     // auto-key off: edits build on the pending pose
            const std::vector<xmath::transform3>* pF = nullptr; int FPS = 30, nF = 0;
            if (!SuggestClipFrames(pF, FPS, nF, Err)) return false;
            const int nB = m_PT.m_Rig.count();
            if (nB == 0 || int(pF->size()) != nF * nB) { Err = "the clip and the skeleton disagree on the bones (compile the package)"; return false; }
            const auto S = SamplePose(*pF, FPS, nF, nB, Seconds);
            P.resize(nB); for (int b = 0; b < nB; ++b) P.set(b, S[b]);
            return true;
        }

        // the feet's support contacts over the clip as composed (low and slow: FindContacts on positions in hip heights); [0] left, [1] right
        bool FootContacts(std::vector<xanimation::contact_interval> (&Out)[2], int& FPS, int& nF, float& HipH) noexcept
        {
            Out[0].clear(); Out[1].clear(); HipH = 0;
            const auto& R = m_PT.m_Rig;
            const std::vector<xmath::transform3>* pF = nullptr; std::string Err; FPS = 30; nF = 0;
            if (R.m_LF < 0 || R.m_RF < 0 || R.m_Hips < 0 || !SuggestClipFrames(pF, FPS, nF, Err) || int(pF->size()) != nF * R.count()) return false;
            const int nB = R.count();
            std::vector<xmath::fvec3> Feet[2];
            xanimation::pose P; P.resize(nB); std::vector<xmath::fquat> Rw; std::vector<xmath::fvec3> Pw;
            for (int f = 0; f < nF; ++f)
            {
                for (int b = 0; b < nB; ++b) P.set(b, (*pF)[std::size_t(f) * nB + b]);
                xanimation::details::WorldRP(xanimation::skeleton_view{ R.m_Par }, P, Rw, Pw);
                Feet[0].push_back(Pw[R.m_LF]); Feet[1].push_back(Pw[R.m_RF]);
                if (f == 0) HipH = std::max(1e-3f, Pw[R.m_Hips].m_Y - std::min(Pw[R.m_LF].m_Y, Pw[R.m_RF].m_Y));
            }
            for (int s = 0; s < 2; ++s) { for (auto& v : Feet[s]) v = v * (1.0f / HipH); Out[s] = xanimation::FindContacts(Feet[s], float(FPS)); }
            return true;
        }

        // the feet in contact at a time (the clip as composed: low and slow, FindContacts in hip heights)
        std::set<int> PoseContactsAt(double Seconds) noexcept
        {
            std::set<int> Out;
            const auto& R = m_PT.m_Rig;
            std::vector<xanimation::contact_interval> C2[2]; int FPS = 30, nF = 0; float HipH = 0;
            if (!FootContacts(C2, FPS, nF, HipH)) return Out;
            const int fk = std::clamp(int(std::lround(Seconds * FPS)), 0, std::max(0, nF - 1));
            m_PT.m_ContactText.clear();
            for (int s = 0; s < 2; ++s)
                for (const auto& C : C2[s])
                {
                    m_PT.m_ContactText += std::format("{}{}:{}..{}", m_PT.m_ContactText.empty() ? "" : " ", s == 0 ? "L" : "R", C.m_First, C.m_Last);
                    // a foot just lifting or about to land is still the support: contacts widened by 0.1 s (the detector's low-and-slow
                    // thresholds miss the weight transfer between two contacts)
                    const int Wd = std::max(1, int(std::lround(0.1 * FPS)));
                    if (fk >= C.m_First - Wd && fk <= C.m_Last + Wd) Out.insert(s == 0 ? R.m_LF : R.m_RF);
                }
            m_PT.m_ContactText += std::format(" (frame {} of {}, hip height {:.3f})", fk, nF, HipH);
            return Out;
        }

        //------------------------------------------------------------------------------------------------
        // Clip events (T5): markers, footsteps, contacts, sync points on the selected clip, in composition ticks. Every change is one undo step.
        static constexpr std::uint64_t auto_event_id_v = 0xF000000000000000ull;    // events DetectFootsteps made (it replaces only these)
        std::string EventsPath() const { return std::format("AnimPackage/ImportSources[G:{}]/Clips[G:{}]/Events", m_iSelectedSource, m_iSelectedDescriptorClip); }
        static const char* EventKindName(xanim_package::event_kind K) noexcept { for (const auto& E : xanim_package_desc::event_kind_v) if (E.m_Value == static_cast<std::uint32_t>(K)) return E.m_pName; return "Marker"; }
        static bool EventKindFrom(std::string_view S, xanim_package::event_kind& K) noexcept { for (const auto& E : xanim_package_desc::event_kind_v) if (S == E.m_pName) { K = static_cast<xanim_package::event_kind>(E.m_Value); return true; } return false; }

        std::string EventsInfo() noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) return "ClipEvent: select a clip first";
            std::string T = std::format("{} events on '{}'", pOv->m_Events.size(), pOv->m_Name);
            for (const auto& E : pOv->m_Events)
                T += std::format("\n  id {:X} {} '{}' at {:.3f} s{}{}", E.m_Id, EventKindName(E.m_Kind), E.m_Name, double(E.m_Tick) / tl_tps_v
                    , E.m_EndTick >= E.m_Tick ? std::format(" to {:.3f} s", double(E.m_EndTick) / tl_tps_v) : std::string{}, E.m_Bone.empty() ? std::string{} : " bone " + E.m_Bone);
            return T;
        }

        // the steps that append one event (the caller runs them inside AsOneStep)
        std::string EventAppend(const xanim_package_desc::clip_event& E) noexcept
        {
            auto* pOv = SelectedOv();
            const int n = int(pOv->m_Events.size());
            const auto P = EventsPath();
            auto Set = [&](const std::string& Path, const std::string& V, const std::string& B) { return m_Undo.Execute(std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(Path), xeditor::Quote(V), xeditor::Quote(B))); };
            if (auto Err = Set(P + "[]", std::to_string(n + 1), std::to_string(n)); !Err.empty()) return Err;
            const auto F = [&](const char* pF) { return std::format("{}[G:{}]/{}", P, n, pF); };
            const auto& D = SelectedOv()->m_Events[n];
            if (auto Err = Set(F("Id"), std::to_string(E.m_Id), std::to_string(D.m_Id)); !Err.empty()) return Err;
            if (auto Err = Set(F("Name"), E.m_Name, D.m_Name); !Err.empty()) return Err;
            if (auto Err = Set(F("Kind"), EventKindName(E.m_Kind), EventKindName(D.m_Kind)); !Err.empty()) return Err;
            if (auto Err = Set(F("Tick"), std::to_string(E.m_Tick), std::to_string(D.m_Tick)); !Err.empty()) return Err;
            if (auto Err = Set(F("EndTick"), std::to_string(E.m_EndTick), std::to_string(D.m_EndTick)); !Err.empty()) return Err;
            if (!E.m_Bone.empty()) if (auto Err = Set(F("Bone"), E.m_Bone, D.m_Bone); !Err.empty()) return Err;
            return {};
        }

        std::uint64_t NewEventId() noexcept
        {
            auto* pOv = SelectedOv(); std::uint64_t Id = 1;
            for (const auto& E : pOv->m_Events) if (E.m_Id < auto_event_id_v) Id = std::max(Id, E.m_Id + 1);
            return Id;
        }

        // ClipEvent: -Add name (with -Kind, -Time, -End, -Bone), -Id id with fields to change, -Delete id, nothing: the list
        std::string ClipEvent(const std::string& Add, const std::string& IdS, const std::string& Del, const std::string& KindS, const std::string& TimeS, const std::string& EndS, const std::string& Bone, const std::string& Name) noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) return "ClipEvent: select a clip first";
            auto Ticks = [](const std::string& S, std::int64_t& T) { double v = 0; if (std::from_chars(S.data(), S.data() + S.size(), v).ec != std::errc() || v < 0) return false; T = std::llround(v * tl_tps_v); return true; };
            auto Find = [&](const std::string& S) -> int { std::uint64_t Id = 0; if (std::from_chars(S.data(), S.data() + S.size(), Id, 16).ec != std::errc()) return -1; for (int i = 0; i < int(pOv->m_Events.size()); ++i) if (pOv->m_Events[i].m_Id == Id) return i; return -1; };
            xanim_package::event_kind K{};
            if (!KindS.empty() && !EventKindFrom(KindS, K)) return "ClipEvent: -Kind Marker|Footstep|Contact|Sync";
            if (!Bone.empty() && PoseRigReady() && m_PT.m_Rig.Find(Bone) < 0) return std::format("ClipEvent: no bone '{}'", Bone);
            if (!Del.empty())
            {
                const int k = Find(Del); if (k < 0) return std::format("ClipEvent: no event {}", Del);
                const auto Nm = pOv->m_Events[k].m_Name;
                if (auto Err = m_Undo.Execute(std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(EventsPath()), k)); !Err.empty()) return "ClipEvent: " + Err;
                return std::format("ClipEvent: '{}' deleted", Nm);
            }
            if (!Add.empty())
            {
                xanim_package_desc::clip_event E; E.m_Id = NewEventId(); E.m_Name = Add; E.m_Kind = K;
                E.m_Tick = std::llround(m_TimeSeconds * tl_tps_v);
                if (!TimeS.empty() && !Ticks(TimeS, E.m_Tick)) return "ClipEvent: -Time is seconds";
                if (!EndS.empty() && (!Ticks(EndS, E.m_EndTick) || E.m_EndTick < E.m_Tick)) return "ClipEvent: -End is seconds, not before -Time";
                if (EndS.empty() && K == xanim_package::event_kind::CONTACT) E.m_EndTick = E.m_Tick + tl_tps_v / 4;      // a contact is an interval: a quarter second to start with
                E.m_Bone = Bone;
                if (auto Err = AsOneStep(std::format("Add event {}", Add), [&] { return EventAppend(E); }); !Err.empty()) return "ClipEvent: " + Err;
                return std::format("ClipEvent: '{}' added (id {:X}) at {:.3f} s", Add, E.m_Id, double(E.m_Tick) / tl_tps_v);
            }
            if (!IdS.empty())
            {
                const int k = Find(IdS); if (k < 0) return std::format("ClipEvent: no event {}", IdS);
                const auto E = pOv->m_Events[k];
                const auto F = [&](const char* pF) { return std::format("{}[G:{}]/{}", EventsPath(), k, pF); };
                auto Set = [&](const char* pF, const std::string& V, const std::string& B) { return V == B ? std::string{} : m_Undo.Execute(std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(F(pF)), xeditor::Quote(V), xeditor::Quote(B))); };
                std::int64_t T = E.m_Tick, End = E.m_EndTick;
                if (!TimeS.empty() && !Ticks(TimeS, T)) return "ClipEvent: -Time is seconds";
                if (!EndS.empty()) { if (EndS == "-1") End = -1; else if (!Ticks(EndS, End)) return "ClipEvent: -End is seconds (-1: a point)"; }
                if (End >= 0 && E.m_EndTick >= 0 && EndS.empty()) End = T + (E.m_EndTick - E.m_Tick);      // moved: an interval keeps its length
                if (End >= 0 && End < T) return "ClipEvent: the end is before the start";
                const auto R = AsOneStep(std::format("Edit event {}", E.m_Name), [&]() -> std::string
                {
                    if (auto Err = Set("Tick", std::to_string(T), std::to_string(E.m_Tick)); !Err.empty()) return Err;
                    if (auto Err = Set("EndTick", std::to_string(End), std::to_string(E.m_EndTick)); !Err.empty()) return Err;
                    if (!KindS.empty()) if (auto Err = Set("Kind", EventKindName(K), EventKindName(E.m_Kind)); !Err.empty()) return Err;
                    if (!Name.empty()) if (auto Err = Set("Name", Name, E.m_Name); !Err.empty()) return Err;
                    if (!Bone.empty()) if (auto Err = Set("Bone", Bone == "-" ? std::string{} : Bone, E.m_Bone); !Err.empty()) return Err;
                    return {};
                });
                return R.empty() ? std::format("ClipEvent: '{}' changed", E.m_Name) : "ClipEvent: " + R;
            }
            return EventsInfo();
        }

        bool PoseRigReady() noexcept { std::string E; return PoseRig(E); }

        // DetectFootsteps: each foot's support contacts (the clip as composed) become Footstep bars (from where the foot lands, as long as it
        // supports; the event fires at the landing); replaces only what it made before (user events are kept). One undo step.
        std::string DetectFootsteps() noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) return "DetectFootsteps: select a clip first";
            std::string Err; if (!PoseRig(Err)) return "DetectFootsteps: " + Err;
            std::vector<xanimation::contact_interval> C[2]; int FPS = 30, nF = 0; float HipH = 0;
            if (!FootContacts(C, FPS, nF, HipH)) return "DetectFootsteps: no feet or no frames (a humanoid foot on each side, the clip compiled)";
            const auto& R = m_PT.m_Rig;
            std::vector<xanim_package_desc::clip_event> New;
            auto MakeEv = [](std::uint64_t Id, std::string N, xanim_package::event_kind K, std::int64_t A, std::int64_t B, const std::string& Bn) { xanim_package_desc::clip_event E; E.m_Id = Id; E.m_Name = std::move(N); E.m_Kind = K; E.m_Tick = A; E.m_EndTick = B; E.m_Bone = Bn; return E; };
            std::uint64_t Id = auto_event_id_v;
            for (int s = 0; s < 2; ++s)
                for (const auto& I : C[s])
                {
                    const char* pSide = s == 0 ? "Left" : "Right";
                    const std::string Bone = R.m_Names[s == 0 ? R.m_LF : R.m_RF];
                    const std::int64_t A = std::llround(double(I.m_First) / FPS * tl_tps_v), B = std::llround(double(I.m_Last) / FPS * tl_tps_v);
                    // one bar per support: a Footstep fires where the foot lands (its start) and lasts while it supports; a foot already down at
                    // frame 0 did not land there: a Contact (no footstep sound at the clip's start)
                    New.push_back(MakeEv(++Id, std::format("{}Foot", pSide), I.m_First > 0 ? xanim_package::event_kind::FOOTSTEP : xanim_package::event_kind::CONTACT, A, B, Bone));
                }
            std::sort(New.begin(), New.end(), [](const auto& a, const auto& b) { return a.m_Tick < b.m_Tick; });
            int nOld = 0;
            const auto Res = AsOneStep("Detect footsteps", [&]() -> std::string
            {
                for (int k = int(SelectedOv()->m_Events.size()) - 1; k >= 0; --k)
                    if (SelectedOv()->m_Events[k].m_Id >= auto_event_id_v) { ++nOld; if (auto E = m_Undo.Execute(std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(EventsPath()), k)); !E.empty()) return E; }
                for (const auto& E : New) if (auto X = EventAppend(E); !X.empty()) return X;
                return {};
            });
            if (!Res.empty()) return "DetectFootsteps: " + Res;
            int nSteps = 0; for (const auto& E : New) nSteps += E.m_Kind == xanim_package::event_kind::FOOTSTEP;
            return std::format("DetectFootsteps: {} footsteps and {} contacts already down at the start (left {}, right {} supports; {} detected events replaced)", nSteps, New.size() - nSteps, C[0].size(), C[1].size(), nOld);
        }

        std::set<int> PoseEffectivePins(double Seconds) noexcept
        {
            auto P = m_PT.m_Pins;
            if (m_PT.m_bAutoPins) for (int b : PoseContactsAt(Seconds)) if (!m_PT.m_Unpinned.count(b)) P.insert(b);
            return P;
        }
        // a handle's pin, on or off: the user's pin, or a foot pinned by its contact (then the contact pin is overridden)
        void PoseTogglePin(int b) noexcept
        {
            if (PoseEffectivePins(m_TimeSeconds).count(b)) { if (m_PT.m_Pins.count(b)) m_PT.m_Pins.erase(b); else m_PT.m_Unpinned.insert(b); }
            else { m_PT.m_Unpinned.erase(b); m_PT.m_Pins.insert(b); }
        }

        static std::string PoseReason(std::uint8_t r) noexcept
        {
            using namespace xanimation;
            if (r & ik_reason::CONTACT)  return "the body is solid: held by the floor or by itself (Solid off lets it through)";
            if (r & ik_reason::CONFLICT) return "pins in conflict";
            if (r & ik_reason::LIMIT)    return "a joint limit";
            if (r & ik_reason::REACH)    return "beyond reach";
            if (r & ik_reason::LOCKED)   return "a bone that may not move";
            if (r & ik_reason::BUDGET)   return "the solver ran out of iterations";
            return "missed";
        }

        // One solve from a baseline: the handle at TargetModel (model frame), the pins held where the baseline has them. Pure: same inputs,
        // same pose. pSeed (a drag's last result, may be Out): solved from it too, kept when as good (body_ik SolveSeeded: no jumps between
        // equally good poses while dragging).
        bool PoseSolve(const xanimation::pose& Base, int Eff, const xmath::fvec3& TargetModel, bool bFK, const std::set<int>& Pins, xanimation::pose& Out, std::string& Note, float* pPinErrCm = nullptr, const xanimation::pose* pSeed = nullptr, const xmath::fvec3* pAttachB = nullptr) noexcept
        {
            const auto& R = m_PT.m_Rig;
            const int nB = R.count();
            xanimation::body_ik S; S.Setup(R.m_Par, PoseLimitsOn() ? std::span<const xanimation::joint_limit>(R.m_Lim) : std::span<const xanimation::joint_limit>{}, {}, R.m_Limbs);
            S.ComputeWorld(Base);
            std::vector<xanimation::ik_task> Tasks;
            std::vector<std::uint8_t> W = R.m_Owned;
            xanimation::body_ik_settings Set;
            if (bFK)
            {   // the bone alone turns; its tip (first child) goes toward the target
                int Tip = -1; for (int c = Eff + 1; c < nB; ++c) if (R.m_Par[c] == Eff) { Tip = c; break; }
                if (Tip < 0) { Note = "this bone has no tip to drag"; Out = Base; return false; }
                W.assign(nB, 0); W[Eff] = 1;
                xanimation::ik_task T; T.m_Bone = Tip; T.m_bPosition = true; T.m_Position = TargetModel; Tasks.push_back(T);
            }
            else
            {
                xanimation::ik_task T; T.m_Bone = Eff; T.m_bPosition = true; T.m_Position = TargetModel; T.m_Attach = pAttachB ? *pAttachB : R.m_AttachB[Eff]; Tasks.push_back(T);     // (pAttachB: a point grabbed anywhere on the bone)
                Set.m_TranslateBone = R.m_Hips;
                for (int b : Pins)
                {
                    if (b == Eff || b < 0 || b >= nB) continue;
                    xanimation::ik_task Pn; Pn.m_Bone = b; Pn.m_bPosition = true; Pn.m_Position = S.WorldPosition(b) + S.WorldRotation(b) * R.m_AttachM[b]; Pn.m_Attach = R.m_AttachB[b];
                    Pn.m_bOrientation = true; Pn.m_Orientation = S.WorldRotation(b); Pn.m_bHard = true; Tasks.push_back(Pn);
                }
            }
            std::vector<xanimation::ik_task_report> Rep(Tasks.size());
            m_PT.m_SolidRep = {};
            if (!bFK && m_PT.m_bSolid && !R.m_Parts.empty())
            {   // the body solid: the floor is the model's ground (y = 0), lowered to the lowest part where the pose already has one under it
                float Floor = 0;
                for (const auto& P : R.m_Parts) Floor = std::min(Floor, std::min(S.WorldHandle(P.m_Bone, P.m_A).m_Y, S.WorldHandle(P.m_Bone, P.m_B).m_Y) - P.m_Radius);
                const xanimation::solid_plane Ground{ xmath::fvec3(0, Floor, 0), xmath::fvec3(0, 1, 0) };
                m_PT.m_Solid.Setup(R.m_Par, PoseLimitsOn() ? std::span<const xanimation::joint_limit>(R.m_Lim) : std::span<const xanimation::joint_limit>{}, {}, R.m_Limbs, R.m_Parts);
                xanimation::solid_pose_settings SS; SS.m_Margin = 1e30f; for (const auto& P : R.m_Parts) SS.m_Margin = std::min(SS.m_Margin, 0.1f * P.m_Radius);     // (a few mm on a person, in its own units)
                SS.m_bWarm = m_PT.m_bWarmSolve;     // (a drag's frames: each starts from the last one's keep-outs)
                m_PT.m_Solid.Solve(Base, pSeed ? *pSeed : xanimation::pose{}, W, Tasks, Rep, Out, { &Ground, 1 }, SS, &m_PT.m_SolidRep, Set);
            }
            else if (pSeed) S.SolveSeeded(Base, *pSeed, W, Tasks, Rep, Out, Set); else S.Solve(Base, W, Tasks, Rep, Out, Set);
            // why: the root never moves (only the hips do), so "locked" alone means the body was held by the pins or simply ran out of reach
            std::uint8_t Why = Rep[0].m_Reasons;
            if (!bFK && (Why & ~xanimation::ik_reason::BUDGET) == xanimation::ik_reason::LOCKED) Why = 0;
            const std::string Reason = Why ? PoseReason(Why) : (!bFK && Tasks.size() > 1 ? "the pinned handles hold the body (unpin one to reach further)" : "beyond reach");
            Note = Rep[0].m_Status == xanimation::ik_status::REACHED ? "reached" : std::format("missed by {:.1f} cm: {}", Rep[0].m_PosMiss * 100.0f, Reason);
            if (pPinErrCm) { *pPinErrCm = 0; for (std::size_t t = 1; t < Rep.size(); ++t) *pPinErrCm = std::max(*pPinErrCm, Rep[t].m_PosMiss * 100.0f); }
            return true;
        }

        // the IK respects the skeleton's limits unless the layer posing writes to (the top Pose layer) has BoneLimits off (C59)
        bool PoseLimitsOn() noexcept
        {
            const auto* pOv = SelectedOv();
            if (!pOv || pOv->m_Layers.empty()) return true;
            const auto& L = pOv->m_Layers.back();
            return L.m_Kind != xanim_package_desc::layer_kind::POSE || L.m_bBoneLimits;
        }

        // the top layer of the selected clip as a Pose layer (one is added when it is not): where posing writes
        int PoseLayer(std::string& Err) noexcept
        {
            auto* pOv = SelectedOv();
            if (!pOv) { Err = "select a clip first"; return -1; }
            const int n = int(pOv->m_Layers.size());
            if (n > 0 && pOv->m_Layers[n - 1].m_Kind == xanim_package_desc::layer_kind::POSE && !pOv->m_Layers[n - 1].m_bLock) return n - 1;
            const auto R = LayerAdd({}, {}, "Pose", true);
            if (!R.starts_with("LayerAdd: pose layer")) { Err = R; return -1; }
            return int(SelectedOv()->m_Layers.size()) - 1;
        }

        // A pose (every bone's local) at a time as keys on the top Pose layer: the bones it changes, the hips' shift too. ONE undo step.
        // Moved: the bone a drag or turn aimed at (-1: a whole pose - paste, mirror, a pending pose); with Keep feet paths on, the other feet
        // keep their pre-edit paths over the frames the edit changes (PreserveFeetKeys, in the same undo step).
        std::string PoseCommit(const xanimation::pose& P, double Seconds, const std::string& Label, int Moved = -1) noexcept
        {
            const auto& R = m_PT.m_Rig;
            const int nB = R.count();
            if (P.count() != nB) return "the pose does not fit the skeleton";
            std::vector<xmath::transform3> Before; std::vector<xanimation::contact_interval> Con[2]; int FPS = 30, nF = 0; float HipH = 0;
            const bool bPreserve = Moved >= 0 && m_PT.m_bPreserveFeet && FootContacts(Con, FPS, nF, HipH);
            if (bPreserve) { const std::vector<xmath::transform3>* pF = nullptr; int a = 0, n = 0; std::string E0; if (SuggestClipFrames(pF, a, n, E0)) Before = *pF; }
            std::string Out;
            const auto E = AsOneStep(Label, [&]() -> std::string
            {
                std::string Err;
                const int iL = PoseLayer(Err);
                if (iL < 0) return Err;
                xanimation::pose Base; if (!PoseAt(Seconds, Base, Err)) return Err;
                m_Suggest = {};
                m_Suggest.m_Owned = R.m_Owned; m_Suggest.m_Time = Seconds; m_Suggest.m_Sig = SuggestSignature(); m_Suggest.m_iHips = R.m_Hips;
                m_Suggest.m_Original.resize(nB); for (int b = 0; b < nB; ++b) m_Suggest.m_Original[b] = Base.get(b);
                suggest_candidate C; C.m_Pose.resize(nB); for (int b = 0; b < nB; ++b) C.m_Pose[b] = P.get(b);
                m_Suggest.m_Candidates.push_back(std::move(C));
                Out = SuggestPoseAccept(iL, 0, false);
                m_Suggest = {};
                if (Out.find(" keys on layer ") == std::string::npos) return Out;
                if (!Before.empty()) Out += std::format("; keep feet paths: {}", PreserveFeetKeys(iL, Moved, Before, FPS, nF, Con));
                return std::string{};
            });
            if (!E.empty()) return E;
            return Out;
        }

        //----------------------------------------------------------------------------------------
        // Keyframe batch (2026-11-16): a new animation from nothing, IK keys, K / Shift+K, auto-key
        //----------------------------------------------------------------------------------------

        // An absolute key straight into a layer (no stack below needed: an Override layer's key IS the local rotation; the hips also positioned)
        void SetAbsoluteKey(int iL, const std::string& Bone, std::int64_t Tick, const xmath::fquat& Q, const xmath::fvec3* pPos) noexcept
        {
            const auto& L = SelectedOv()->m_Layers[iL];
            const int k = int(L.m_Keys.size());
            SetLayer(iL, "Keys[]", std::to_string(k + 1), std::to_string(k));
            auto Fd = [&](const char* p) { return std::format("Keys[G:{}]/{}", k, p); };
            SetLayer(iL, Fd("Tick").c_str(), std::to_string(Tick), "0"); SetLayer(iL, Fd("Bone").c_str(), Bone, "");
            SetLayer(iL, Fd("X").c_str(), F(Q.m_X), "0"); SetLayer(iL, Fd("Y").c_str(), F(Q.m_Y), "0"); SetLayer(iL, Fd("Z").c_str(), F(Q.m_Z), "0"); SetLayer(iL, Fd("W").c_str(), F(Q.m_W), "1");
            if (pPos) { SetLayer(iL, Fd("Positioned").c_str(), "true", "false"); SetLayer(iL, Fd("PX").c_str(), F(pPos->m_X), "0"); SetLayer(iL, Fd("PY").c_str(), F(pPos->m_Y), "0"); SetLayer(iL, Fd("PZ").c_str(), F(pPos->m_Z), "0"); }
        }

        // A clip made from nothing: an import source of the "New animation" kind (the skeleton's rest pose held for its length), its clip, and an
        // Override Pose layer (no falloff: keys hold) ready for keys; from the playhead: that pose keyed at 0 on every bone. One undo step, then
        // saved and compiled (the layers need the new clip's source frames).
        std::string NewClip(std::string Name, double Seconds, int FPS, bool bFromPlayhead) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return "NewClip: nothing loaded";
            Name = SafeFileName(Name);
            for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) if (C.m_Name == Name || C.m_OriginalName == Name) return std::format("NewClip: a clip '{}' exists", Name);
            std::string Err;
            if (!PoseRig(Err)) return "NewClip: " + Err;
            const auto& R = m_PT.m_Rig;
            xanimation::pose Start;
            if (bFromPlayhead && !PoseAt(m_TimeSeconds, Start, Err)) return "NewClip: the pose at the playhead: " + Err;
            const int OldS = m_iSelectedSource, OldC = m_iSelectedDescriptorClip;
            const int n = int(pDesc->m_ImportSources.size());
            const auto Base = std::format("AnimPackage/ImportSources[G:{}]/", n);
            auto E = AsOneStep(std::format("New animation '{}'", Name), [&]() -> std::string
            {
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote("AnimPackage/ImportSources[]"), xeditor::Quote(std::to_string(n + 1)), xeditor::Quote(std::to_string(n))));
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Type"), xeditor::Quote("New animation (rest pose)")));
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Path"), xeditor::Quote(Name)));
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Seconds"), xeditor::Quote(F(Seconds))));
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "FPS"), xeditor::Quote(std::to_string(FPS))));
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Clips[]"), xeditor::Quote("1")));
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Clips[G:0]/OriginalName"), xeditor::Quote(Name)));
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Clips[G:0]/Name"), xeditor::Quote(Name)));
                if (Desc()->m_ImportSources.size() != std::size_t(n + 1) || Desc()->m_ImportSources[n].m_Clips.empty()) return "the new source could not be added";
                m_iSelectedSource = n; m_iSelectedDescriptorClip = 0;
                const auto A = LayerAdd({}, {}, "Keys", true);
                if (!A.starts_with("LayerAdd: pose layer")) return A;
                SetLayer(0, "Mode", "Override", "Additive");          // keys are the pose itself
                SetLayer(0, "Falloff", "0", "0.5");                     // and hold before the first / after the last
                if (bFromPlayhead)
                    for (int b = 0; b < R.count(); ++b)
                    {
                        if (!R.m_Owned[b] && b != R.m_Hips) continue;
                        const auto P = Start.m_Position[b];
                        SetAbsoluteKey(0, R.m_Names[b], 0, Start.m_Rotation[b], b == R.m_Hips ? &P : nullptr);
                    }
                return {};
            });
            if (!E.empty()) { m_iSelectedSource = OldS; m_iSelectedDescriptorClip = OldC; return "NewClip: " + E; }
            (void)m_Undo.Query("Save");
            (void)m_Undo.Query("Compile");
            return std::format("NewClip: '{}' ({} s at {} fps, from the {}) is import source {} with a Pose layer (Override, keys hold); saved, compiling", Name, Seconds, FPS, bFromPlayhead ? "pose at the playhead" : "rest pose", n);
        }

        // An effector's IK key on the top Pose layer at a time: the handle's target (default: where it is now), its rotation (Rot), pinned or not
        // (default: the handle's pin state in the Pose tool). Replaces a key of that effector at that tick. One undo step.
        std::string IkKey(const std::string& Effector, double Seconds, const xmath::fvec3* pPos, int PinState, bool bRot, bool bDelete, const std::string& Anchor = {}) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "IkKey: " + Err;
            const auto& R = m_PT.m_Rig;
            const int b = R.Find(Effector);
            if (b < 0) return std::format("IkKey: no handle or bone '{}'", Effector);
            xanimation::pose Cur; if (!PoseAt(Seconds, Cur, Err)) return "IkKey: " + Err;
            xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Cur);
            const auto Pos = pPos ? *pPos : HandleModel(FK, b);
            const bool bPin = PinState < 0 ? (m_PT.m_Pins.count(b) > 0) : PinState == 1;
            const auto Rot = FK.WorldRotation(b);
            const auto Tick = xanim_package_layers::ToTick(Seconds);
            std::string Out;
            const auto E = AsOneStep(std::format("IK key {}", R.Name(b)), [&]() -> std::string
            {
                const int iL = PoseLayer(Err);
                if (iL < 0) return Err;
                const auto& L = SelectedOv()->m_Layers[iL];
                int k = -1;
                for (int i = 0; i < int(L.m_IkKeys.size()); ++i) if (L.m_IkKeys[i].m_Effector == R.m_Names[b] && L.m_IkKeys[i].m_Tick == Tick) { k = i; break; }
                if (bDelete)
                {
                    if (k < 0) return std::format("no IK key of {} at {:.3f} s", R.Name(b), Seconds);
                    xeditor::Run(m_Undo, std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(iL, "IkKeys")), k));
                    Out = std::format("IkKey: {}'s key at {:.3f} s deleted", R.Name(b), Seconds); return {};
                }
                const bool bNew = IkKeyWrite(iL, b, Tick, k, Pos, Rot, bRot, bPin);
                if (const auto Was = SelectedOv()->m_Layers[iL].m_IkKeys[k].m_Anchor; Was != Anchor) SetLayer(iL, std::format("IkKeys[G:{}]/Anchor", k).c_str(), Anchor, Was);     // (bound to a prop anchor, or freed)
                Out = std::format("IkKey: layer {} key {} {} {} at {:.3f} s: {:.4f} {:.4f} {:.4f}{}{}", iL, k, bNew ? "added" : "replaced", R.Name(b), Seconds, Pos.m_X, Pos.m_Y, Pos.m_Z, bPin ? " pinned" : "", bRot ? " +rotation" : "");
                return {};
            });
            return E.empty() ? Out : "IkKey: " + E;
        }

        // writes effector b's IK key at Tick on layer iL (k: the key to replace, -1 = a new one; on return the key's index); true when added
        bool IkKeyWrite(int iL, int b, std::int64_t Tick, int& k, const xmath::fvec3& Pos, const xmath::fquat& Rot, bool bRot, bool bPin) noexcept
        {
            const auto& R = m_PT.m_Rig;
            const bool bNew = k < 0;
            if (bNew) { k = int(SelectedOv()->m_Layers[iL].m_IkKeys.size()); SetLayer(iL, "IkKeys[]", std::to_string(k + 1), std::to_string(k)); }
            const auto Old = bNew ? xanim_package_desc::layer_ik_key{} : SelectedOv()->m_Layers[iL].m_IkKeys[k];
            auto Fd = [&](const char* p) { return std::format("IkKeys[G:{}]/{}", k, p); };
            if (bNew) { SetLayer(iL, Fd("Tick").c_str(), std::to_string(Tick), "0"); SetLayer(iL, Fd("Effector").c_str(), R.m_Names[b], ""); }
            SetLayer(iL, Fd("PX").c_str(), F(Pos.m_X), F(Old.m_PX)); SetLayer(iL, Fd("PY").c_str(), F(Pos.m_Y), F(Old.m_PY)); SetLayer(iL, Fd("PZ").c_str(), F(Pos.m_Z), F(Old.m_PZ));
            if (bRot != Old.m_bRotation) SetLayer(iL, Fd("Rotated").c_str(), bRot ? "true" : "false", Old.m_bRotation ? "true" : "false");
            if (bRot) { SetLayer(iL, Fd("X").c_str(), F(Rot.m_X), F(Old.m_X)); SetLayer(iL, Fd("Y").c_str(), F(Rot.m_Y), F(Old.m_Y)); SetLayer(iL, Fd("Z").c_str(), F(Rot.m_Z), F(Old.m_Z)); SetLayer(iL, Fd("W").c_str(), F(Rot.m_W), F(Old.m_W)); }
            if (bPin != Old.m_bPinned) SetLayer(iL, Fd("Pinned").c_str(), bPin ? "true" : "false", Old.m_bPinned ? "true" : "false");
            const auto& At = R.m_AttachB[b];
            if (At.m_X != Old.m_AX) SetLayer(iL, Fd("AX").c_str(), F(At.m_X), F(Old.m_AX));
            if (At.m_Y != Old.m_AY) SetLayer(iL, Fd("AY").c_str(), F(At.m_Y), F(Old.m_AY));
            if (At.m_Z != Old.m_AZ) SetLayer(iL, Fd("AZ").c_str(), F(At.m_Z), F(Old.m_AZ));
            return bNew;
        }

        // C88 (2) for plain drags (no refine): the feet the edit did not aim at stay on their pre-edit paths - IK keys over the frames the edit
        // changed, pinned from each contact's first frame (held while down), every 4 frames while swinging (the smooth curve between). The span
        // reaches out to planted frames with half the layer's falloff of contact around them, so the IK's own ease in/out pulls a planted foot to
        // where it already is (or to the clip's ends). The last key is never pinned (a last pinned key holds to the clip's end).
        // Moved: the bone the edit aimed at; a foot whose leg holds it (foot up to, not including, the hips) is the user's and is left alone.
        // Returns what it did (keys, and how far the feet end from their paths); Before / Con: the clip as composed and the feet's contacts before the edit.
        std::string PreserveFeetKeys(int iL, int Moved, const std::vector<xmath::transform3>& Before, int FPS, int nF, const std::vector<xanimation::contact_interval> (&Con)[2]) noexcept
        {
            const auto& R = m_PT.m_Rig; const int nB = R.count();
            const std::vector<xmath::transform3>* pA = nullptr; int FA = 30, nA = 0; std::string Err;
            if (!SuggestClipFrames(pA, FA, nA, Err) || nA != nF || FA != FPS || pA->size() != Before.size() || Before.size() != std::size_t(nF) * nB) return "not measured: " + Err;
            const std::vector<xmath::transform3> After = *pA;      // the keys below recompose the stack
            const int Fall = int(std::lround(std::max(0.0, double(SelectedOv()->m_Layers[iL].m_Falloff)) * FPS));
            xanimation::body_ik FK; FK.Setup(R.m_Par); xanimation::pose P; P.resize(nB);
            auto Handle = [&](const std::vector<xmath::transform3>& Fr, int f, int b) { for (int i = 0; i < nB; ++i) P.set(i, Fr[std::size_t(f) * nB + i]); FK.ComputeWorld(P); return HandleModel(FK, b); };
            int nKeys = 0; std::vector<std::array<int, 3>> Spans;     // side, first, last frame
            std::set<std::pair<int, int>> Keyed;
            auto KeyAt = [&](int b, int f, bool bPin)                   // the foot's pre-edit handle and rotation at frame f as an IK key
            {
                if (!Keyed.insert({ b, f }).second) return;
                for (int i = 0; i < nB; ++i) P.set(i, Before[std::size_t(f) * nB + i]);
                FK.ComputeWorld(P);
                int k = -1;
                IkKeyWrite(iL, b, xanim_package_layers::ToTick(double(f) / FPS), k, HandleModel(FK, b), FK.WorldRotation(b), true, bPin);
                ++nKeys;
            };
            for (int s = 0; s < 2; ++s)
            {
                const int b = s == 0 ? R.m_LF : R.m_RF;
                if (b < 0) continue;
                bool bUsers = false; for (int a = b; a >= 0 && a != R.m_Hips; a = R.m_Par[a]) bUsers |= a == Moved;
                if (bUsers) continue;
                int f0 = -1, f1 = -1;
                for (int f = 0; f < nF; ++f) if ((Handle(After, f, b) - Handle(Before, f, b)).Length() > 0.001f) { if (f0 < 0) f0 = f; f1 = f; }
                if (f0 < 0) continue;
                auto InC = [&](int f) -> const xanimation::contact_interval* { for (const auto& c : Con[s]) if (f >= c.m_First && f <= c.m_Last) return &c; return nullptr; };
                // ponytail: no contact long enough before/after: the span runs to the clip's end (sparse keys, only the swing frames cost)
                int a = 0, z = nF - 1;
                // half the falloff planted is enough: the ease's far half weighs under 0.5 and the foot is near its landing spot there
                for (int f = f0; f >= 0; --f) if (const auto* c = InC(f); c && 2 * (f - c->m_First) >= Fall) { a = f; break; }
                for (int f = f1; f < nF; ++f) if (const auto* c = InC(f); c && 2 * (c->m_Last - f) >= Fall) { z = f; break; }
                Spans.push_back({ s, a, z });
                // the foot's own keys in the span go (the motion they made is in Before, so it is kept)
                const auto TA = xanim_package_layers::ToTick(double(a) / FPS), TZ = xanim_package_layers::ToTick(double(z) / FPS);
                const auto& Keys = SelectedOv()->m_Layers[iL].m_IkKeys;
                for (int k = int(Keys.size()) - 1; k >= 0; --k)
                    if (Keys[k].m_Effector == R.m_Names[b] && Keys[k].m_Tick >= TA && Keys[k].m_Tick <= TZ)
                        xeditor::Run(m_Undo, std::format("ListOp -Path {} -Op Delete -Index {}", xeditor::Quote(LayerPath(iL, "IkKeys")), k));
                for (int f = a; f <= z; ++f)
                {
                    const auto* c = InC(f);
                    if (f == a || f == z || (c ? f == c->m_First : (f - a) % 4 == 0 || InC(f - 1))) KeyAt(b, f, c && f != z);
                }
            }
            // a second pass where the swing's smooth curve between keys left a foot more than 1 cm off its path: a key there (contact frames
            // are held at their first frame on purpose: the clip's own skate goes); then the result, each kept foot against its path
            int nAdded = 0;
            float Miss = 0, Held = 0; int MissF = -1; std::string MissFoot;
            for (int Pass = 0; Pass < 2 && nKeys; ++Pass)
            {
                if (!SuggestClipFrames(pA, FA, nA, Err) || pA->size() != Before.size()) break;
                const std::vector<xmath::transform3> Now = *pA;
                Miss = 0; Held = 0; MissF = -1;
                for (const auto& [s, a, z] : Spans)
                {
                    const int b = s == 0 ? R.m_LF : R.m_RF;
                    for (int f = a; f <= z; ++f)
                    {
                        const float d = (Handle(Now, f, b) - Handle(Before, f, b)).Length();
                        bool bC = false; for (const auto& c : Con[s]) bC |= f >= c.m_First && f <= c.m_Last;
                        if (bC) Held = std::max(Held, d);
                        else if (d > Miss) { Miss = d; MissF = f; MissFoot = R.Name(b); }
                        if (Pass == 0 && !bC && d > 0.01f && f != a && f != z) { KeyAt(b, f, false); ++nAdded; }
                    }
                }
                if (!nAdded) break;
            }
            return std::format("{} IK keys ({} where the curve missed), swinging feet within {:.2f} cm of their paths{}, planted feet held (the clip's own drift: up to {:.2f} cm)"
                , nKeys, nAdded, Miss * 100.0f, MissF >= 0 ? std::format(" (worst {} at frame {})", MissFoot, MissF) : "", Held * 100.0f);
        }

        // where a preview prop's centre is at a time (model space, the composed animation: a prop a bone holds moves with it); IK keys aim at it
        bool PropAt(const std::string& Name, double Seconds, xmath::fvec3& Out, std::string& Err) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) { Err = "no description"; return false; }
            const xanim_package_desc::preview_prop* pP = nullptr;
            const auto Slash = Name.find('/'); const std::string PropName = Name.substr(0, Slash), AnchorName = Slash == std::string::npos ? std::string() : Name.substr(Slash + 1);
            for (const auto& P : pDesc->m_PreviewProps) if (P.m_Name == PropName) { pP = &P; break; }
            if (!pP) { Err = std::format("no preview prop '{}' (the description's PreviewProps)", PropName); return false; }
            xmath::fvec3 Local(0, 0, 0);       // (the prop's centre, or one of its anchors: Prop/Anchor)
            if (!AnchorName.empty())
            {
                const xanim_package_desc::prop_anchor* pA = nullptr; for (const auto& A : pP->m_Anchors) if (A.m_Name == AnchorName) pA = &A;
                if (!pA) { Err = std::format("prop '{}' has no anchor '{}'", PropName, AnchorName); return false; }
                if (!pP->m_Bone.empty()) { Err = "anchors are on standing props (a primitive's prop stands in the scene)"; return false; }
                Local = pA->m_Position;
            }
            if (pP->m_Bone.empty()) { Out = pP->m_Offset + Local; return true; }
            if (!PoseRig(Err)) return false;
            const int b = m_PT.m_Rig.Find(pP->m_Bone);
            if (b < 0) { Err = std::format("prop '{}': no bone '{}'", Name, pP->m_Bone); return false; }
            xanimation::pose Cur; if (!PoseAt(Seconds, Cur, Err)) return false;
            xanimation::body_ik FK; FK.Setup(m_PT.m_Rig.m_Par); FK.ComputeWorld(Cur);
            Out = FK.WorldPosition(b) + FK.WorldRotation(b) * pP->m_Offset;
            return true;
        }

        // A kick's check (soccer answer 1): the ball leaves with the kicking handle's velocity at the contact (central difference over one frame
        // at 60 Hz) times 1.1 (an instep kick: (1 + e) M / (M + m) with e 0.5, the leg's 1.2 kg against the ball's 0.43); a parabola under
        // gravity (model units are metres; no air drag) until it comes back to the ball's start height or 2 s. ponytail: no spin, no drag.
        std::vector<xmath::fvec3> m_Flight;
        // Render video: the selected clip, paused, stepped one video frame per editor frame (xeditor::frame_recorder); its frames and the video
        // go to <project>\Cache\Temp\AnimVideo (the clip's name)
        xeditor::frame_recorder m_Recorder;
        bool                    m_bRecorderWasRunning = false;
        std::string StartVideo(int Fps, float Seconds) noexcept
        {
            auto* pClip = SelectedClip();
            if (!pClip) return "RenderVideo: no clip is selected";
            if (m_K.m_bPreview) return "RenderVideo: a Kimodo preview is showing (accept or discard it first)";
            if (m_Recorder.Running()) return "RenderVideo: already recording (RenderVideo -Cancel 1 stops it)";
            const float Length = Seconds > 0 ? Seconds : ClipLength(*pClip);
            std::string Name = "clip";
            if (auto* pDesc = Desc(); pDesc && m_iSelectedSource >= 0 && m_iSelectedSource < int(pDesc->m_ImportSources.size()))
                if (const auto& Clips = pDesc->m_ImportSources[m_iSelectedSource].m_Clips; m_iSelectedDescriptorClip >= 0 && m_iSelectedDescriptorClip < int(Clips.size())) Name = Clips[m_iSelectedDescriptorClip].m_Name;
            for (auto& c : Name) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
            const auto Dir = ProjectPath() / L"Cache" / L"Temp" / L"AnimVideo";
            const int nFrames = std::max(1, int(std::ceil(Length * float(Fps) - 1e-4f)));
            m_bPlaying = false;
            m_Recorder.Start(Dir / Name, Dir / (Name + ".mp4"), nFrames, Fps);
            m_bRecorderWasRunning = true;
            return std::format("RenderVideo: recording {} frames ({:.2f} s at {} fps) to {}", nFrames, Length, Fps, (Dir / Name).string());
        }

        std::string BallFlight(const std::string& Effector, double Seconds, const std::string& Prop) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "BallFlight: " + Err;
            const int b = m_PT.m_Rig.Find(Effector);
            if (b < 0) return std::format("BallFlight: no handle or bone '{}'", Effector);
            xmath::fvec3 Ball; if (!PropAt(Prop, Seconds, Ball, Err)) return "BallFlight: " + Err;
            auto At = [&](double s, xmath::fvec3& P) { xanimation::pose Cur; if (!PoseAt(s, Cur, Err)) return false; xanimation::body_ik FK; FK.Setup(m_PT.m_Rig.m_Par); FK.ComputeWorld(Cur); P = HandleModel(FK, b); return true; };
            constexpr double H = 1.0 / 60.0;
            xmath::fvec3 A, B, Foot; if (!At(std::max(0.0, Seconds - H), A) || !At(Seconds + H, B) || !At(Seconds, Foot)) return "BallFlight: " + Err;
            const auto Vf = (B - A) * float(1.0 / (Seconds + H - std::max(0.0, Seconds - H)));
            auto V = Vf * 1.1f;
            m_Flight.clear();
            xmath::fvec3 P = Ball; float Top = Ball.m_Y, Dist = 0;
            const bool bRoll = V.m_Y <= 0.0f;           // kicked down or level: the ground holds it - it rolls (grass: 0.5 m/s2 of rolling resistance)
            if (bRoll)
            {
                V.m_Y = 0;
                const float S0 = std::sqrt(V.m_X * V.m_X + V.m_Z * V.m_Z);
                const auto Dir = S0 > 1e-6f ? V * (1.0f / S0) : xmath::fvec3(0, 0, 0);
                for (int i = 0; i <= 200; ++i)
                {
                    const float t = std::min(0.01f * float(i), S0 / 0.5f);
                    m_Flight.push_back(Ball + Dir * (S0 * t - 0.25f * t * t));
                    if (t >= S0 / 0.5f) break;
                }
            }
            else
                for (int i = 0; i <= 200; ++i)
                {
                    const float t = 0.01f * float(i);
                    P = Ball + V * t + xmath::fvec3(0, -4.905f * t * t, 0);
                    if (i > 0 && P.m_Y < Ball.m_Y) break;
                    m_Flight.push_back(P); Top = std::max(Top, P.m_Y);
                }
            const auto D = m_Flight.back() - Ball; Dist = std::sqrt(D.m_X * D.m_X + D.m_Z * D.m_Z);
            const float Sp = std::sqrt(V.Dot(V)), Hs = std::sqrt(V.m_X * V.m_X + V.m_Z * V.m_Z);
            const auto Gap = Foot - Ball;
            if (bRoll)
                return std::format("BallFlight: {} at {:.3f} s moves at {:.2f} m/s, downward {:.1f} deg: the ball rolls at {:.2f} m/s and stops {:.2f} m away{} ({} points drawn); the handle is {:.1f} cm from the ball's centre at the contact"
                    , m_PT.m_Rig.Name(b), Seconds, std::sqrt(Vf.Dot(Vf)), std::atan2(Vf.m_Y, std::sqrt(Vf.m_X * Vf.m_X + Vf.m_Z * Vf.m_Z)) * 57.29578f, Sp, Dist, m_Flight.size() > 200 ? " (still rolling after 2 s)" : "", m_Flight.size(), std::sqrt(Gap.Dot(Gap)) * 100.0f);
            return std::format("BallFlight: {} at {:.3f} s moves at {:.2f} m/s; the ball leaves at {:.2f} m/s, {:.1f} deg up, rises {:.2f} m, lands {:.2f} m away{} ({} points drawn); the handle is {:.1f} cm from the ball's centre at the contact"
                , m_PT.m_Rig.Name(b), Seconds, std::sqrt(Vf.Dot(Vf)), Sp, std::atan2(V.m_Y, Hs) * 57.29578f, Top - Ball.m_Y, Dist, m_Flight.size() > 200 ? " (still flying after 2 s)" : "", m_Flight.size(), std::sqrt(Gap.Dot(Gap)) * 100.0f);
        }

        // where a handle is at a time in the composed animation (model space; the gates measure IK keys with it)
        std::string HandleProbe(const std::string& Effector, double Seconds) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "IkKey: " + Err;
            const int b = m_PT.m_Rig.Find(Effector);
            if (b < 0) return std::format("IkKey: no handle or bone '{}'", Effector);
            xanimation::pose Cur; if (!PoseAt(Seconds, Cur, Err)) return "IkKey: " + Err;
            xanimation::body_ik FK; FK.Setup(m_PT.m_Rig.m_Par); FK.ComputeWorld(Cur);
            const auto P = HandleModel(FK, b), H = FK.WorldPosition(m_PT.m_Rig.m_Hips >= 0 ? m_PT.m_Rig.m_Hips : 0);
            // the pose against the skeleton's limits (as the package's compile sees them): the worst joint outside, degrees (C59's gate)
            std::string Lim = "no limits (the skeleton's are off)";
            if (const auto L = xanim_package_layers::ManifestLimits(Desc()->m_ResolvedSkeletonBones); int(L.size()) == Cur.count())
            {
                float Worst = 0; int iW = -1;
                for (int j = 0; j < Cur.count(); ++j) if (const auto Ev = xanimation::Evaluate(L[j], Cur.m_Rotation[j]); Ev.m_Excess > Worst) { Worst = Ev.m_Excess; iW = j; }
                Lim = iW < 0 ? "limits: all inside" : std::format("limits: worst {:.3f} deg outside ({})", Worst * 57.29578f, m_PT.m_Rig.Name(iW));
            }
            return std::format("IkKey probe {} at {:.4f} s: {:.5f} {:.5f} {:.5f}; hips {:.5f} {:.5f} {:.5f}; {}", m_PT.m_Rig.Name(b), Seconds, P.m_X, P.m_Y, P.m_Z, H.m_X, H.m_Y, H.m_Z, Lim);
        }

        // K: the pending pose (auto-key off), else the selected bone (FK), else the last dragged handle as an IK key. Shift+K: every bone the
        // top Pose layer already keys (none yet: every bone a drag may turn). The keys hold the pose shown now. One undo step.
        // auto-key off: the edit is kept as a pending pose, shown, until K keys it (or another edit replaces it)
        std::string PosePend(const xanimation::pose& P, double Seconds) noexcept
        {
            m_TimeSeconds = float(Seconds);                                     // the playhead goes where the pending pose is (it is dropped when the playhead leaves)
            m_PT.m_PendingPose = P; m_PT.m_bPending = true; m_PT.m_PendingTime = m_TimeSeconds;
            m_PT.m_Preview = P; m_PT.m_bPreview = true; m_PT.m_PreviewTime = m_TimeSeconds;
            return "pending: not keyed (auto-key is off): K keys it";
        }

        std::string KeySelected(double Seconds, bool bAll) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "KeySelected: " + Err;
            const auto& R = m_PT.m_Rig;
            if (!bAll && m_PT.m_bPending && std::abs(m_PT.m_PendingTime - Seconds) < 1e-4)
            {
                const auto P = m_PT.m_PendingPose; m_PT.m_bPending = false; m_PT.m_bPreview = false;
                return "KeySelected: the pending pose: " + PoseCommit(P, Seconds, "Key pending pose");
            }
            if (!bAll && m_PT.m_FKBone < 0)
            {
                if (m_PT.m_LastEff >= 0) return "KeySelected: " + IkKey(R.m_Names[m_PT.m_LastEff], Seconds, nullptr, -1, false, false);
                return "KeySelected: select a bone (click it) or drag a handle first; Shift+K keys every bone";
            }
            xanimation::pose Cur; if (!PoseAt(Seconds, Cur, Err)) return "KeySelected: " + Err;
            std::vector<int> Bones;
            int nKeys = 0;
            const auto E = AsOneStep(bAll ? "Key all" : "Key selected", [&]() -> std::string
            {
                const int iL = PoseLayer(Err);
                if (iL < 0) return Err;
                if (bAll)
                {
                    for (const auto& K : SelectedOv()->m_Layers[iL].m_Keys) { const int b = R.Find(K.m_Bone); if (b >= 0 && std::find(Bones.begin(), Bones.end(), b) == Bones.end()) Bones.push_back(b); }
                    if (Bones.empty()) for (int b = 0; b < R.count(); ++b) if (R.m_Owned[b] || b == R.m_Hips) Bones.push_back(b);
                }
                else Bones.push_back(m_PT.m_FKBone);
                for (int b : Bones)
                {
                    xmath::fquat B; xmath::fvec3 BP;
                    if (!TransformBelow(iL, b, Seconds, B, BP, Err)) return Err;
                    const auto Turn = (Cur.m_Rotation[b] * B.ConjugateCopy()).NormalizeCopy();
                    const auto Move = Cur.m_Position[b] - BP;
                    const auto Rk = PoseKey(iL, R.m_Names[b], Seconds, Turn, false, b == R.m_Hips ? &Move : nullptr);
                    if (!Rk.starts_with("PoseKey: layer")) return Rk;
                    ++nKeys;
                }
                return {};
            });
            return E.empty() ? std::format("KeySelected: {} key(s) at {:.3f} s ({})", nKeys, Seconds, bAll ? "every bone the layer owns" : R.m_Names[m_PT.m_FKBone]) : "KeySelected: " + E;
        }

        // Settle (posing a solid body, 2026-12-30): gravity in steps, not time - each step pulls the hips, and every free hand and the head, down by
        // StepCm, the pins held, solved solid from the last step; it ends when nothing moved more than 1 mm, or after Steps. Deterministic
        bool PoseSettleSolve(xanimation::pose& P, const std::set<int>& Pins, int Steps, int& nDone, float& LastMoveCm) noexcept
        {
            const auto& R = m_PT.m_Rig; nDone = 0; LastMoveCm = 0;
            if (R.m_Parts.empty() || R.m_Hips < 0) return false;
            const float StepM = 0.02f; const auto Base = P;
            float Floor = 0;
            { xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Base); for (const auto& Pt : R.m_Parts) Floor = std::min(Floor, std::min(FK.WorldHandle(Pt.m_Bone, Pt.m_A).m_Y, FK.WorldHandle(Pt.m_Bone, Pt.m_B).m_Y) - Pt.m_Radius); }
            const xanimation::solid_plane Ground{ xmath::fvec3(0, Floor, 0), xmath::fvec3(0, 1, 0) };
            m_PT.m_Solid.Setup(R.m_Par, PoseLimitsOn() ? std::span<const xanimation::joint_limit>(R.m_Lim) : std::span<const xanimation::joint_limit>{}, {}, R.m_Limbs, R.m_Parts);
            xanimation::solid_pose_settings SS; SS.m_Margin = 1e30f; for (const auto& Pt : R.m_Parts) SS.m_Margin = std::min(SS.m_Margin, 0.1f * Pt.m_Radius);
            xanimation::body_ik_settings Set; Set.m_TranslateBone = R.m_Hips; Set.m_Iterations = 16;
            for (int k = 0; k < Steps; ++k)
            {
                xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(P);
                std::vector<xanimation::ik_task> Tasks;
                auto Down = [&](int b, float W) { xanimation::ik_task T; T.m_Bone = b; T.m_bPosition = true; T.m_Position = FK.WorldPosition(b) - xmath::fvec3(0, StepM, 0); T.m_Weight = W; Tasks.push_back(T); };
                Down(R.m_Hips, 1.0f);
                for (int b : { R.m_LH, R.m_RH, R.m_Head }) if (b >= 0 && !Pins.count(b)) Down(b, 0.3f);
                for (int b : Pins)
                {   // (held where the pose BEFORE the settle has them, so they never drift step by step)
                    if (b < 0 || b >= R.count()) continue;
                    xanimation::body_ik F0; F0.Setup(R.m_Par); F0.ComputeWorld(Base);
                    xanimation::ik_task Pn; Pn.m_Bone = b; Pn.m_bPosition = true; Pn.m_Position = F0.WorldPosition(b) + F0.WorldRotation(b) * R.m_AttachM[b]; Pn.m_Attach = R.m_AttachB[b];
                    Pn.m_bOrientation = true; Pn.m_Orientation = F0.WorldRotation(b); Pn.m_bHard = true; Tasks.push_back(Pn);
                }
                std::vector<xanimation::ik_task_report> Rep(Tasks.size()); xanimation::pose Out;
                m_PT.m_Solid.Solve(P, xanimation::pose{}, R.m_Owned, Tasks, Rep, Out, { &Ground, 1 }, SS, &m_PT.m_SolidRep, Set);
                xanimation::body_ik F1; F1.Setup(R.m_Par); F1.ComputeWorld(Out);
                // (at rest: nothing pulled fell more than 1 mm this step - a hand that only swings where it hangs is not falling)
                float Move = 0; for (const auto& T : Tasks) if (!T.m_bHard) Move = std::max(Move, FK.WorldPosition(T.m_Bone).m_Y - F1.WorldPosition(T.m_Bone).m_Y);
                P = Out; ++nDone; LastMoveCm = Move * 100.0f;
                if (Move < 0.001f) break;
            }
            return true;
        }
        std::string PoseSettle(double Seconds, int Steps, bool bCommit) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "PoseSettle: " + Err;
            const auto& R = m_PT.m_Rig;
            if (R.m_Parts.empty()) return "PoseSettle: this body has no solid parts or no hips";
            xanimation::pose P;
            if (!PoseAt(Seconds, P, Err)) return "PoseSettle: " + Err;
            const auto Pins = PoseEffectivePins(Seconds);
            xanimation::body_ik F0; F0.Setup(R.m_Par); F0.ComputeWorld(P); const auto Hips0 = F0.WorldPosition(R.m_Hips);
            int n = 0; float Last = 0;
            if (!PoseSettleSolve(P, Pins, Steps, n, Last)) return "PoseSettle: nothing to settle";
            xanimation::body_ik F1; F1.Setup(R.m_Par); F1.ComputeWorld(P);
            const auto& SR = m_PT.m_SolidRep;
            const auto Head = std::format("PoseSettle at {:.3f} s: {} steps, {} (the last step fell {:.2f} cm); the hips went down {:.1f} cm; touching {}, deepest in {:.2f} (model units)"
                , Seconds, n, Last < 0.1f ? "at rest" : "still falling", Last, (Hips0.m_Y - F1.WorldPosition(R.m_Hips).m_Y) * 100.0f, SR.m_Touching, SR.m_DeepestIn);
            if (!bCommit) { m_PT.m_Preview = P; m_PT.m_bPreview = true; m_PT.m_PreviewTime = Seconds; return Head + " (preview only)"; }
            m_PT.m_bPreview = false;
            if (!m_PT.m_bAutoKey) return Head + "\n" + PosePend(P, Seconds);
            return Head + "\n" + PoseCommit(P, Seconds, "Pose settle", R.m_Hips);
        }

        std::string PoseDrag(const std::string& Effector, const xmath::fvec3& MoveCm, const std::string& PinArg, bool bFK, double Seconds, bool bCommit, const xmath::fvec3* pAttachM = nullptr) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "PoseDrag: " + Err;
            const auto& R = m_PT.m_Rig;
            const int Eff = R.Find(Effector);
            if (Eff < 0) return std::format("PoseDrag: no handle or bone '{}'", Effector);
            xanimation::pose Base;
            if (!PoseAt(Seconds, Base, Err)) return "PoseDrag: " + Err;
            std::set<int> Pins;
            if (PinArg.empty() || PinArg == "auto") Pins = PoseEffectivePins(Seconds);
            else if (PinArg != "none") { std::istringstream In(PinArg); std::string N; while (In >> N) { const int b = R.Find(N); if (b < 0) return std::format("PoseDrag: no handle '{}' to pin", N); Pins.insert(b); } }
            xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Base);
            int Moved = Eff;
            if (bFK) for (int c = Eff + 1; c < R.count(); ++c) if (R.m_Par[c] == Eff) { Moved = c; break; }
            // -Attach: a point anywhere on the bone (its frame, model units) is what is dragged, as a press on the body does
            xmath::fvec3 AttB(0, 0, 0); if (pAttachM) AttB = PoseAttachB(Eff, *pAttachM);
            const auto Target = (bFK ? FK.WorldPosition(Moved) : pAttachM ? FK.WorldPosition(Eff) + FK.WorldRotation(Eff) * *pAttachM : HandleModel(FK, Eff)) + MoveCm * 0.01f;
            xanimation::pose Out; std::string Note; float PinErr = 0;
            if (!PoseSolve(Base, Eff, Target, bFK, Pins, Out, Note, &PinErr, nullptr, pAttachM && !bFK ? &AttB : nullptr)) return "PoseDrag: " + Note;
            m_PT.m_Note = Note; m_PT.m_LastEff = Eff;
            std::string PinText; for (int b : Pins) if (b != Eff) PinText += (PinText.empty() ? "" : " ") + R.Name(b);
            const auto& SR = m_PT.m_SolidRep;
            const auto SolidText = SR.m_Rounds ? std::format("; solid: {} rounds, {} keep-outs, {} touching, deepest in {:.2f} (plain {:.2f}, model units)", SR.m_Rounds, SR.m_KeepOuts, SR.m_Touching, SR.m_DeepestIn, SR.m_DeepestWas) : std::string("; solid off");
            const auto Head = std::format("PoseDrag: {} {} at {:.3f} s: {}; pins [{}] held within {:.3f} cm{}", bFK ? "FK" : "IK", R.Name(Eff), Seconds, Note, PinText, PinErr, SolidText);
            if (!bCommit) { m_PT.m_Preview = Out; m_PT.m_bPreview = true; m_PT.m_PreviewTime = Seconds; return Head + " (preview only)\n" + EditScopeText(); }
            m_PT.m_bPreview = false;
            if (!m_PT.m_bAutoKey) return Head + "\n" + PosePend(Out, Seconds);         // auto-key off: pending until K
            const auto C = PoseCommit(Out, Seconds, std::format("Pose {} {}", bFK ? "turn" : "drag", R.Name(Eff)), Eff);
            return Head + "\n" + C;
        }

        // The pose at a time mirrored across the character's middle plane: each bone takes its mirror bone's turn from rest, reflected
        std::string PoseMirror(double Seconds) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "PoseMirror: " + Err;
            const auto& R = m_PT.m_Rig;
            const int nB = R.count();
            xanimation::pose P; if (!PoseAt(Seconds, P, Err)) return "PoseMirror: " + Err;
            std::vector<std::string_view> Views(R.m_Names.begin(), R.m_Names.end());
            const xanimation::skeleton_view SV{ R.m_Par };
            const float Fd = xanimation::MeasureFacingDeg(SV, Views, R.m_Rest) * 3.14159265f / 180.0f;
            const xmath::fvec3 N(std::cos(Fd), 0, -std::sin(Fd));          // the lateral axis: the plane's normal
            auto F = [&](const xmath::fvec3& v) { return v - N * (2.0f * v.Dot(N)); };
            auto FQ = [&](const xmath::fquat& q) { const auto v = F(xmath::fvec3(q.m_X, q.m_Y, q.m_Z)); return xmath::fquat(-v.m_X, -v.m_Y, -v.m_Z, q.m_W); };
            std::vector<xmath::fquat> Wr, WrRest; std::vector<xmath::fvec3> Wp, WpRest, Sc, ScRest;
            xanimation::details::WorldRPS(SV, P, Wr, Wp, Sc);
            xanimation::details::WorldRPS(SV, R.m_Rest, WrRest, WpRest, ScRest);
            std::vector<xmath::fquat> Mw(nB); std::vector<xmath::fvec3> Mp(nB);
            const xmath::fvec3 Mid = R.m_Hips >= 0 ? WpRest[R.m_Hips] : xmath::fvec3(0, 0, 0);
            for (int b = 0; b < nB; ++b)
            {
                int m = xanimation::FindMirrorBone(Views, b); if (m < 0) m = b;
                const auto D = (Wr[m] * WrRest[m].ConjugateCopy()).NormalizeCopy();         // the mirror bone's world turn from rest
                Mw[b] = (FQ(D) * WrRest[b]).NormalizeCopy();
                Mp[b] = F(Wp[m] - Mid) + Mid;
            }
            xanimation::pose O = P;
            for (int b = 0; b < nB; ++b)
            {
                const int p = R.m_Par[b];
                if (p < 0) continue;
                O.m_Rotation[b] = (Mw[p].ConjugateCopy() * Mw[b]).NormalizeCopy();
                if (b == R.m_Hips) { const auto L = Mw[p].ConjugateCopy() * (Mp[b] - Mp[p]); O.m_Position[b] = xmath::fvec3(L.m_X / Sc[p].m_X, L.m_Y / Sc[p].m_Y, L.m_Z / Sc[p].m_Z); }
            }
            return "PoseMirror: " + PoseCommit(O, Seconds, "Pose mirror");
        }

        // Suggest Pose for the current handles: the pins and the last dragged handle held where they are now
        std::string PoseSuggest(const std::string& Seeds, const std::string& Prompt) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "PoseSuggest: " + Err;
            const auto& R = m_PT.m_Rig;
            const double t = m_TimeSeconds;
            auto Pins = PoseEffectivePins(t);
            if (m_PT.m_LastEff >= 0) Pins.insert(m_PT.m_LastEff);
            std::string Names; for (int b : Pins) Names += (Names.empty() ? "" : " ") + R.m_Names[b];
            const auto Text = SuggestPose(t, "", Names.empty() ? "none" : Names, Seeds.empty() ? "1 2 3" : Seeds, Prompt);
            m_PT.m_Cand = m_Suggest.m_Candidates.empty() ? -1 : 0;
            return "PoseSuggest: " + Text;
        }
        std::string PoseSuggestAccept(int i) noexcept
        {
            if (i < 0 || i >= int(m_Suggest.m_Candidates.size())) return "PoseSuggest: no such candidate (PoseSuggest first)";
            std::string Out;
            const auto E = AsOneStep("Suggest Pose", [&]() -> std::string
            {
                std::string Err;
                const bool bFresh = m_Suggest.m_Sig == SuggestSignature();
                const int iL = PoseLayer(Err);
                if (iL < 0) return Err;
                if (bFresh) m_Suggest.m_Sig = SuggestSignature();     // an empty Pose layer just added changes nothing in the pose
                Out = SuggestPoseAccept(iL, i, true);
                return Out.find(" keys on layer ") != std::string::npos ? std::string{} : Out;
            });
            m_PT.m_Cand = -1;
            return E.empty() ? "PoseSuggest: " + Out : "PoseSuggest: " + E;
        }

        // the last solid solve's touches with their places on screen, while a drag shows its preview (none otherwise: the pose drawn is then
        // not the one they were found on)
        std::vector<std::pair<xanimation::solid_touch, ImVec2>> PoseTouchesOnScreen() noexcept
        {
            std::vector<std::pair<xanimation::solid_touch, ImVec2>> Out;
            const auto& R = m_PT.m_Rig;
            if (!m_PT.m_bSolid || m_PT.m_Drag < 0 || !m_PT.m_bPreview || m_PT.m_SolidRep.m_Touches.empty() || m_PT.m_Preview.count() != R.count() || int(m_PoseBones.size()) != R.count()) return Out;
            xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(m_PT.m_Preview);
            const auto Off = m_PoseBones[0].m_Position - FK.WorldPosition(0);       // (the preview as it is drawn: PoseToBones' offset)
            for (const auto& Tc : m_PT.m_SolidRep.m_Touches) { ImVec2 S; if (m_Viewport.Project(Tc.m_Point + Off, S)) Out.push_back({ Tc, S }); }
            return Out;
        }

        // the bones as drawn, from a local pose (the editor's own FK: scales included) shifted by the drawn offset
        void PoseToBones(const xanimation::pose& P, const xmath::fvec3& Off) noexcept
        {
            const int nB = P.count();
            if (int(m_PoseBones.size()) != nB) return;
            std::vector<xmath::fmat4> W(nB);
            for (int i = 0; i < nB; ++i)
            {
                const auto L = P.get(i).toMatrix();
                W[i] = m_PT.m_Rig.m_Par[i] < 0 ? L : W[m_PT.m_Rig.m_Par[i]] * L;
                m_PoseBones[i].m_Position = W[i].ExtractPosition() + Off;
                m_PoseBones[i].m_Right = W[i].Right(); m_PoseBones[i].m_Up = W[i].Up();
            }
        }

        // before the viewport renders: the drag (target from the mouse on the plane through the handle) and the previewed pose
        void PoseBeforeRender() noexcept
        {
            m_Viewport.m_bGizmoHot = m_Viewport.m_bGizmoDrag = false;
            std::string Err;
            if (!m_PT.m_bOn || !PoseRig(Err) || int(m_PoseBones.size()) != m_PT.m_Rig.count()) return;
            const ImVec2 Mouse = ImGui::GetIO().MousePos;
            // hover: the nearest handle drawn last frame within 10 px
            m_PT.m_Hover = -1; m_PT.m_bHoverTip = false;
            float Best = 10.0f * 10.0f;
            for (const auto& [b, S] : m_PT.m_Screen) { const float d = (S.x - Mouse.x) * (S.x - Mouse.x) + (S.y - Mouse.y) * (S.y - Mouse.y); if (d < Best) { Best = d; m_PT.m_Hover = b; } }
            if (m_PT.m_TipScreen.x >= 0) { const float d = (m_PT.m_TipScreen.x - Mouse.x) * (m_PT.m_TipScreen.x - Mouse.x) + (m_PT.m_TipScreen.y - Mouse.y) * (m_PT.m_TipScreen.y - Mouse.y); if (d < Best) { m_PT.m_Hover = m_PT.m_FKBone; m_PT.m_bHoverTip = true; } }
            if (m_PT.m_Drag >= 0)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { m_PT.m_Drag = -1; m_PT.m_bPreview = false; m_PT.m_Note = "cancelled"; m_PT.m_bNewDrag = true; }
                else
                {
                    const auto Eye = m_Viewport.m_Scene.m_View.getPosition();
                    const auto Ray = m_Viewport.m_Scene.m_View.RayFromScreen(Mouse.x, Mouse.y);
                    const float Den = Ray.Dot(m_PT.m_Normal);
                    if (std::abs(Den) > 1e-6f) m_PT.m_Target = Eye + Ray * ((m_PT.m_Plane - Eye).Dot(m_PT.m_Normal) / Den);
                    // a solve only when the target moved (a still mouse drew the same pose again); warm: each frame from the last one's keep-outs
                    if (m_PT.m_bNewDrag || !m_PT.m_bPreview || (m_PT.m_Target - m_PT.m_LastTarget).LengthSq() > 0)
                    {
                        std::string Note;
                        const auto t0 = std::chrono::steady_clock::now();
                        const bool bFirst = m_PT.m_bNewDrag; m_PT.m_bNewDrag = false;
                        m_PT.m_bWarmSolve = !bFirst;      // (the first frame of a drag is cold: there is no last frame)
                        PoseSolve(m_PT.m_Base, m_PT.m_Drag, m_PT.m_Target - m_PT.m_Offset, m_PT.m_bFK, m_PT.m_DragPins, m_PT.m_Preview, Note, nullptr, &m_PT.m_Preview, m_PT.m_bGrabPoint ? &m_PT.m_GrabAttachB : nullptr);
                        m_PT.m_bWarmSolve = false;
                        const double Ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        if (bFirst) { m_PT.m_DragSolves = 0; m_PT.m_DragMs = m_PT.m_DragMaxMs = 0; }
                        ++m_PT.m_DragSolves; m_PT.m_DragMs += Ms; m_PT.m_DragMaxMs = std::max(m_PT.m_DragMaxMs, Ms); m_PT.m_LastSolveMs = Ms;
                        m_PT.m_LastTarget = m_PT.m_Target;
                        m_PT.m_Note = Note;
                    }
                    m_PT.m_bPreview = true; m_PT.m_PreviewTime = m_PT.m_Time;
                    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
                    {   // released: the keys, one undo step
                        const int Eff = m_PT.m_Drag; m_PT.m_Drag = -1; m_PT.m_bNewDrag = true;
                        const auto P = m_PT.m_Preview; m_PT.m_bPreview = false;
                        if ((m_PT.m_Target - m_PT.m_Start).Length() > 1e-5f)
                        {
                            m_PT.m_LastEff = Eff;
                            const auto R = m_PT.m_bAutoKey ? PoseCommit(P, m_PT.m_Time, std::format("Pose {} {}", m_PT.m_bFK ? "turn" : "drag", m_PT.m_Rig.Name(Eff)), Eff) : PosePend(P, m_PT.m_Time);
                            if (R.find(" keys on layer ") == std::string::npos) m_PT.m_Note = R;
                            xeditor::LogConsole(std::format("Pose: {} ({})", m_PT.m_Note, R.substr(0, 160)), xeditor::log_source::User);
                        }
                    }
                }
                m_Viewport.m_bGizmoHot = m_Viewport.m_bGizmoDrag = m_PT.m_Drag >= 0;
            }
            else if (m_PT.m_Hover >= 0 || m_PT.m_PinHover >= 0) m_Viewport.m_bGizmoHot = true;
            if (m_PT.m_bGizmo && m_PT.m_FKBone >= 0 && (ImGuizmo::IsOver() || ImGuizmo::IsUsing() || m_PT.m_bGizmoUsing)) { m_Viewport.m_bGizmoHot = true; if (ImGuizmo::IsUsing()) m_Viewport.m_bGizmoDrag = true; }
            // the previewed pose: a drag, or a Suggest candidate
            if (m_PT.m_bPending && std::abs(double(m_TimeSeconds) - m_PT.m_PendingTime) > 1e-6) { m_PT.m_bPending = false; if (m_PT.m_Drag < 0 && !m_PT.m_bGizmoUsing) m_PT.m_bPreview = false; m_PT.m_Note = "the pending pose was not keyed (the playhead moved)"; }
            if (m_PT.m_bPreview) PoseToBones(m_PT.m_Preview, m_PT.m_Offset);
            else if (m_PT.m_Cand >= 0 && m_PT.m_Cand < int(m_Suggest.m_Candidates.size()))
            {
                xanimation::pose C; C.resize(m_PT.m_Rig.count());
                for (int b = 0; b < C.count(); ++b) C.set(b, m_Suggest.m_Candidates[m_PT.m_Cand].m_Pose[b]);
                xanimation::pose Now; std::string E2; xmath::fvec3 Off(0, 0, 0);
                if (PoseAt(m_TimeSeconds, Now, E2)) { xanimation::body_ik FK; FK.Setup(m_PT.m_Rig.m_Par); FK.ComputeWorld(Now); Off = m_PoseBones[0].m_Position - FK.WorldPosition(0); }
                PoseToBones(C, Off);
            }
        }

        // C88 (motion sculpting, step 1, read-only): each effector's path over a window around the playhead and onion ghosts of the body,
        // from the clip as composed (the frames SuggestClipFrames gives: the layers included) - the motion itself is what you look at, the
        // timeline becomes the secondary view. Console parity: MotionPaths (the same state, and a report of what is drawn).
        struct motion_paths
        {
            bool                                        m_bOn = false;
            float                                       m_Window = 1.0f;     // s each side of the playhead
            int                                         m_Onion = 2, m_Step = 6;
            const void*                                 m_pKey = nullptr; std::size_t m_KeySize = 0; std::uint64_t m_KeySum = 0;
            int                                         m_FPS = 30, m_nF = 0;
            std::vector<int>                            m_Eff;               // the effector bones (the posing handles)
            std::vector<std::vector<xmath::fvec3>>      m_P;                 // [effector][frame] handle position, model space
            std::vector<std::vector<xmath::fvec3>>      m_Bones;             // [frame][bone] joint positions, model space (onion ghosts)
            struct tick { int m_Eff, m_Frame; ImVec2 m_S; };
            std::vector<tick>                           m_Ticks;             // the path ticks as drawn last frame (picking)
            int                                         m_HoverEff = -1, m_HoverFrame = -1;
            int                                         m_Grab = -1;         // a tick was grabbed: the playhead moved to it; its handle's drag starts next frame
        } m_Paths;

        // the composed clip's world positions per frame, recomputed only when the composed frames change
        bool MotionPathsUpdate(std::string& Err) noexcept
        {
            if (!PoseRig(Err)) return false;
            const std::vector<xmath::transform3>* pF = nullptr; int FPS = 30, nF = 0;
            if (!SuggestClipFrames(pF, FPS, nF, Err)) return false;
            const auto& R = m_PT.m_Rig; const int nB = R.count();
            if (nB == 0 || int(pF->size()) != nF * nB) { Err = "the clip and the skeleton disagree on the bones (compile the package)"; return false; }
            std::uint64_t Sum = 0;      // (a cheap fingerprint: an edit changes some frame's numbers)
            for (std::size_t i = 0; i < pF->size(); i += 7) { const auto& T = (*pF)[i]; std::uint32_t u; std::memcpy(&u, &T.m_Rotation.m_X, 4); Sum = Sum * 1099511628211ull ^ u; std::memcpy(&u, &T.m_Position.m_Y, 4); Sum ^= u; }
            if (m_Paths.m_pKey == pF && m_Paths.m_KeySize == pF->size() && m_Paths.m_KeySum == Sum && !m_Paths.m_P.empty()) return true;
            m_Paths.m_pKey = pF; m_Paths.m_KeySize = pF->size(); m_Paths.m_KeySum = Sum; m_Paths.m_FPS = FPS; m_Paths.m_nF = nF;
            m_Paths.m_Eff = R.Effectors();
            m_Paths.m_P.assign(m_Paths.m_Eff.size(), {}); m_Paths.m_Bones.assign(std::size_t(nF), {});
            xanimation::pose P; P.resize(nB);
            for (int f = 0; f < nF; ++f)
            {
                for (int b = 0; b < nB; ++b) P.set(b, (*pF)[std::size_t(f) * nB + b]);
                xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(P);
                for (std::size_t e = 0; e < m_Paths.m_Eff.size(); ++e) m_Paths.m_P[e].push_back(HandleModel(FK, m_Paths.m_Eff[e]));
                auto& Bf = m_Paths.m_Bones[std::size_t(f)]; Bf.resize(std::size_t(nB));
                for (int b = 0; b < nB; ++b) Bf[std::size_t(b)] = FK.WorldPosition(b);
            }
            return true;
        }

        // what the paths show, for a person in the info line and for an AI from the console (the same numbers)
        std::string MotionPathsReport() noexcept
        {
            if (!m_Paths.m_bOn) return "MotionPaths: off";
            std::string Err;
            if (!MotionPathsUpdate(Err)) return "MotionPaths: on, nothing to show: " + Err;
            const int nF = m_Paths.m_nF, Fps = m_Paths.m_FPS;
            const int f0 = std::max(0, int(std::floor((m_TimeSeconds - m_Paths.m_Window) * Fps))), f1 = std::min(nF - 1, int(std::ceil((m_TimeSeconds + m_Paths.m_Window) * Fps)));
            std::string Out = std::format("MotionPaths: on, frames {}..{} of {} ({:.2f} s each side), onion {} every {} frames;", f0, f1, nF, m_Paths.m_Window, m_Paths.m_Onion, m_Paths.m_Step);
            for (std::size_t e = 0; e < m_Paths.m_Eff.size(); ++e)
            {
                float Len = 0, Top = 0; const auto& Pe = m_Paths.m_P[e];
                for (int f = f0 + 1; f <= f1; ++f) { const float d = (Pe[std::size_t(f)] - Pe[std::size_t(f - 1)]).Length(); Len += d; Top = std::max(Top, d * Fps); }
                Out += std::format(" {} {:.2f} m (top {:.2f} m/s)", m_PT.m_Rig.Name(m_Paths.m_Eff[e]), Len, Top);
            }
            if (m_PT.m_bPreview) Out += "; " + EditScopeText();
            return Out;
        }

        // C88 (3) the live edit scope (G-40 write set): while a drag, turn or pending pose shows, which frames and bones keying it would
        // change. Bones: those the preview turns (or the hips it moves) against the clip as composed. Frames: per bone, the top Pose
        // layer's smooth curve reaches two keys each side (the tangents at the neighbours change), else the layer's falloff (a new layer:
        // 0.5 s; falloff 0: to the clip's ends). Drawn on the paths and the skeleton; MotionPaths and PoseDrag -Commit 0 report it.
        struct edit_scope { bool m_bOn = false; int m_F0 = 0, m_F1 = 0, m_FKey = 0, m_FPS = 30; std::vector<int> m_Bones; };
        edit_scope EditScope() noexcept
        {
            edit_scope E;
            const auto& R = m_PT.m_Rig; const int nB = R.count();
            const std::vector<xmath::transform3>* pF = nullptr; int FPS = 30, nF = 0; std::string Err;
            if (!m_PT.m_bPreview || m_PT.m_Preview.count() != nB || nB == 0 || !SuggestClipFrames(pF, FPS, nF, Err) || int(pF->size()) != nF * nB) return E;
            const auto Base = SamplePose(*pF, FPS, nF, nB, m_PT.m_PreviewTime);
            for (int b = 0; b < nB; ++b)
                if (AngleDeg(Base[b].m_Rotation, m_PT.m_Preview.m_Rotation[b]) >= 0.05f || (b == R.m_Hips && (Base[b].m_Position - m_PT.m_Preview.m_Position[b]).Length() > 1e-4f))
                    E.m_Bones.push_back(b);
            if (E.m_Bones.empty()) return E;
            const auto* pOv = SelectedOv();
            const xanim_package_desc::clip_layer* pL = nullptr;
            if (pOv && !pOv->m_Layers.empty() && pOv->m_Layers.back().m_Kind == xanim_package_desc::layer_kind::POSE && !pOv->m_Layers.back().m_bLock) pL = &pOv->m_Layers.back();
            const double Fall = pL ? double(pL->m_Falloff) : 0.5, T = m_PT.m_PreviewTime, Dur = double(std::max(0, nF - 1)) / FPS;
            const auto Tk = xanim_package_layers::ToTick(T);
            double A = T, B = T;
            for (int b : E.m_Bones)
            {
                std::vector<double> Before, After;          // this bone's keys on the layer, nearest first
                if (pL) for (const auto& K : pL->m_Keys) if (K.m_Bone == R.m_Names[b]) { const double t = xanimation::TicksToSeconds(K.m_Tick); if (K.m_Tick < Tk) Before.push_back(t); else if (K.m_Tick > Tk) After.push_back(t); }
                std::sort(Before.rbegin(), Before.rend()); std::sort(After.begin(), After.end());
                A = std::min(A, Before.size() >= 2 ? Before[1] : !Before.empty() ? Before[0] : Fall > 0 ? T - Fall : 0.0);
                B = std::max(B, After.size() >= 2 ? After[1] : !After.empty() ? After[0] : Fall > 0 ? T + Fall : Dur);
            }
            E.m_bOn = true; E.m_FPS = FPS;
            E.m_F0 = std::clamp(int(std::floor(A * FPS)), 0, nF - 1); E.m_F1 = std::clamp(int(std::ceil(B * FPS)), 0, nF - 1); E.m_FKey = std::clamp(int(std::lround(T * FPS)), 0, nF - 1);
            return E;
        }
        std::string EditScopeText() noexcept { return EditScopeText(EditScope()); }
        std::string EditScopeText(const edit_scope& E) noexcept
        {
            if (!E.m_bOn) return "edit scope: none (nothing previewed or nothing changes)";
            const int Fps = std::max(1, E.m_FPS);
            std::string Names; for (std::size_t i = 0; i < E.m_Bones.size() && i < 8; ++i) Names += (i ? ", " : "") + m_PT.m_Rig.Name(E.m_Bones[i]);
            if (E.m_Bones.size() > 8) Names += std::format(" and {} more", E.m_Bones.size() - 8);
            return std::format("edit scope: frames {}..{} ({:.2f} s before the key at frame {}, {:.2f} s after), {} bone{} ({}){}", E.m_F0, E.m_F1, double(E.m_FKey - E.m_F0) / Fps, E.m_FKey, double(E.m_F1 - E.m_FKey) / Fps
                , E.m_Bones.size(), E.m_Bones.size() == 1 ? "" : "s", Names, m_PT.m_bPreserveFeet ? "; the other feet kept on their paths" : "");
        }
        // drawn: the changed bones thick amber on the shown skeleton, a line of text in the viewport's corner (the path ticks: below)
        void EditScopeAfterRender(const edit_scope& E) noexcept
        {
            if (!E.m_bOn || int(m_PoseBones.size()) != m_PT.m_Rig.count()) return;
            auto* DL = ImGui::GetWindowDrawList();
            for (int b : E.m_Bones)
            {
                const int p = m_PT.m_Rig.m_Par[std::size_t(b)];
                ImVec2 S0, S1;
                if (p >= 0 && m_Viewport.Project(m_PoseBones[std::size_t(p)].m_Position, S0) && m_Viewport.Project(m_PoseBones[std::size_t(b)].m_Position, S1)) DL->AddLine(S0, S1, IM_COL32(255, 170, 40, 200), 4.0f);
            }
            const auto P = ImGui::GetWindowPos();
            const auto T = EditScopeText(E);
            DL->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(P.x + 12, P.y + 40), IM_COL32(255, 190, 80, 255), T.c_str(), nullptr, ImGui::GetWindowWidth() - 24);
        }

        void MotionPathsAfterRender() noexcept
        {
            const auto Scope = EditScope();
            EditScopeAfterRender(Scope);
            std::string Err;
            if (!m_Paths.m_bOn || int(m_PoseBones.size()) != m_PT.m_Rig.count() || !MotionPathsUpdate(Err) || m_Paths.m_nF < 2) return;
            const int nF = m_Paths.m_nF, Fps = m_Paths.m_FPS, nB = m_PT.m_Rig.count();
            const int fNow = std::clamp(int(std::lround(m_TimeSeconds * Fps)), 0, nF - 1);
            // drawn = model + the offset the preview shows the root at (root motion), as the posing handles do
            const auto& BNow = m_Paths.m_Bones[std::size_t(fNow)];
            const xmath::fvec3 Off = m_PoseBones[0].m_Position - BNow[0];
            auto* DL = ImGui::GetWindowDrawList();
            // onion ghosts: the skeleton a few steps before (cool) and after (warm) the playhead, fading with distance
            for (int k = -m_Paths.m_Onion; k <= m_Paths.m_Onion; ++k)
            {
                const int f = fNow + k * m_Paths.m_Step;
                if (k == 0 || f < 0 || f >= nF) continue;
                const int a = int(150 - 30 * std::abs(k));
                const ImU32 Col = k < 0 ? IM_COL32(110, 170, 255, a) : IM_COL32(255, 180, 110, a);
                const auto& Bf = m_Paths.m_Bones[std::size_t(f)];
                for (int b = 1; b < nB; ++b)
                {
                    const int p = m_PT.m_Rig.m_Par[std::size_t(b)]; if (p < 0) continue;
                    ImVec2 A, B; if (m_Viewport.Project(Bf[std::size_t(p)] + Off, A) && m_Viewport.Project(Bf[std::size_t(b)] + Off, B)) DL->AddLine(A, B, Col, 1.5f);
                }
            }
            // the paths: a tick per frame, colour by speed (blue slow .. red fast at 4 m/s), the past dimmer than the future
            const int f0 = std::max(0, fNow - int(m_Paths.m_Window * Fps)), f1 = std::min(nF - 1, fNow + int(m_Paths.m_Window * Fps));
            m_Paths.m_Ticks.clear();
            for (std::size_t e = 0; e < m_Paths.m_Eff.size(); ++e)
            {
                const auto& Pe = m_Paths.m_P[e];
                ImVec2 Prev; bool bPrev = false;
                for (int f = f0; f <= f1; ++f)
                {
                    ImVec2 S; if (!m_Viewport.Project(Pe[std::size_t(f)] + Off, S)) { bPrev = false; continue; }
                    if (bPrev)
                    {
                        const float v = (Pe[std::size_t(f)] - Pe[std::size_t(f - 1)]).Length() * Fps, u = std::clamp(v / 4.0f, 0.0f, 1.0f);
                        const int al = f <= fNow ? 140 : 230;
                        DL->AddLine(Prev, S, IM_COL32(int(60 + 195 * u), int(140 - 60 * u), int(255 - 205 * u), al), 2.0f);
                    }
                    const bool bHot = m_Paths.m_HoverEff == m_Paths.m_Eff[e] && m_Paths.m_HoverFrame == f;
                    DL->AddCircleFilled(S, f == fNow ? 4.5f : bHot ? 5.0f : 1.8f, f == fNow ? IM_COL32(255, 255, 255, 255) : bHot ? IM_COL32(120, 220, 255, 255) : IM_COL32(230, 230, 230, 170));
                    if (bHot) DL->AddText(ImVec2(S.x + 10, S.y - 18), IM_COL32(255, 255, 255, 255), std::format("{} at frame {}: drag to change the motion here", m_PT.m_Rig.Name(m_Paths.m_Eff[e]), f).c_str());
                    if (Scope.m_bOn && f >= Scope.m_F0 && f <= Scope.m_F1) DL->AddCircle(S, 3.5f, IM_COL32(255, 170, 40, 230), 0, 1.5f);      // will change
                    if (f != fNow) m_Paths.m_Ticks.push_back({ m_Paths.m_Eff[e], f, S });
                    Prev = S; bPrev = true;
                }
            }
        }

        // after the viewport renders: the handles, the ghost, the clicks and keys
        void PoseAfterRender(const xskeleton_editor::viewport_item& Item) noexcept
        {
            m_PT.m_Screen.clear(); m_PT.m_TipScreen = ImVec2(-1, -1);
            std::string Err;
            if (!m_PT.m_bOn || !PoseRig(Err) || int(m_PoseBones.size()) != m_PT.m_Rig.count()) return;
            const auto& R = m_PT.m_Rig;
            auto* DL = ImGui::GetWindowDrawList();
            const auto Pins = m_PT.m_Drag >= 0 ? m_PT.m_DragPins : PoseEffectivePins(m_TimeSeconds);
            // the handles where the shown pose has them (the palm, the sole): a drag's preview, else the clip at the playhead
            m_PT.m_HandleAt.clear(); m_PT.m_PinBoxes.clear();
            {
                xanimation::pose Shown; std::string E2;
                const bool bHave = m_PT.m_bPreview ? (Shown = m_PT.m_Preview, true) : PoseAt(m_TimeSeconds, Shown, E2);
                if (bHave && Shown.count() == R.count())
                {
                    xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Shown);
                    const auto Off = m_PoseBones[0].m_Position - FK.WorldPosition(0);
                    for (int b : R.Effectors()) m_PT.m_HandleAt[b] = HandleModel(FK, b) + Off;
                }
            }
            for (int b : R.Effectors())
            {
                const auto At = m_PT.m_HandleAt.find(b);
                ImVec2 S; if (!m_Viewport.Project(At != m_PT.m_HandleAt.end() ? At->second : m_PoseBones[b].m_Position, S)) continue;
                m_PT.m_Screen.push_back({ b, S });
                const bool bPin = Pins.count(b) > 0, bHot = m_PT.m_Hover == b && !m_PT.m_bHoverTip, bDrag = m_PT.m_Drag == b && !m_PT.m_bFK;
                xskeleton_editor::handles::Draw(*DL, S, bPin ? xskeleton_editor::handles::kind::pinned : xskeleton_editor::handles::kind::effector, bHot, bDrag);
                const bool bPinHot = m_PT.m_PinHover == b;
                m_PT.m_PinBoxes.push_back({ b, xskeleton_editor::handles::PinIcon(*DL, S, bPin, bPinHot) });
                if (bHot) DL->AddText(ImVec2(S.x + 22, S.y - 8), IM_COL32(255, 255, 255, 255), std::format("{}{}", R.Name(b), bPin ? " (pinned)" : " (drag it)").c_str());
                if (bPinHot) DL->AddText(ImVec2(S.x + 22, S.y - 22), IM_COL32(255, 255, 255, 255), bPin ? "click: unpin" : "click: pin here");
            }
            // a part held still by Ctrl-click (a bone that is no handle): the pin at its joint
            for (int b : Pins)
            {
                if (b < 0 || b >= R.count() || m_PT.m_HandleAt.count(b)) continue;
                ImVec2 S; if (!m_Viewport.Project(m_PoseBones[b].m_Position, S)) continue;
                xskeleton_editor::handles::Draw(*DL, S, xskeleton_editor::handles::kind::pinned, false, false);
            }
            // the part under the mouse, lit: press and drag to pull that point; Ctrl-click holds it still
            if (m_PT.m_PartHover >= 0 && m_PT.m_Drag < 0)
            {
                ImVec2 A, B, H;
                if (m_Viewport.Project(m_PT.m_PartA, A) && m_Viewport.Project(m_PT.m_PartB, B) && m_Viewport.Project(m_PT.m_PartHit, H))
                {
                    const auto& Pt = R.m_Parts[m_PT.m_PartHover];
                    ImVec2 E; const bool bE = m_Viewport.Project(m_PT.m_PartA + xmath::fvec3(0, Pt.m_Radius, 0), E);
                    const float Th = bE ? std::max(4.0f, 2.0f * std::sqrt((E.x - A.x) * (E.x - A.x) + (E.y - A.y) * (E.y - A.y))) : 8.0f;
                    DL->AddLine(A, B, IM_COL32(255, 210, 90, 70), Th);
                    DL->AddCircleFilled(H, 4.0f, IM_COL32(255, 210, 90, 230));
                    const bool bPinned = Pins.count(Pt.m_Bone) > 0;
                    DL->AddText(ImVec2(H.x + 10, H.y - 8), IM_COL32(255, 255, 255, 220), std::format("{}: drag{}", R.Name(Pt.m_Bone), bPinned ? " (pinned: Ctrl-click frees it)" : ", Ctrl-click: hold still").c_str());
                }
            }
            // where the solid body touches while it is dragged (what holds the pose back): a glow at each touch, on the floor or on another part
            for (const auto& [Tc, S] : PoseTouchesOnScreen())
            {
                DL->AddCircleFilled(S, 10.0f, Tc.m_bFloor ? IM_COL32(255, 140, 60, 55) : IM_COL32(255, 90, 140, 55));
                DL->AddCircleFilled(S, 4.5f, Tc.m_bFloor ? IM_COL32(255, 160, 80, 230) : IM_COL32(255, 110, 160, 230));
            }
            {
                const ImVec2 M = ImGui::GetIO().MousePos;
                m_PT.m_PinHover = -1;
                if (m_PT.m_Drag < 0 && !m_PT.m_bGizmoUsing) for (const auto& [b, Box] : m_PT.m_PinBoxes) if (xskeleton_editor::handles::In(Box, M)) m_PT.m_PinHover = b;
            }
            if (m_PT.m_FKBone >= 0 && m_PT.m_FKBone < R.count())
            {   // the selected bone's tip: dragging it turns that bone alone
                int Tip = -1; for (int c = m_PT.m_FKBone + 1; c < R.count(); ++c) if (R.m_Par[c] == m_PT.m_FKBone) { Tip = c; break; }
                ImVec2 S;
                if (Tip >= 0 && m_Viewport.Project(m_PoseBones[Tip].m_Position, S))
                {
                    m_PT.m_TipScreen = S;
                    const bool bHot = m_PT.m_bHoverTip || (m_PT.m_Drag == m_PT.m_FKBone && m_PT.m_bFK);
                    DL->AddQuadFilled(ImVec2(S.x, S.y - 7), ImVec2(S.x + 7, S.y), ImVec2(S.x, S.y + 7), ImVec2(S.x - 7, S.y), bHot ? IM_COL32(120, 220, 255, 255) : IM_COL32(60, 170, 255, 255));
                    if (bHot) DL->AddText(ImVec2(S.x + 10, S.y - 8), IM_COL32(255, 255, 255, 255), std::format("{}: turn (FK)", R.m_Names[m_PT.m_FKBone]).c_str());
                }
            }
            PoseGizmo();
            // the ghost: where the handle was asked to go, the line to where it got, why it stopped
            if (m_PT.m_Drag >= 0)
            {
                ImVec2 T, A;
                const int Got = m_PT.m_bFK ? [&] { for (int c = m_PT.m_Drag + 1; c < R.count(); ++c) if (R.m_Par[c] == m_PT.m_Drag) return c; return m_PT.m_Drag; }() : m_PT.m_Drag;
                const auto GotAt = m_PT.m_bFK ? m_PoseBones[Got].m_Position : (m_PT.m_HandleAt.count(Got) ? m_PT.m_HandleAt[Got] : m_PoseBones[Got].m_Position);
                if (m_Viewport.Project(m_PT.m_Target, T) && m_Viewport.Project(GotAt, A))
                {
                    const bool bMiss = m_PT.m_Note != "reached";
                    DL->AddCircle(T, 9.0f, bMiss ? IM_COL32(255, 80, 80, 230) : IM_COL32(255, 255, 255, 160), 0, 2.0f);
                    if (bMiss) DL->AddLine(T, A, IM_COL32(255, 80, 80, 200), 2.0f);
                    DL->AddText(ImVec2(T.x + 12, T.y + 4), bMiss ? IM_COL32(255, 120, 120, 255) : IM_COL32(220, 255, 220, 255), m_PT.m_Note.c_str());
                }
            }
            if (m_PT.m_Cand >= 0 && m_PT.m_Cand < int(m_Suggest.m_Candidates.size()))
            {
                ImVec2 S; if (R.m_Head >= 0 && m_Viewport.Project(m_PoseBones[R.m_Head].m_Position, S))
                    DL->AddText(ImVec2(S.x + 14, S.y - 24), IM_COL32(120, 220, 255, 255), std::format("Suggestion {}/{} (seed {}): Tab next, Enter accept, Esc keep yours", m_PT.m_Cand + 1, m_Suggest.m_Candidates.size(), m_Suggest.m_Candidates[m_PT.m_Cand].m_Seed).c_str());
            }

            // C88 (1b): a motion-path tick under the mouse (the handles win)
            m_Paths.m_HoverEff = m_Paths.m_HoverFrame = -1;
            if (m_Paths.m_bOn && m_PT.m_Drag < 0 && m_PT.m_Hover < 0 && m_PT.m_PinHover < 0 && m_Viewport.Over())
            {
                const ImVec2 M = ImGui::GetIO().MousePos; float Best = 7.0f * 7.0f;
                for (const auto& Tk : m_Paths.m_Ticks) { const float d = (Tk.m_S.x - M.x) * (Tk.m_S.x - M.x) + (Tk.m_S.y - M.y) * (Tk.m_S.y - M.y); if (d < Best) { Best = d; m_Paths.m_HoverEff = Tk.m_Eff; m_Paths.m_HoverFrame = Tk.m_Frame; } }
                if (m_Paths.m_HoverEff >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    if (auto* pClip = SelectedClip()) { m_TimeSeconds = std::clamp(float(m_Paths.m_HoverFrame) / float(std::max(1, m_Paths.m_FPS)), 0.0f, session::ClipLength(*pClip)); m_LoopsElapsed = 0; m_bPlaying = false; }
                    m_Paths.m_Grab = m_Paths.m_HoverEff;
                }
            }
            bool bGrab = false;
            if (m_Paths.m_Grab >= 0 && m_PT.m_Drag < 0)
            {   // the frame after the playhead moved: the handle now stands at the tick that was clicked
                if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) { m_PT.m_Hover = m_Paths.m_Grab; m_PT.m_bHoverTip = false; bGrab = true; }
                if (m_Paths.m_Grab != m_PT.m_Hover || !bGrab) m_Paths.m_Grab = -1;
            }
            // grab anywhere: the part of the body under the mouse (lit when drawn); a press on it that moves 4 px is a drag of that point
            m_PT.m_PartHover = -1;
            if (m_Viewport.Over() && m_PT.m_Drag < 0 && m_PT.m_Hover < 0 && m_PT.m_PinHover < 0 && !R.m_Parts.empty() && int(m_PoseBones.size()) == R.count())
            {
                std::string E3; xanimation::pose Now;
                if (PoseAt(m_TimeSeconds, Now, E3))
                {
                    xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Now);
                    const auto Off = m_PoseBones[0].m_Position - FK.WorldPosition(0);
                    xmath::fvec3 HitM;
                    m_PT.m_PartHover = PosePartAt(Now, Off, ImGui::GetIO().MousePos, HitM, m_PT.m_PartHit);
                    if (m_PT.m_PartHover >= 0 && m_PT.m_Press < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyCtrl && !m_bMaskEdit && !ImGuizmo::IsOver())
                    { m_PT.m_Press = m_PT.m_PartHover; m_PT.m_PressAt = ImGui::GetIO().MousePos; m_PT.m_PressAttachM = HitM; }
                    else if (m_PT.m_PartHover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::GetIO().KeyCtrl)
                        PoseTogglePin(R.m_Parts[m_PT.m_PartHover].m_Bone);      // Ctrl-click: that part held still (its bone pinned)
                }
            }
            if (m_PT.m_Press >= 0 && m_PT.m_Drag < 0)
            {
                const ImVec2 Mouse = ImGui::GetIO().MousePos;
                if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || m_PT.m_Press >= int(R.m_Parts.size())) m_PT.m_Press = -1;     // a click: the bone pick below did its work
                else if ((Mouse.x - m_PT.m_PressAt.x) * (Mouse.x - m_PT.m_PressAt.x) + (Mouse.y - m_PT.m_PressAt.y) * (Mouse.y - m_PT.m_PressAt.y) > 16.0f)
                {
                    std::string E2;
                    const int Bone = R.m_Parts[m_PT.m_Press].m_Bone; m_PT.m_Press = -1;
                    if (PoseAt(m_TimeSeconds, m_PT.m_Base, E2))
                    {
                        m_PT.m_bFK = false; m_PT.m_Drag = Bone; m_PT.m_Time = m_TimeSeconds; m_PT.m_Cand = -1;
                        m_PT.m_bGrabPoint = true; m_PT.m_GrabAttachB = PoseAttachB(Bone, m_PT.m_PressAttachM);
                        m_PT.m_DragPins = PoseEffectivePins(m_TimeSeconds);
                        m_PT.m_Preview = m_PT.m_Base;
                        xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(m_PT.m_Base);
                        m_PT.m_Offset = m_PoseBones[Bone].m_Position - FK.WorldPosition(Bone);
                        m_PT.m_Plane = m_PT.m_Start = FK.WorldPosition(Bone) + FK.WorldRotation(Bone) * m_PT.m_PressAttachM + m_PT.m_Offset;
                        m_PT.m_Target = m_PT.m_Start;
                        m_PT.m_Normal = m_Viewport.m_Scene.m_View.RayFromScreen(m_PT.m_PressAt.x, m_PT.m_PressAt.y).NormalizeSafeCopy();
                        m_PT.m_FKBone = -1;
                    }
                    else m_PT.m_Note = E2;
                }
            }
            // mouse: a handle wins over a bone pick; right-click pins; a click on a bone selects it for FK
            if ((m_Viewport.Over() || bGrab) && m_PT.m_Drag < 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
            {
                const ImVec2 Mouse = ImGui::GetIO().MousePos;
                if (m_PT.m_PinHover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) PoseTogglePin(m_PT.m_PinHover);
                else if (m_PT.m_Hover >= 0 && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || bGrab))
                {
                    m_Paths.m_Grab = -1; m_PT.m_bGrabPoint = false; m_PT.m_Press = -1;
                    std::string E2;
                    if (PoseAt(m_TimeSeconds, m_PT.m_Base, E2))
                    {
                        m_PT.m_bFK = m_PT.m_bHoverTip; m_PT.m_Drag = m_PT.m_Hover; m_PT.m_Time = m_TimeSeconds; m_PT.m_Cand = -1;
                        m_PT.m_DragPins = PoseEffectivePins(m_TimeSeconds);
                        m_PT.m_Preview = m_PT.m_Base;       // (the drag's seed starts at its start pose)
                        xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(m_PT.m_Base);
                        int Grab = m_PT.m_Drag;
                        if (m_PT.m_bFK) for (int c = Grab + 1; c < R.count(); ++c) if (R.m_Par[c] == m_PT.m_Drag) { Grab = c; break; }
                        m_PT.m_Offset = m_PoseBones[Grab].m_Position - FK.WorldPosition(Grab);
                        m_PT.m_Plane = m_PT.m_Start = m_PT.m_Target = m_PT.m_bFK ? m_PoseBones[Grab].m_Position : HandleModel(FK, Grab) + m_PT.m_Offset;
                        m_PT.m_Normal = m_Viewport.m_Scene.m_View.RayFromScreen(Mouse.x, Mouse.y).NormalizeSafeCopy();
                    }
                    else m_PT.m_Note = E2;
                }
                else if (m_PT.m_Hover >= 0 && !m_PT.m_bHoverTip && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                {
                    PoseTogglePin(m_PT.m_Hover);
                }
                else if (!m_bMaskEdit && !ImGuizmo::IsOver() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    int iBone = -1; float T = 0;
                    m_PT.m_FKBone = m_Viewport.PickBone(Item, Mouse, iBone, T) ? iBone : -1;
                }
            }
            // keys over the viewport: S suggests, Tab cycles, Enter accepts, Esc keeps the user's pose
            if (m_Viewport.Over() && !ImGui::GetIO().WantTextInput && m_PT.m_Drag < 0)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_S, false) && !ImGui::GetIO().KeyCtrl) xeditor::LogConsole(PoseSuggest("", m_PT.m_Prompt).substr(0, 300), xeditor::log_source::User);
                if (ImGui::IsKeyPressed(ImGuiKey_K, false) && !ImGui::GetIO().KeyCtrl) xeditor::LogConsole(KeySelected(m_TimeSeconds, ImGui::GetIO().KeyShift).substr(0, 300), xeditor::log_source::User);
                if (ImGui::IsKeyPressed(ImGuiKey_G, false) && !ImGui::GetIO().KeyCtrl && !R.m_Parts.empty()) xeditor::LogConsole(PoseSettle(m_TimeSeconds, 60, true).substr(0, 300), xeditor::log_source::User);     // settle: the body rests on the floor and its pins
                if (m_PT.m_Cand >= 0)
                {
                    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) && !m_Suggest.m_Candidates.empty()) m_PT.m_Cand = (m_PT.m_Cand + 1) % int(m_Suggest.m_Candidates.size());
                    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) xeditor::LogConsole(PoseSuggestAccept(m_PT.m_Cand).substr(0, 300), xeditor::log_source::User);
                    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) m_PT.m_Cand = -1;
                }
            }
        }

        // The selected bone's rotate gizmo (ImGuizmo, the bone's own axes: twist and swing): a drag previews the turn, the release writes it as
        // the bone's key on the top Pose layer (ONE undo step), Esc cancels. Its console twin: PoseRotate.
        void PoseGizmo() noexcept
        {
            const auto& R = m_PT.m_Rig;
            const int b = m_PT.m_FKBone;
            const bool bOn = m_PT.m_bGizmo && b >= 0 && b < R.count() && R.m_Par[b] >= 0 && m_PT.m_Drag < 0 && m_Viewport.RectSize().x > 1 && m_Viewport.RectSize().y > 1;
            if (!bOn) { m_PT.m_bGizmoUsing = false; return; }
            std::string Err;
            xanimation::pose Base;
            if (m_PT.m_bGizmoUsing) Base = m_PT.m_GizmoBase;
            else if (!PoseAt(m_TimeSeconds, Base, Err)) return;
            const xanimation::pose& Cur = (m_PT.m_bGizmoUsing && m_PT.m_bPreview) ? m_PT.m_Preview : Base;
            xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Cur);
            const auto Off = m_PoseBones[0].m_Position - FK.WorldPosition(0);
            xmath::fmat4 World(xmath::fvec3(1, 1, 1), FK.WorldRotation(b), FK.WorldPosition(b) + Off);

            ImGuizmo::BeginFrame();
            ImGuizmo::SetOrthographic(false);
            ImGuizmo::SetDrawlist();
            ImGuizmo::SetRect(m_Viewport.RectMin().x, m_Viewport.RectMin().y, m_Viewport.RectSize().x, m_Viewport.RectSize().y);
            const xmath::fmat4 W2V = m_Viewport.m_Scene.m_View.getW2V();
            xmath::fmat4 Proj = m_Viewport.m_Scene.m_View.getV2C();
            Proj.m_10 = -Proj.m_10; Proj.m_11 = -Proj.m_11; Proj.m_12 = -Proj.m_12; Proj.m_13 = -Proj.m_13;      // ImGuizmo is OpenGL-convention (undo the Vulkan Y flip)
            const float Snap[3] = { 15.0f, 15.0f, 15.0f };
            const bool bChanged = ImGuizmo::Manipulate(reinterpret_cast<const float*>(&W2V), reinterpret_cast<const float*>(&Proj), ImGuizmo::ROTATE, ImGuizmo::LOCAL
                                                      , reinterpret_cast<float*>(&World), nullptr, ImGui::GetIO().KeyCtrl ? Snap : nullptr);
            const bool bUsing = ImGuizmo::IsUsing();
            if (!bUsing) m_PT.m_bGizmoCancelled = false;
            if (bUsing && !m_PT.m_bGizmoUsing && !m_PT.m_bGizmoCancelled) { m_PT.m_bGizmoUsing = true; m_PT.m_GizmoBase = Base; m_PT.m_GizmoTime = m_TimeSeconds; m_PT.m_Cand = -1; }
            if (m_PT.m_bGizmoUsing && ImGui::IsKeyPressed(ImGuiKey_Escape)) { m_PT.m_bGizmoUsing = false; m_PT.m_bGizmoCancelled = true; m_PT.m_bPreview = false; m_PT.m_Note = "cancelled"; return; }
            if (m_PT.m_bGizmoUsing && bChanged)
            {
                xanimation::body_ik FB; FB.Setup(R.m_Par); FB.ComputeWorld(m_PT.m_GizmoBase);
                const auto Rp = FB.WorldRotation(R.m_Par[b]);
                m_PT.m_Preview = m_PT.m_GizmoBase;
                m_PT.m_Preview.m_Rotation[b] = (Rp.ConjugateCopy() * World.ExtractRotation()).NormalizeCopy();
                m_PT.m_bPreview = true; m_PT.m_PreviewTime = m_PT.m_GizmoTime;
            }
            if (m_PT.m_bGizmoUsing && !bUsing)
            {   // released: the key, one undo step
                m_PT.m_bGizmoUsing = false;
                if (m_PT.m_bPreview)
                {
                    const auto P = m_PT.m_Preview; m_PT.m_bPreview = false;
                    const auto C = m_PT.m_bAutoKey ? PoseCommit(P, m_PT.m_GizmoTime, std::format("Pose rotate {}", R.m_Names[b]), b) : PosePend(P, m_PT.m_GizmoTime);
                    m_PT.m_Note = C.find(" keys on layer ") != std::string::npos ? std::format("{} turned", R.m_Names[b]) : C;
                    xeditor::LogConsole(std::format("Pose: {} ({})", m_PT.m_Note, C.substr(0, 160)), xeditor::log_source::User);
                }
            }
        }

        // the console's gizmo: the bone turned by Turn (degrees about the model's x, y, z, applied to its current world rotation) at a time, as keys
        std::string PoseRotate(const std::string& Bone, const xmath::fvec3& TurnDeg, double Seconds) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "PoseRotate: " + Err;
            const auto& R = m_PT.m_Rig;
            const int b = R.Find(Bone);
            if (b < 0 || R.m_Par[b] < 0) return std::format("PoseRotate: no bone '{}' that can turn", Bone);
            xanimation::pose Base; if (!PoseAt(Seconds, Base, Err)) return "PoseRotate: " + Err;
            xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Base);
            constexpr float D = 3.14159265f / 180.0f;
            const auto Turn = (xanimation::details::AxisAngle(xmath::fvec3(0, 0, 1), TurnDeg.m_Z * D) * xanimation::details::AxisAngle(xmath::fvec3(0, 1, 0), TurnDeg.m_Y * D) * xanimation::details::AxisAngle(xmath::fvec3(1, 0, 0), TurnDeg.m_X * D)).NormalizeCopy();
            auto P = Base;
            P.m_Rotation[b] = (FK.WorldRotation(R.m_Par[b]).ConjugateCopy() * Turn * FK.WorldRotation(b)).NormalizeCopy();
            return "PoseRotate: " + PoseCommit(P, Seconds, std::format("Pose rotate {}", R.m_Names[b]), b);
        }

        // the Pose tool's bar over the viewport
        void PoseToolbar() noexcept
        {
            if (ImGui::Checkbox("Pose", &m_PT.m_bOn) && m_PT.m_bOn) PoseFrame();
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Posing handles: drag a hand, foot, head or the hips (full-body IK, feet in contact held); right-click a handle pins it;\nclick a bone, then drag its tip to turn it alone. Releasing writes keys on the top Pose layer (one undo step).\nS: Suggest Pose (Tab: next, Enter: accept, Esc: keep yours).");
            if (!m_PT.m_bOn) return;
            auto Preset = [&](const char* L, std::initializer_list<int> B) { ImGui::SameLine(); if (ImGui::SmallButton(L)) { m_PT.m_Pins.clear(); for (int b : B) if (b >= 0) m_PT.m_Pins.insert(b); } };
            std::string Err; PoseRig(Err);
            const auto& R = m_PT.m_Rig;
            ImGui::SameLine(); ImGui::TextDisabled("Pins:");
            Preset("Feet", { R.m_LF, R.m_RF }); Preset("Hands", { R.m_LH, R.m_RH }); Preset("Both", { R.m_LF, R.m_RF, R.m_LH, R.m_RH }); Preset("None", {});
            {   // Bone limits: the top Pose layer's BoneLimits (posing and its IK keys respect the skeleton's joint limits); one undo step
                auto* pOv = SelectedOv();
                const int iTop = pOv ? int(pOv->m_Layers.size()) - 1 : -1;
                const bool bPoseTop = iTop >= 0 && pOv->m_Layers[iTop].m_Kind == xanim_package_desc::layer_kind::POSE;
                bool bOn = PoseLimitsOn();
                ImGui::SameLine(); ImGui::BeginDisabled(!bPoseTop || R.m_Lim.empty());
                if (ImGui::Checkbox("Bone limits", &bOn)) SetLayer(iTop, "BoneLimits", bOn ? "true" : "false", bOn ? "false" : "true");
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text(R.m_Lim.empty()
                    ? "The skeleton's joint limits are off (turn them on in the Skeleton Editor's Joints mode): posing is free"
                    : "Posing and IK keys keep every joint inside the skeleton's limits (this Pose layer's BoneLimits).\nTurn off only for an impossible pose, such as a broken leg.");
            }
            ImGui::SameLine(); ImGui::Checkbox("Auto feet", &m_PT.m_bAutoPins);
            ImGui::SameLine(); ImGui::BeginDisabled(R.m_Parts.empty()); ImGui::Checkbox("Solid", &m_PT.m_bSolid); ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text(R.m_Parts.empty()
                ? "Solid posing needs a body with bones to make its parts from"
                : "On: no part of the body goes into the floor or into another part while you pose - a hand stops on the floor or on the chest.\nOff: posing goes through (a sword through a body). Console: PoseDrag -Solid 0|1\nA person's parts are sized from the leg; any other body's are made from its bones.");
            ImGui::SameLine(); ImGui::Checkbox("Keep feet paths", &m_PT.m_bPreserveFeet);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("On: an edit keeps each foot on its own path while it swings, and pinned while it is down -\nmove the hips across a walk and the feet keep stepping. Off: only the feet in contact are held.\nConsole: PosePin -Preset \"Preserve 1|0\"");
            ImGui::SameLine(); ImGui::Checkbox("Paths", &m_Paths.m_bOn);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Motion paths: where the hands, feet, hips and head travel around the playhead (a tick per frame,\nblue slow .. red fast), with onion ghosts of the body before (blue) and after (orange).\nConsole: MotionPaths -On 1 [-Window s] [-Onion n] [-Step frames]");
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, m_PT.m_bAutoKey ? IM_COL32(170, 40, 40, 255) : IM_COL32(70, 70, 70, 255));
            if (ImGui::SmallButton(m_PT.m_bAutoKey ? "Auto-key" : "Auto-key off")) { m_PT.m_bAutoKey = !m_PT.m_bAutoKey; if (m_PT.m_bAutoKey) m_PT.m_bPending = false; }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Auto-key (red): every edit writes keys at the playhead.\nOff: an edit is a pending pose (shown) that K keys; moving the playhead drops it.\nK: key the selected bone (or the last dragged handle as an IK key); Shift+K: every bone the layer keys.");
            ImGui::SameLine(); if (ImGui::SmallButton("Key (K)")) xeditor::LogConsole(KeySelected(m_TimeSeconds, false).substr(0, 300), xeditor::log_source::User);
            ImGui::SameLine(); if (ImGui::SmallButton("Key IK")) { if (m_PT.m_LastEff >= 0) xeditor::LogConsole(IkKey(m_PT.m_Rig.m_Names[m_PT.m_LastEff], m_TimeSeconds, nullptr, -1, false, false).substr(0, 300), xeditor::log_source::User); else m_PT.m_Note = "drag a handle first: Key IK keys its target"; }
            if (ImGui::IsItemHovered()) xeditor::hint::Text("An IK key for the last dragged handle: its target (and pin) at the playhead; between IK keys the body is solved on every frame");
            ImGui::SameLine(); if (ImGui::SmallButton("Mirror")) xeditor::LogConsole(PoseMirror(m_TimeSeconds).substr(0, 300), xeditor::log_source::User);
            ImGui::SameLine(); if (ImGui::SmallButton("Copy")) { xanimation::pose P; if (PoseAt(m_TimeSeconds, P, Err)) { m_PT.m_Copy.resize(P.count()); for (int b = 0; b < P.count(); ++b) m_PT.m_Copy[b] = P.get(b); } }
            ImGui::SameLine(); ImGui::BeginDisabled(m_PT.m_Copy.empty()); if (ImGui::SmallButton("Paste")) xeditor::LogConsole(PosePasteAt(m_TimeSeconds).substr(0, 300), xeditor::log_source::User); ImGui::EndDisabled();
            ImGui::SameLine(); if (ImGui::SmallButton("Suggest (S)")) xeditor::LogConsole(PoseSuggest("", m_PT.m_Prompt).substr(0, 300), xeditor::log_source::User);
            ImGui::SameLine(); ImGui::SetNextItemWidth(160); ImGui::InputTextWithHint("##poseprompt", "what the pose is (optional)", m_PT.m_Prompt, sizeof(m_PT.m_Prompt));
            if (!m_PT.m_Note.empty()) { ImGui::SameLine(); ImGui::TextColored(m_PT.m_Note == "reached" ? ImVec4(0.6f, 1, 0.6f, 1) : ImVec4(1, 0.6f, 0.5f, 1), "%s", m_PT.m_Note.c_str()); }
        }

        // the camera on the character where it is now (a walk leaves the frame the clip opened with)
        void PoseFrame() noexcept
        {
            if (m_PoseBones.empty()) return;
            xmath::fvec3 Mn = m_PoseBones[0].m_Position, Mx = Mn;
            for (const auto& B : m_PoseBones) { Mn = Mn.Min(B.m_Position); Mx = Mx.Max(B.m_Position); }
            m_Viewport.m_Scene.m_Center = (Mn + Mx) * 0.5f;
            m_Viewport.m_Scene.m_Radius = std::max(0.25f, (Mx - Mn).Length() * 0.6f);
            m_Viewport.m_Scene.m_bReframe = true;
        }

        std::string PosePasteAt(double Seconds) noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "PosePaste: " + Err;
            if (int(m_PT.m_Copy.size()) != m_PT.m_Rig.count()) return "PosePaste: nothing copied (PoseCopy first)";
            xanimation::pose P; P.resize(m_PT.m_Rig.count());
            for (int b = 0; b < P.count(); ++b) P.set(b, m_PT.m_Copy[b]);
            return "PosePaste: " + PoseCommit(P, Seconds, "Pose paste");
        }

        std::string PoseToolInfo() noexcept
        {
            std::string Err;
            if (!PoseRig(Err)) return "PoseTool: " + Err;
            const auto& R = m_PT.m_Rig;
            const auto Pins = PoseEffectivePins(m_TimeSeconds);
            std::string T = std::format("PoseTool: {}; time {:.3f} s; limits {}; auto feet {}; solid {}\n", m_PT.m_bOn ? "on" : "off", m_TimeSeconds, R.m_Lim.empty() ? "none (the skeleton's limits are off)" : PoseLimitsOn() ? "the skeleton's" : "off for this layer (BoneLimits)", m_PT.m_bAutoPins ? "on" : "off", R.m_Parts.empty() ? std::string("none (no bones to make parts from)") : std::format("{} ({} parts{})", m_PT.m_bSolid ? "on" : "off", R.m_Parts.size(), R.m_bBoneParts ? ", made from the bones" : R.m_bRagdollParts ? ", the ragdoll's shapes" : ", a person's"));
            for (int b : R.Effectors())
            {
                ImVec2 S(-1, -1); for (const auto& [h, P] : m_PT.m_Screen) if (h == b) S = P;
                ImVec2 Pc(-1, -1); for (const auto& [h, Box] : m_PT.m_PinBoxes) if (h == b) Pc = ImVec2((Box.first.x + Box.second.x) * 0.5f, (Box.first.y + Box.second.y) * 0.5f);
                const auto& A = R.m_AttachM[b];
                T += std::format("handle {} ({}): screen {:.0f} {:.0f}; pin icon {:.0f} {:.0f}; attach {:.3f} {:.3f} {:.3f} ({}){}{}\n", R.Name(b), R.m_Names[b], S.x, S.y, Pc.x, Pc.y, A.m_X, A.m_Y, A.m_Z, A.Length() > 0 ? (b == R.m_LF || b == R.m_RF ? "sole" : "palm") : "the joint", Pins.count(b) ? " pinned" : "", m_PT.m_Pins.count(b) ? " (by the user)" : m_PT.m_Unpinned.count(b) ? " (contact pin off)" : "");
            }
            T += "contacts: " + m_PT.m_ContactText + "\n";
            // the solid parts on screen (the middle of each, where a press grabs it), the one under the mouse, and the pins: what a test of the
            // mouse needs to press a part, and to see a Ctrl-click hold it
            {
                std::string E3; xanimation::pose Now;
                if (!R.m_Parts.empty() && int(m_PoseBones.size()) == R.count() && PoseAt(m_TimeSeconds, Now, E3))
                {
                    xanimation::body_ik FK; FK.Setup(R.m_Par); FK.ComputeWorld(Now);
                    const auto Off = m_PoseBones[0].m_Position - FK.WorldPosition(0);
                    for (int i = 0; i < int(R.m_Parts.size()); ++i)
                    {
                        const auto& Pt = R.m_Parts[i]; ImVec2 Sc(-1, -1);
                        const auto Mid = (FK.WorldHandle(Pt.m_Bone, Pt.m_A) + FK.WorldHandle(Pt.m_Bone, Pt.m_B)) * 0.5f + Off;
                        if (!m_Viewport.Project(Mid, Sc)) Sc = ImVec2(-1, -1);
                        T += std::format("part {} {}: screen {:.0f} {:.0f}\n", i, R.m_Names[Pt.m_Bone], Sc.x, Sc.y);
                    }
                }
                T += std::format("under the mouse: {}\n", m_PT.m_PartHover >= 0 && m_PT.m_PartHover < int(R.m_Parts.size()) ? R.m_Names[R.m_Parts[m_PT.m_PartHover].m_Bone] : std::string("none"));
                std::string Pn; for (int b : PoseEffectivePins(m_TimeSeconds)) { if (!Pn.empty()) Pn += ' '; Pn += R.m_Names[b]; }
                T += "pins: " + (Pn.empty() ? std::string("none") : Pn) + "\n";
                const auto& SR = m_PT.m_SolidRep;
                T += std::format("solid, the last solve: {} rounds, {} keep-outs, {} touching, deepest in {:.2f} (plain {}, model units)\n", SR.m_Rounds, SR.m_KeepOuts, SR.m_Touching, SR.m_DeepestIn, SR.m_DeepestWas < 0 ? std::string("not known: a drag's frame") : std::format("{:.2f}", SR.m_DeepestWas));
                for (const auto& [Tc, S] : PoseTouchesOnScreen()) T += std::format("touch {} ({}): screen {:.0f} {:.0f}\n", R.m_Names[Tc.m_Bone], Tc.m_bFloor ? "the floor" : "another part", S.x, S.y);
                if (m_PT.m_DragSolves > 0) T += std::format("the last drag: {} solves, {:.2f} ms each on average, the slowest {:.2f} ms, the last {:.2f} ms\n", m_PT.m_DragSolves, m_PT.m_DragMs / m_PT.m_DragSolves, m_PT.m_DragMaxMs, m_PT.m_LastSolveMs);
            }
            if (m_PT.m_FKBone >= 0) T += std::format("FK bone: {}; tip screen {:.0f} {:.0f}\n", R.m_Names[m_PT.m_FKBone], m_PT.m_TipScreen.x, m_PT.m_TipScreen.y);
            T += std::format("drag: {}; last: {}; candidates {} (showing {})", m_PT.m_Drag >= 0 ? R.Name(m_PT.m_Drag) : "none", m_PT.m_Note.empty() ? "(none)" : m_PT.m_Note, m_Suggest.m_Candidates.size(), m_PT.m_Cand);
            return T;
        }

        static std::string SafeFileName(std::string N) noexcept
        {
            for (auto& c : N) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
            return N.empty() ? "KimodoClip" : N;
        }

        // The preview goes into the assets: the .bvh (+ .kimodo.txt) in the Kimodo folder, an import source entry, the descriptor saved and compiled
        // E42 gate E: the previewed take (a video capture or a prompt's motion) as a LAYER of the selected clip at the playhead: saved as
        // KimodoAccept saves it, a layer source (not a clip of its own), and a Kimodo layer whose accepted take it is - one undo step
        std::string KimodoAcceptLayer(std::string Name) noexcept
        {
            auto* pDesc = Desc(); auto* pOv = SelectedOv();
            if (!m_K.m_bPreview || !pDesc) return "KimodoAccept: nothing to accept (generate first)";
            if (!pOv) return "KimodoAccept: -Layer 1 needs a selected clip (SelectClip)";
            if (Name.empty()) Name = m_K.m_Name;
            Name = SafeFileName(Name);
            const std::wstring Folder = pDesc->m_Kimodo.m_Folder;
            const auto Dir = ProjectPath() / Folder;
            std::error_code Ec; std::filesystem::create_directories(Dir, Ec);
            std::wstring File = xstrtool::To(Name) + L".bvh";
            for (int i = 2; std::filesystem::exists(Dir / File); ++i) File = std::format(L"{}_{}.bvh", xstrtool::To(Name), i);
            std::filesystem::copy_file(m_K.m_Job.m_Bvh, Dir / File, Ec);
            if (Ec) return "KimodoAccept: could not write " + (Dir / File).string() + ": " + Ec.message();
            {
                std::ofstream Info(Dir / (std::filesystem::path(File).stem().wstring() + L".kimodo.txt"));
                Info << "generator: " << (m_K.m_SeedUsed == 0 && m_K.m_PromptUsed.starts_with("Video ") ? "xmocap capture" : "NVIDIA Kimodo (Kimodo-SOMA-RP-v1.2) through xkimodo")
                     << "\nprompt: " << m_K.m_PromptUsed << "\nseconds: " << m_K.m_SecondsUsed << "\nseed: " << m_K.m_SeedUsed << "\nfor: a layer of clip '" << pOv->m_Name << "'\n";
            }
            const auto Rel = Folder + L"\\" + File;
            const auto Stem = xstrtool::To(std::filesystem::path(File).stem().wstring());
            const double Sec = m_K.m_Preview.m_nFrames > 0 && m_K.m_Preview.m_FrameTime > 0 ? m_K.m_Preview.m_nFrames * m_K.m_Preview.m_FrameTime : m_K.m_SecondsUsed;
            const auto T0 = std::int64_t(std::llround(std::max(0.0, double(m_TimeSeconds)) * 6000.0)), T1 = T0 + std::int64_t(std::llround(Sec * 6000.0));
            const int n = int(pOv->m_Layers.size());
            const auto Prompt = m_K.m_PromptUsed; const int Seed = m_K.m_SeedUsed;
            const auto E = DirectOneStep(std::format("Accept '{}' as a layer", Stem), [&](desc& D) -> std::string
            {
                auto& S = D.m_ImportSources.emplace_back();
                S.m_Kind = xanim_package_desc::import_kind::DIFFERENT_SKELETON_ASSET; S.m_Path = Rel; S.m_Retarget = D.m_Kimodo.m_Retarget;
                auto& Cl = S.m_Clips.emplace_back(); Cl.m_OriginalName = "Motion"; Cl.m_Name = Stem; Cl.m_bDelete = true;       // a layer's source, not an output clip
                auto& L = SelectedOv()->m_Layers.emplace_back();
                L.m_Id = NextLayerId(D); L.m_Name = Stem; L.m_Kind = xanim_package_desc::layer_kind::KIMODO; L.m_Mode = xanim_package_desc::layer_mode::OVERRIDE;
                L.m_Start = T0; L.m_End = T1; L.m_Prompt = Prompt; L.m_Seed = Seed; L.m_Seconds = float(Sec); L.m_Steps = 0;
                L.m_bRotation = true; L.m_bPosition = true;
                L.m_SourceKey = Rel; L.m_SourceClip = "Motion"; L.m_TrimIn = 0; L.m_TrimOut = -1; L.m_Rate = 1.0; L.m_bReverse = false;
                L.m_AcceptedSig = KimodoReqSig(L);
                return {};
            });
            if (!E.empty()) return "KimodoAccept: " + E;
            m_iLayer = n;
            (void)m_Undo.Query("Save");
            (void)m_Undo.Query("Compile");
            KimodoDiscard();
            m_K.m_bStatusError = false;
            m_K.m_Status = std::format("saved {} as layer {} '{}' of clip '{}', {:.2f} .. {:.2f} s; one undo step; the package is compiling", xstrtool::To(Rel), n, Stem, pOv->m_Name, T0 / 6000.0, T1 / 6000.0);
            return "KimodoAccept: " + m_K.m_Status;
        }

        std::string KimodoAccept(std::string Name, xanim_package::root_motion_mode RootMotion = xanim_package::root_motion_mode::NONE) noexcept
        {
            auto* pDesc = Desc();
            if (!m_K.m_bPreview || !pDesc) return "KimodoAccept: nothing to accept (generate first)";
            if (Name.empty()) Name = m_K.m_Name;
            Name = SafeFileName(Name);
            const std::wstring Folder = pDesc->m_Kimodo.m_Folder;
            const auto Dir = ProjectPath() / Folder;
            std::error_code Ec;
            std::filesystem::create_directories(Dir, Ec);
            std::wstring File = xstrtool::To(Name) + L".bvh";
            for (int i = 2; std::filesystem::exists(Dir / File); ++i) File = std::format(L"{}_{}.bvh", xstrtool::To(Name), i);
            std::filesystem::copy_file(m_K.m_Job.m_Bvh, Dir / File, Ec);
            if (Ec) return "KimodoAccept: could not write " + (Dir / File).string() + ": " + Ec.message();
            {
                std::ofstream Info(Dir / (std::filesystem::path(File).stem().wstring() + L".kimodo.txt"));
                Info << "generator: NVIDIA Kimodo (Kimodo-SOMA-RP-v1.2) through xkimodo\nprompt: " << m_K.m_PromptUsed << "\nseconds: " << m_K.m_SecondsUsed
                     << "\nseed: " << m_K.m_SeedUsed << "\nsteps: 100\ncfg: 2 2\n";
            }

            const int n = int(pDesc->m_ImportSources.size());
            const auto Base = std::format("AnimPackage/ImportSources[G:{}]/", n);
            const auto Rel  = xstrtool::To(Folder + L"\\" + File);
            const auto Rt   = std::format("{:016X}, {:016X}", pDesc->m_Kimodo.m_Retarget.m_Instance.m_Value, xrsc::retarget_type_guid_v.m_Value);
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote("AnimPackage/ImportSources[]"), xeditor::Quote(std::to_string(n + 1)), xeditor::Quote(std::to_string(n))));
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Type"), xeditor::Quote("Different skeleton: animation asset")));
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Path"), xeditor::Quote(Rel)));
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Retarget"), xeditor::Quote(Rt)));
            // the BVH's one take is "Motion": the clip is named after the file (the compile keeps a clip entry whose OriginalName it finds)
            const auto ClipName = xstrtool::To(std::filesystem::path(File).stem().wstring());
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Clips[]"), xeditor::Quote("1")));
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Clips[G:0]/OriginalName"), xeditor::Quote("Motion")));
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Clips[G:0]/Name"), xeditor::Quote(ClipName)));
            if (RootMotion != xanim_package::root_motion_mode::NONE)      // (an interaction's take moves the character: it carries root motion like the interaction)
                xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {}", xeditor::Quote(Base + "Clips[G:0]/RootMotion"), xeditor::Quote(RootMotion == xanim_package::root_motion_mode::XYZ ? "XYZ" : "XZ Only")));
            (void)m_Undo.Query("Save");
            (void)m_Undo.Query("Compile");

            KimodoDiscard();
            m_K.m_bStatusError = false;
            m_K.m_Status = std::format("saved {} and added it as import source {}; the package is compiling", Rel, n);
            return "KimodoAccept: " + m_K.m_Status;
        }

        // drops the preview, and a generation or capture still running (E42 gate E: the console's way to Cancel); its temp files go too.
        // true: a running job was stopped
        bool KimodoDiscard() noexcept
        {
            const bool bRunning = m_K.m_Job.m_bRunning;
            m_K.m_Job.Cancel();
            m_K.m_bPreview = false; m_K.m_Preview = {}; m_K.m_VideoTex.clear();
            std::error_code Ec;
            if (!m_K.m_Job.m_Bvh.empty()) std::filesystem::remove(m_K.m_Job.m_Bvh, Ec);
            if (!m_K.m_VideoFramesPath.empty()) std::filesystem::remove(m_K.m_VideoFramesPath, Ec);
            if (bRunning) { m_K.m_Status = "cancelled"; m_K.m_bStatusError = false; }
            return bRunning;
        }

        void RenderKimodo() noexcept
        {
            ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
            if (auto* pWhy = KimodoWhyNot()) { ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "To generate: %s.", pWhy); ImGui::PopTextWrapPos(); return; }
            ImGui::TextDisabled("Describe a motion; it previews on this package's skeleton and goes into the assets only when you accept it.");
            ImGui::PopTextWrapPos();

            const bool bBusy = m_K.m_Job.m_bRunning;
            ImGui::BeginDisabled(bBusy);
            if (ImGui::RadioButton("Text", !m_K.m_bVideo)) m_K.m_bVideo = false;
            ImGui::SameLine(); if (ImGui::RadioButton("Video", m_K.m_bVideo)) m_K.m_bVideo = true;
            if (ImGui::IsItemHovered()) xeditor::hint::Text("The motion of the main person in a video file (any format Windows plays), captured on this PC");
            if (m_K.m_bVideo)
            {
                if (ImGui::Button("Browse..."))         // (the system's open dialog: the same as the material graph's file parameters)
                {
                    wchar_t Buffer[MAX_PATH] = { 0 };
                    OPENFILENAMEW Ofn = { 0 };
                    Ofn.lStructSize = sizeof(Ofn);
                    Ofn.lpstrFilter = L"Videos\0*.mp4;*.mov;*.m4v;*.avi;*.wmv;*.mkv\0All files\0*.*\0";
                    Ofn.lpstrFile = Buffer; Ofn.nMaxFile = MAX_PATH;
                    Ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
                    if (GetOpenFileNameW(&Ofn)) std::snprintf(m_K.m_Video, sizeof(m_K.m_Video), "%s", xstrtool::To(std::wstring(Buffer)).c_str());
                }
                ImGui::SameLine(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputTextWithHint("##video", "a video file: D:\\clips\\dance.mp4", m_K.m_Video, sizeof(m_K.m_Video));
                ImGui::SetNextItemWidth(120.0f); ImGui::InputFloat("Start", &m_K.m_VideoStart, 0.5f, 5.0f, "%.1f s");
                ImGui::SameLine(); ImGui::SetNextItemWidth(120.0f); ImGui::SliderFloat("Seconds", &m_K.m_Seconds, 1.0f, 60.0f, "%.1f");
                if (ImGui::Button(m_K.m_bPreview ? "Capture again" : "Capture"))
                    if (auto R = KimodoCapture(m_K.m_Video, std::max(0.0f, m_K.m_VideoStart), m_K.m_Seconds); R != "KimodoCapture: started") { m_K.m_Status = R; m_K.m_bStatusError = true; }
            }
            else
            {
            ImGui::InputTextMultiline("##prompt", m_K.m_Prompt, sizeof(m_K.m_Prompt), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 4));
            if (ImGui::IsItemHovered()) xeditor::hint::Text("What the motion is, in words: \"A person jumps over an obstacle.\"");
            ImGui::SetNextItemWidth(120.0f); ImGui::SliderFloat("Seconds", &m_K.m_Seconds, 1.0f, 20.0f, "%.1f");
            ImGui::SameLine(); ImGui::SetNextItemWidth(90.0f); ImGui::InputInt("Seed", &m_K.m_Seed);
            if (ImGui::TreeNode("Advanced"))      // (UX language 0.5: advanced behind one explicit step; each change is the KimodoSettings command)
            {
                int Steps = m_K.m_Steps; float Cfg[2] = { m_K.m_CfgText, m_K.m_CfgConstraint }; bool NoPost = m_K.m_bNoPost;
                ImGui::SetNextItemWidth(90.0f); if (ImGui::InputInt("Steps", &Steps)) xeditor::Run(m_Undo, std::format("KimodoSettings -Steps {}", std::clamp(Steps, 0, 1000)));
                if (ImGui::IsItemHovered()) xeditor::hint::Text("Denoising steps: more is slower and can be cleaner. 0 = Kimodo's default.");
                ImGui::SetNextItemWidth(160.0f); if (ImGui::InputFloat2("Guidance (text, constraint)", Cfg, "%.2f")) xeditor::Run(m_Undo, std::format("KimodoSettings -Guidance \"{:.2f} {:.2f}\"", std::max(0.0f, Cfg[0]), std::max(0.0f, Cfg[1])));
                if (ImGui::IsItemHovered()) xeditor::hint::Text("How strongly the take follows the prompt and the constraints. 0 0 = Kimodo's default.");
                if (ImGui::Checkbox("No post-processing", &NoPost)) xeditor::Run(m_Undo, std::format("KimodoSettings -NoPost {}", NoPost ? 1 : 0));
                if (ImGui::IsItemHovered()) xeditor::hint::Text("Skip Kimodo's foot clean-up (raw model output).");
                ImGui::TreePop();
            }
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Another seed, another take of the same prompt");
            if (ImGui::Button(m_K.m_bPreview ? "Generate again" : "Generate"))
            {
                if (m_K.m_bPreview && m_K.m_Seed == m_K.m_SeedUsed && m_K.m_PromptUsed == m_K.m_Prompt) ++m_K.m_Seed;       // "again" with nothing changed: the next take
                if (auto R = KimodoGenerate(m_K.m_Prompt, m_K.m_Seconds, m_K.m_Seed); R != "KimodoGenerate: started") { m_K.m_Status = R; m_K.m_bStatusError = true; }
            }
            }
            ImGui::EndDisabled();
            if (bBusy)
            {
                ImGui::SameLine(); ImGui::Text("generating... %.0f s", kimodo::job::Now() - m_K.m_Job.m_StartTime);
                ImGui::SameLine(); if (ImGui::Button("Cancel")) KimodoDiscard();
            }

            if (m_K.m_bPreview)
            {
                ImGui::Separator();
                if (!m_K.m_VideoTex.empty())        // the source video in sync with the preview (its frame at the preview's time)
                {
                    const int i = std::clamp(int(m_K.m_Time * 30.0f), 0, int(m_K.m_VideoTex.size()) - 1);
                    const float w = std::min(ImGui::GetContentRegionAvail().x, 320.0f);
                    ImGui::Image((ImTextureRef)(void*)m_K.m_VideoTex[std::size_t(i)].get(), ImVec2(w, w * m_K.m_VideoH / std::max(1, m_K.m_VideoW)));
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("The video, at the preview's time: compare the captured motion with it");
                }
                ImGui::TextWrapped("Previewing (not in the assets): \"%s\", %.1f s, seed %d", m_K.m_PromptUsed.c_str(), m_K.m_Preview.m_nFrames * m_K.m_Preview.m_FrameTime, m_K.m_SeedUsed);
                if (m_K.m_Baked.empty())
                {
                    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
                    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "On Kimodo's skeleton only: %s", m_K.m_RetargetError.c_str());
                    ImGui::PopTextWrapPos();
                }
                else
                {
                    ImGui::Checkbox("Show Kimodo's skeleton", &m_K.m_bShowSource);
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("Off: the motion on this package's skeleton, moved by the Kimodo Retarget exactly as the compile will move it");
                }
                ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputText("##name", m_K.m_Name, sizeof(m_K.m_Name));
                if (ImGui::IsItemHovered()) xeditor::hint::Text("The clip's file name in %s", xstrtool::To(Desc()->m_Kimodo.m_Folder).c_str());
                if (ImGui::Button("Accept")) { m_K.m_Status = KimodoAccept(m_K.m_Name); }
                if (ImGui::IsItemHovered()) xeditor::hint::Text("Saves it in the Kimodo folder, adds it to this package (Retarget: Kimodo/Retarget) and compiles");
                ImGui::SameLine(); ImGui::BeginDisabled(!SelectedOv());
                if (ImGui::Button("Accept as layer")) { m_K.m_Status = KimodoAcceptLayer(m_K.m_Name); }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text(SelectedOv() ? "A layer of the selected clip at the playhead whose take this is (one undo step)" : "Select a clip first");
                ImGui::SameLine(); if (ImGui::Button("Discard")) { KimodoDiscard(); m_K.m_Status = "discarded"; m_K.m_bStatusError = false; }
            }
            if (!m_K.m_Status.empty())
            {
                ImGui::Separator();
                ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
                if (m_K.m_bStatusError) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", m_K.m_Status.c_str());
                else ImGui::TextDisabled("%s", m_K.m_Status.c_str());
                ImGui::PopTextWrapPos();
            }
        }

        //----------------------------------------------------------------------------------------
        // Playback
        //----------------------------------------------------------------------------------------

        xanim_package::anim_package* Package() noexcept { return m_bShowable && !m_Ref.empty() ? xresource::g_Mgr.getResource(m_Ref) : nullptr; }

        static int FindCompiledClip(const xanim_package::anim_package& Package, const xanim_package_desc::clip& Clip) noexcept
        {
            return Package.findClipIndex(xstrtool::CRC32(Clip.m_Name));
        }

        bool SelectDescriptorClip(int iSource, int iClip) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc || iSource < 0 || iSource >= int(pDesc->m_ImportSources.size())) return false;
            auto& Clips = pDesc->m_ImportSources[iSource].m_Clips;
            if (iClip < 0 || iClip >= int(Clips.size())) return false;

            m_iSelectedSource         = iSource;
            m_iSelectedDescriptorClip = iClip;
            auto* pPackage = Package();
            // A clip marked for delete, or edited since the last compile, has no compiled counterpart to play
            m_SpaceW = -1; m_SpaceFrames.clear();      // (another clip: the motion-space preview is off)
            m_iSelectedClip = (pPackage && !Clips[iClip].m_bDelete) ? FindCompiledClip(*pPackage, Clips[iClip]) : -1;
            m_TimeSeconds   = 0.0f;
            m_LoopsElapsed  = 0;
            m_Timeline      = {};
            return true;
        }

        bool SelectDescriptorClipNamed(std::string_view Name) noexcept     // the first clip of that name in any import source
        {
            auto* pDesc = Desc(); if (!pDesc) return false;
            for (int s = 0; s < int(pDesc->m_ImportSources.size()); ++s)
                for (int c = 0; c < int(pDesc->m_ImportSources[s].m_Clips.size()); ++c)
                    if (pDesc->m_ImportSources[s].m_Clips[c].m_Name == Name) return SelectDescriptorClip(s, c);
            return false;
        }

        const xanim_package::clip* SelectedClip() noexcept
        {
            auto* pPackage = Package();
            if (!pPackage || m_iSelectedClip < 0 || m_iSelectedClip >= int(pPackage->getClips().size())) return nullptr;
            return &pPackage->getClips()[m_iSelectedClip];
        }

        static float ClipLength(const xanim_package::clip& Clip) noexcept
        {
            return (Clip.m_FPS > 0 && Clip.m_nFrames > 0) ? float(Clip.m_nFrames) / float(Clip.m_FPS) : 0.0f;
        }

        // Play from where it is; a clip that played to its end starts again from 0 (the button, the P key and the Play command)
        void StartPlaying() noexcept
        {
            if (auto* pClip = SelectedClip(); pClip && m_TimeSeconds >= ClipLength(*pClip)) { m_TimeSeconds = 0.0f; m_LoopsElapsed = 0; }
            m_bPlaying = true;
        }
        void TogglePlay() noexcept { if (m_bPlaying) m_bPlaying = false; else StartPlaying(); }

        // Once a frame, whichever tab is showing: the time advances while playing
        void Render() noexcept override
        {
            KimodoPoll();
            KimodoLayerPoll();
            AwaitSkeleton();
            if (m_K.m_bPreview && m_K.m_bPlaying)
            {
                const float Len = m_K.m_Preview.m_nFrames * m_K.m_Preview.m_FrameTime;
                m_K.m_Time += ImGui::GetIO().DeltaTime * xgpu::tools::editors::g_PlaybackSpeeds[m_iSpeedIndex];
                if (Len > 0.0f) m_K.m_Time = std::fmod(m_K.m_Time, Len);
            }
            if (m_bPlaying)
                if (auto* pClip = SelectedClip(); pClip && ClipLength(*pClip) > 0.0f)
                    xgpu::tools::editors::AdvancePlayback(m_TimeSeconds, m_LoopsElapsed, m_bPlaying, ClipLength(*pClip), pClip->m_bLoop, ImGui::GetIO().DeltaTime, xgpu::tools::editors::g_PlaybackSpeeds[m_iSpeedIndex]);
            descriptor_editor::Render();
        }

        //----------------------------------------------------------------------------------------
        // The clips table. Every change is a SetProperty command, so it is undoable and the same as a typed one.
        //----------------------------------------------------------------------------------------

        static std::string ClipPath(int iSource, int iClip, const char* pField) noexcept
        {
            return std::format("AnimPackage/ImportSources[G:{}]/Clips[G:{}]/{}", iSource, iClip, pField);
        }

        void SetClipProperty(int iSource, int iClip, const char* pField, const std::string& Value, const std::string& Before) noexcept
        {
            xeditor::Run(m_Undo, std::format("SetProperty -Path {} -Value {} -Before {}", xeditor::Quote(ClipPath(iSource, iClip, pField)), xeditor::Quote(Value), xeditor::Quote(Before)));
        }

        // An integer field: typed straight into the descriptor while it is edited, reported as one command when the edit ends
        void IntField(const char* pId, int& Value, int iSource, int iClip, const char* pField) noexcept
        {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputInt(pId, &Value, 0);
            if (ImGui::IsItemActivated()) m_IntBefore = Value;
            if (ImGui::IsItemDeactivatedAfterEdit() && Value != m_IntBefore) SetClipProperty(iSource, iClip, pField, std::to_string(Value), std::to_string(m_IntBefore));
        }

        // The skeleton of a package that has none yet, from the files dropped on it: the one they were made for, or the one a Retarget of the project takes them to when only that one has a
        // model. One that a model brought along belongs to that model (nothing else may use it): a copy with its settings is made, the model stays as it is. For files no skeleton here fits
        // one is made from them, and the model too when one of them holds it. The drop then waits for its conversion (AwaitSkeleton). Returns what to say when there is none to go on with now
        std::string FindSkeleton(const std::filesystem::path& Project, const std::vector<std::filesystem::path>& Files, const std::vector<add_clips::file_names>& Names, const std::vector<std::filesystem::path>& Paths, bool bWaited, std::uint64_t& Skeleton, std::uint64_t& Skin) noexcept
        {
            using namespace xresource_editor; const auto GuidOf = [](bool bSkin, std::uint64_t Id) { return xresource::full_guid{ { Id }, bSkin ? xresource::type_guid{ xrsc::geom_skin_type_guid_v } : xresource::type_guid{ xrsc::skeleton_type_guid_v } }; };
            const auto Links = [](const xresource::full_guid& G, std::string* pName) { std::optional<std::vector<xresource::full_guid>> L; g_LibMgr.getNodeInfo(G, [&](const library_db::info_node& N) { L = N.m_Info.m_RscLinks; if (pName) *pName = N.m_Info.m_Name; }); return L; };
            const auto Bodies = add_clips::Bodies(Project, [&](bool bSkin, std::uint64_t Id)
            {
                const auto L = Links(GuidOf(bSkin, Id), nullptr); if (!L || (!L->empty() && L->front() == folder::trash_guid_v)) return add_clips::standing::GONE;
                return std::ranges::any_of(*L, [](const auto& G) { return G.m_Type != folder::type_guid_v; }) ? add_clips::standing::OWNED : add_clips::standing::FREE;
            });
            const auto* pBody = add_clips::Theirs(Bodies, Names, Files.front().lexically_normal().parent_path());
            if (pBody && !pBody->m_Skin)
            {
                std::set<std::uint64_t> To; for (const auto& R : add_clips::Retargets(Project)) if (R.m_From == pBody->m_Id) To.insert(R.m_To);
                const add_clips::body* pTo = nullptr; int n = 0; for (const auto& B : Bodies) if (To.contains(B.m_Id) && B.m_Skin && !B.m_bOwned) { pTo = &B; ++n; } if (n == 1) pBody = pTo;
            }
            if (pBody && !pBody->m_bOwned) { Skeleton = pBody->m_Id; Skin = pBody->m_Skin; (void)Links(GuidOf(false, Skeleton), &m_AddOn); return {}; }
            if (bWaited) return "the skeleton made for these files has other bones than they do: choose the package's Skeleton (Description panel)";

            // make one
            xskeleton_desc::descriptor D; xproperty::settings::context C{}; std::string Name; bool bModel = false;
            if (pBody)
            {
                if (auto Err = D.Serialize(true, add_clips::DescriptorOf(Project, L"Skeleton", pBody->m_Id).wstring(), C); Err) return "their skeleton belongs to a model, and its settings could not be read";
                if (pBody->m_Skin) { (void)Links(GuidOf(true, pBody->m_Skin), &Name); D.m_PreviewSkin.m_Instance.m_Value = pBody->m_Skin; } if (Name.empty()) Name = D.SuggestedName();
            }
            else
            {
                const auto i = std::size_t(std::ranges::max_element(Names, {}, [](const auto& N) { return std::pair(N.m_bModel, N.m_Nodes.size()); }) - Names.begin()); bModel = Names[i].m_bModel; if (Names[i].m_Nodes.size() < 2) return "no bones in these files";
                std::error_code Ec; auto Rel = std::filesystem::relative(Files[i], Project, Ec);
                if (Ec || Rel.empty() || *Rel.begin() == L".." || Rel.is_absolute())      // (from outside: that one file comes in first, where the drop puts it)
                {
                    const auto Home = Project / L"Assets" / L"Animations" / Files[i].parent_path().filename(); bool bThere = false; const auto In = external_files::PlaceFor(Files[i], Home, bThere);
                    if (!bThere) { std::filesystem::create_directories(In.parent_path(), Ec); if (!Ec) std::filesystem::copy_file(Files[i], In, Ec); if (Ec) return "could not be copied into the project: " + Ec.message(); }
                    Rel = In.lexically_relative(Project);
                }
                D.SetupNew(); D.m_ImportAsset = Rel.wstring(); Name = xstrtool::To((Files.size() > 1 && std::ranges::count(Names, true, &add_clips::file_names::m_bModel) != 1 ? Files[i].parent_path().filename() : Files[i].stem()).wstring());
            }
            const auto Beside = Links(m_Document.m_Guid, nullptr);
            const auto Make = [&](bool bSkin, std::uint64_t Id, const std::string& As, auto& What)
            {
                const auto G = GuidOf(bSkin, Id); g_LibMgr.NewAsset(m_Document.m_LibraryGuid, G, Beside && !Beside->empty() ? Beside->front() : xresource::full_guid{}, As);
                if (auto Err = What.Serialize(false, add_clips::DescriptorOf(Project, bSkin ? L"GeomSkin" : L"Skeleton", Id).wstring(), C); Err) return false;
                (void)g_LibMgr.MakeDescriptorDirty(m_Document.m_LibraryGuid, G, false); return true;      // (its two files are on the disk: nothing is left to save)
            };
            xresource::instance_guid Bones; Bones.GenerateGUID(); if (bModel) D.m_PreviewSkin.m_Instance.GenerateGUID(); m_AddOn = Name + " Skeleton";
            if (!Make(false, Bones.m_Value, m_AddOn, D)) return "a skeleton for them could not be saved";
            if (bModel)
            {
                xgeom_skin::descriptor Body; Body.SetupNew(); Body.m_ImportAsset = D.m_ImportAsset; Body.m_bImportSkeletonAndAnimation = false; Body.m_SkeletonRef.m_Instance = Bones; Body.m_AllMeshesDetails.m_Name = Name;
                if (!Make(true, D.m_PreviewSkin.m_Instance.m_Value, Name, Body)) return "the model in them could not be saved";
            }
            m_DropWait = { Bones.m_Value, Paths }; return std::format("making {}: {}", m_AddOn, pBody ? "their own belongs to its model" : "no skeleton here has their bones");
        }

        // The skeleton made for a drop is converted: the drop goes on
        void AwaitSkeleton() noexcept
        {
            if (!m_DropWait.m_Skeleton) return; using state = xresource_editor::library_db::info_node::state; bool bDone = false, bBad = false;
            xresource_editor::g_LibMgr.getNodeInfo(xresource::full_guid{ { m_DropWait.m_Skeleton }, xrsc::skeleton_type_guid_v }, [&](const xresource_editor::library_db::info_node& N) { bDone = N.m_bHasResource && N.m_State == state::IDLE; bBad = N.m_State == state::ERRORS || N.m_State == state::BEEN_EDITED_ERRORS; });
            if (bBad) { m_DropWait = {}; m_AddNote = m_AddOn + ", made for these files, could not be converted (Logs panel)"; m_bAddFailed = true; }
            else if (bDone) { const auto W = std::exchange(m_DropWait, {}); (void)AddClips(W.m_Paths, true); }
        }

        // Adds files as sources (AddClips, a drop on the Map). Paths: relative to the project, or absolute; what is outside the project is copied in. The first of the two undo steps
        std::string AddClips(const std::vector<std::filesystem::path>& Paths, bool bWaited = false) noexcept
        {
            auto* pDesc = Desc(); m_bAddFailed = true;
            const auto Say = [&](std::string S) { m_AddNote = std::move(S); return "AddClips: " + m_AddNote; };
            if (!pDesc) return Say("nothing loaded");
            if (m_DropWait.m_Skeleton) return "AddClips: " + m_AddNote;
            const auto Project = ProjectPath(); std::vector<std::filesystem::path> From; for (const auto& P : Paths) From.push_back(P.is_absolute() ? P : Project / P);
            const auto Files = add_clips::Gather(From); if (Files.empty()) return Say("no animation files there (.fbx, .bvh, .glb, .gltf)");
            std::uint64_t Skeleton = pDesc->m_SkeletonRef.m_Instance.m_Value, Skin = 0; std::vector<add_clips::file_names> Read; m_AddOn.clear();
            if (!Skeleton) { for (const auto& F : Files) Read.push_back(add_clips::Read(F)); if (std::ranges::all_of(Read, [](const auto& N) { return N.m_Takes.empty(); })) return Say("no clips in these files"); if (auto Why = FindSkeleton(Project, Files, Read, From, bWaited, Skeleton, Skin); !Skeleton) { auto S = Say(std::move(Why)); m_bAddFailed = !m_DropWait.m_Skeleton; return S; } }
            const auto Ways = add_clips::WaysIn(Project, Skeleton);

            // two Retargets from the same skeleton: the one this package already uses the most is taken, with its way of reading the root
            const auto Uses = [&](std::uint64_t R) { int n = 0; for (const auto& S : pDesc->m_ImportSources) n += S.bAsset() && S.m_Retarget.m_Instance.m_Value == R; return n; };
            const auto RootFrom = [&](std::uint64_t R) { int n = 0; for (const auto& S : pDesc->m_ImportSources) if (S.bAsset() && S.m_Retarget.m_Instance.m_Value == R) n += S.m_RootMotionFrom == xanim_package_desc::root_motion_from::ROOT_BONE ? 1 : -1; return n > 0 ? xanim_package_desc::root_motion_from::ROOT_BONE : xanim_package_desc::root_motion_from::BODY; };
            std::set<std::string> Taken; for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) Taken.insert(C.m_Name);
            // what comes from outside goes beside the set's other files (the folder most of them are in); a folder keeps its name and what is under it
            const auto InProject = [&](const std::filesystem::path& P) { std::error_code Ec; auto R = std::filesystem::relative(P, Project, Ec); if (Ec || R.empty() || *R.begin() == L".." || R.is_absolute()) R.clear(); return R; };      // (empty: it is outside)
            const auto Home = [&] { std::map<std::wstring, int> N; for (const auto& S : pDesc->m_ImportSources) if (S.bAsset()) ++N[std::filesystem::path(S.m_Path).parent_path().wstring()]; const auto Most = std::ranges::max_element(N, {}, [](const auto& E) { return E.second; }); return Project / (Most == N.end() ? std::wstring(L"Assets\\Animations") : Most->first); }();
            const auto FolderFor = [&](const std::filesystem::path& File)
            {
                for (auto P : From) { P = P.lexically_normal(); if (!P.has_filename()) P = P.parent_path(); if (const auto R = File.lexically_normal().lexically_relative(P); !R.empty() && R != L"." && *R.begin() != L"..") return (_wcsicmp(Home.filename().c_str(), P.filename().c_str()) == 0 ? Home : Home / P.filename()) / R.parent_path(); }
                return Home;
            };
            std::set<std::uint64_t> RootWalks; std::vector<xanim_package_desc::import_source> New; std::vector<std::string> Strange, Failed; int Had = 0, nStill = 0, nClips = 0, nCopied = 0;
            for (const auto& File : Files)
            {
                std::error_code Ec; const bool bOutside = InProject(File).empty(); bool bThere = false; const auto In = bOutside ? xresource_editor::external_files::PlaceFor(File, FolderFor(File), bThere) : File;
                const auto Rel = InProject(In).wstring();
                if (std::ranges::any_of(pDesc->m_ImportSources, [&](const auto& S) { return S.bAsset() && _wcsicmp(S.m_Path.c_str(), Rel.c_str()) == 0; })) { ++Had; continue; }
                const auto Names = Read.empty() ? add_clips::Read(File) : std::move(Read[std::size_t(&File - Files.data())]); const add_clips::way_in* pWay = nullptr; float Best = 0; int BestUses = -1;
                if (Names.m_Takes.empty()) { ++nStill; continue; }      // (a model without an animation)
                for (const auto& W : Ways) if (add_clips::Fits(Names, W.m_Bones) > 0.6f)      // (the most alike; of equals the one whose skeleton came from the same folder, then the one used most here)
                {
                    const float f = add_clips::Alike(Names, W.m_Bones); const int n = Uses(W.m_Retarget) + (!W.m_Folder.empty() && W.m_Folder == std::filesystem::path(File).lexically_normal().parent_path() ? 100000 : 0);
                    if (f > Best + 0.005f || (f > Best - 0.005f && n > BestUses)) { Best = std::max(Best, f); BestUses = n; pWay = &W; }
                }
                if (!pWay) { Strange.push_back(xstrtool::To(File.filename().wstring())); continue; }
                if (bOutside && !bThere)
                {
                    std::filesystem::create_directories(In.parent_path(), Ec); if (!Ec) std::filesystem::copy_file(File, In, Ec);
                    if (Ec) { Failed.push_back(std::format("{} ({})", xstrtool::To(File.filename().wstring()), Ec.message())); continue; }
                    ++nCopied;
                }
                auto& S = New.emplace_back(); S.m_Path = Rel; S.m_Kind = pWay->m_Retarget ? xanim_package_desc::import_kind::DIFFERENT_SKELETON_ASSET : xanim_package_desc::import_kind::SAME_SKELETON_ASSET;
                S.m_Retarget.m_Instance.m_Value = pWay->m_Retarget; S.m_RootMotionFrom = RootFrom(pWay->m_Retarget); if (Names.m_bRootWalks) RootWalks.insert(pWay->m_Retarget);
                const auto Stem = xstrtool::To(In.stem().wstring());
                for (const auto& T : Names.m_Takes)
                {
                    auto& C = S.m_Clips.emplace_back(); C.m_OriginalName = T; C.m_RootMotion = xanim_package::root_motion_mode::XZ_ONLY;
                    const std::string Base = Names.m_Takes.size() == 1 || T.empty() ? Stem : T; C.m_Name = Base; for (int i = 2; !Taken.insert(C.m_Name).second; ++i) C.m_Name = std::format("{}_{}", Base, i);      // (one take in the file: the file's name says what it is)
                }
                nClips += int(S.m_Clips.size());
            }
            for (auto& S : New) if (RootWalks.contains(S.m_Retarget.m_Instance.m_Value) && !Uses(S.m_Retarget.m_Instance.m_Value)) S.m_RootMotionFrom = xanim_package_desc::root_motion_from::ROOT_BONE;      // (their maker says where the character goes: one of them tells for the set, a turn on the spot does not go anywhere)
            std::string Left; if (Had) Left += std::format("; {} already here", Had); if (nStill) Left += std::format("; {} without a clip in {}", nStill, nStill > 1 ? "them" : "it"); if (!Strange.empty()) Left += std::format("; {} for a body this project has no Retarget from: {}{}", Strange.size(), Strange.front(), Strange.size() > 1 ? "..." : "");
            if (!Failed.empty()) Left += std::format("; {} could not be copied: {}{}", Failed.size(), Failed.front(), Failed.size() > 1 ? "..." : ""); if (nCopied) Left += std::format("; copied into {}", xstrtool::To(InProject(Home).wstring()));
            if (New.empty()) return Say("nothing new" + Left);
            std::vector<std::wstring> Added; for (const auto& S : New) Added.push_back(S.m_Path); const auto nFiles = New.size();
            if (const auto E = DirectOneStep(std::format("Add {} clip file(s)", nFiles), [&](desc& D) -> std::string
            {
                if (D.m_SkeletonRef.empty()) { D.m_SkeletonRef.m_Instance.m_Value = Skeleton; if (D.m_PreviewSkin.empty()) D.m_PreviewSkin.m_Instance.m_Value = Skin; }
                for (auto& S : New) D.m_ImportSources.push_back(std::move(S)); return {};
            }); !E.empty()) return Say(E);
            m_NewSources = std::move(Added); m_bAddFailed = false;
            (void)m_Undo.Query("Save"); (void)m_Undo.Query("Compile");
            auto Told = Say(std::format("{} clips from {} files{}: reading their motion{}", nClips, nFiles, m_AddOn.empty() ? "" : " on " + m_AddOn, Left)); m_bAddFailed = false; return Told;
        }

        // The second step: the first compile is in, so each new clip's motion says what it is
        // The same for the clips the package has (the Map's wand): one made by hand, or by a model that brought its clips along, where nobody has said what they are
        std::string ReadClips() noexcept
        {
            auto* pDesc = Desc(); if (!pDesc || !Package()) return "ReadClips: nothing is converted yet"; if (!m_NewSources.empty()) return "ReadClips: " + m_AddNote;
            for (const auto& S : pDesc->m_ImportSources) if (S.bAsset()) m_NewSources.push_back(S.m_Path); if (m_NewSources.empty()) return "ReadClips: no clips from files";
            m_AddOn.clear(); m_bAddFailed = false; SettleNewClips(true); return "ReadClips: " + m_AddNote;
        }
        void SettleNewClips(bool bAgain = false) noexcept
        {
            if (m_NewSources.empty()) return; const auto Sources = std::move(m_NewSources); m_NewSources.clear();
            auto* pPackage = Package(); auto* pSkeleton = pPackage ? xresource::g_Mgr.getResource(m_SkeletonRef) : nullptr; if (!pSkeleton) return;
            if (const auto* pDesc = Desc(); !pDesc || std::ranges::none_of(pDesc->m_ImportSources, [&](const auto& S) { return S.bAsset() && std::ranges::find(Sources, S.m_Path) != Sources.end(); })) { m_AddNote.clear(); return; }      // (taken out again meanwhile)
            const auto SD = xanimation::MakeSkeleton(*pSkeleton); if (!SD.m_Warp.valid()) { m_AddNote = "added; this skeleton's legs were not found, so what each clip is has to be set by hand"; m_bAddFailed = true; return; }
            xanimation::details::rigid_worlds W; xanimation::details::Worlds(SD.view(), SD.m_Rest, W); const float Stand = W.m_P[std::size_t(SD.m_Warp.m_Hips)].m_Y;
            const auto Limbs = xanimation::FindClimbLimbs(SD, pSkeleton->getRoles()); using request = xanimation::clip_request;
            int nLoops = 0, nMoves = 0, nActions = 0, nLegs = 0, nWild = 0, nJumps = 0, nClimbs = 0, nAims = 0, nWaits = 0;
            const auto E = DirectOneStep(bAgain ? "What the clips are" : "What the new clips are", [&](desc& D) -> std::string
            {
                struct row { xanim_package_desc::clip* m_pC; xanimation::clip_guess m_G; int m_i; request m_Is = request::NONE; bool m_bPose = false, m_bWaits = false; }; std::vector<row> Rows, Still;
                for (auto& S : D.m_ImportSources) if (S.bAsset() && std::ranges::find(Sources, S.m_Path) != Sources.end())
                    for (auto& C : S.m_Clips) if (const int i = C.m_bDelete ? -1 : FindCompiledClip(*pPackage, C); i >= 0)
                    {
                        if (bAgain)
                        {
                            if (std::ranges::any_of(C.m_Events, [](const auto& Ev) { return Ev.m_Name == "Strike" || Ev.m_Name == "React"; })) continue;      // (the fight's: its markers are more than where they are on the Map)
                            std::erase_if(C.m_Events, [](const auto& Ev) { return Ev.m_Name == "NoMatch" || Ev.m_Name == "OpenEnd" || Ev.m_Name == "Air" || Ev.m_Name == "Traverse" || Ev.m_Name == "Aim"; }); C.m_RootMotion = xanim_package::root_motion_mode::XZ_ONLY;
                        }
                        auto M = xanimation::PackageClip(SD, *pPackage, i); auto G = xanimation::GuessPackageClip(SD, M, Stand); if (xanimation::NameSaysAction(C.m_Name)) { G.m_bAction = true; G.m_bEndsMoving = false; }
                        const bool bPose = M.m_Length <= 0.15f || (S.m_Clips.size() > 1 && G.m_Far < 1e-4f * Stand && G.m_Travel < 1e-4f * Stand); if (bPose || (G.m_Far < 0.005f * Stand && G.m_Travel < 0.005f * Stand)) { Still.push_back({ &C, G, i, request::NONE, bPose }); continue; }
                        const auto R = xanimation::ReadPackageRequest(SD, Limbs, *pPackage, i, Stand); const auto Is = xanimation::RequestOf(R, C.m_Name);
                        if (Is != request::NONE) { G.m_bAction = true; G.m_bEndsMoving = false; G.m_bLoop = Is == request::JUMP && xanimation::FallGoesRound(SD, *pPackage, i, R, Stand); }
                        Rows.push_back({ &C, G, i, Is });
                    }
                {   // the ones that do not move: a set of poses to aim with, or a bind pose among a file's takes, no motion (left out, its box brings it back)
                    std::vector<int> Ids; for (const auto& R : Still) Ids.push_back(R.m_i); const auto Aims = xanimation::FindPackageAim(SD, Limbs, *pPackage, Ids, Stand);
                    for (std::size_t k = 0; k < Still.size(); ++k) { auto& R = Still[k]; if (Aims[k]) { R.m_Is = request::AIM; R.m_G.m_bAction = true; R.m_G.m_bLoop = R.m_G.m_bEndsMoving = false; } else if (R.m_bPose) { R.m_pC->m_bDelete = true; continue; } Rows.push_back(R); }
                }
                // of the clips that stand the same way the calmest is how he stands; the others are what he does now and then meanwhile. They go round too (each comes back to how it began), one after another without an end if left as loops
                {
                    struct stand { int m_i; float m_Far; row* m_pRow; }; std::vector<stand> Stands; const auto Calm = [&](const xanimation::clip_guess& G) { return G.m_bLoop && G.m_Travel < 0.05f * Stand && std::max(G.m_In, G.m_Out) < 0.05f * Stand && std::fabs(G.m_Turn) < 0.2f; };
                    for (auto& R : Rows) if (R.m_Is == request::NONE && Calm(R.m_G)) Stands.push_back({ R.m_i, R.m_G.m_Far, &R });
                    if (!Stands.empty()) for (const auto& S : D.m_ImportSources) for (const auto& C : S.m_Clips) if (const int i = C.m_bDelete || !C.m_bLoop ? -1 : FindCompiledClip(*pPackage, C); i >= 0 && std::ranges::none_of(Rows, [&](const row& R) { return R.m_i == i; }))      // (the ones the set had stay as they are)
                        if (const auto G = xanimation::GuessPackageClip(SD, xanimation::PackageClip(SD, *pPackage, i), Stand); Calm(G)) Stands.push_back({ i, -1.0f, nullptr });
                    std::ranges::stable_sort(Stands, {}, &stand::m_Far); std::vector<int> Ways; const auto Known = [&](int i) { return std::ranges::any_of(Ways, [&](int w) { return xanimation::StandGap(SD, *pPackage, w, i) < 0.1f * Stand; }); };
                    for (const auto& S : Stands) if (!S.m_pRow || !Known(S.m_i)) Ways.push_back(S.m_i); else { S.m_pRow->m_G.m_bLoop = false; S.m_pRow->m_bWaits = true; }
                    for (auto& R : Rows) if (R.m_Is == request::NONE && R.m_G.m_bAction && R.m_G.m_Travel < 0.05f * Stand && std::fabs(R.m_G.m_Turn) < 0.2f && xanimation::isWaiting(R.m_pC->m_Name) && Known(R.m_i)) { R.m_G.m_bAction = false; R.m_bWaits = true; }
                }
                for (const auto& R : Rows) if (!R.m_G.m_bAction) { ++nLegs; nWild += R.m_G.m_Lift > 1.1f * Stand; }      // (a foot over the hips in most of the walking: a wrong skeleton match)
                for (const auto& R : Rows)
                {
                    const auto& G = R.m_G; std::printf("[ClipGuess] %s: %s | ends %.3f apart, a frame %.3f, far %.2f | speed in %.2f out %.2f, %.2f to %.2f | hips %.2f to %.2f of %.2f | turns %.0f, goes %.2f | feet up to %.2f\n", R.m_pC->m_Name.c_str()
                        , R.m_Is == request::JUMP ? "jump" : R.m_Is == request::CLIMB ? "climb" : R.m_Is == request::AIM ? "aims" : R.m_bWaits ? "now and then while standing" : G.m_bLoop ? "loop" : G.m_bAction ? "action" : G.m_bEndsMoving ? "start, stop or change" : "turn", G.m_EndGap, G.m_Step, G.m_Far, G.m_In, G.m_Out, G.m_Slow, G.m_Fast, G.m_Low, G.m_High, Stand, G.m_Turn * 57.29578f, G.m_Travel, G.m_Lift);
                }
                for (auto& R : Rows)
                {
                    auto& C = *R.m_pC; C.m_bLoop = R.m_G.m_bLoop; nLoops += R.m_G.m_bLoop && !R.m_G.m_bAction; nJumps += R.m_Is == request::JUMP; nClimbs += R.m_Is == request::CLIMB; nAims += R.m_Is == request::AIM; nActions += R.m_G.m_bAction && R.m_Is == request::NONE; nWaits += R.m_bWaits; nMoves += !R.m_G.m_bLoop && !R.m_G.m_bAction && !R.m_bWaits;
                    if (R.m_Is == request::JUMP || R.m_Is == request::CLIMB) C.m_RootMotion = xanim_package::root_motion_mode::XYZ;      // (how high it goes is what the game reads of it)
                    if (const char* pMark = R.m_Is != request::NONE ? RequestName(R.m_Is) : R.m_G.m_bAction ? "NoMatch" : R.m_G.m_bEndsMoving ? "OpenEnd" : nullptr; pMark && std::ranges::none_of(C.m_Events, [&](const auto& Ev) { return Ev.m_Name == pMark; }))
                        AddMark(C, pMark);
                }
                // a set made with both sides: its clips are not mirrored as well (they would stand twice on every place)
                std::vector<xanimation::matching_clip> Cs; for (const auto& R : Rows) { auto M = xanimation::PackageClip(SD, *pPackage, R.m_i, { R.m_G.m_bLoop, R.m_G.m_bEndsMoving, R.m_G.m_bAction }); Cs.push_back(std::move(M)); }
                const auto Map = xanimation::MapPackage(SD, Cs); int nSided = 0, nPaired = 0;
                for (const auto& A : Map.m_Spots) if (const float a = xanimation::clip_map::Way(A); A.m_Kind != xanimation::clip_kind::ACTION && A.m_Kind != xanimation::clip_kind::STAND && std::fabs(a) > 0.4f && std::fabs(a) < 2.7f)
                {
                    ++nSided; nPaired += std::ranges::any_of(Map.m_Spots, [&](const auto& B) { return B.m_Kind == A.m_Kind && B.m_Gait == A.m_Gait && std::fabs(xanimation::WrapAngle(xanimation::clip_map::Way(B) + a)) < 0.3f; });
                }
                // (not the climbs and vaults: those are taken by the foot he comes with, and a set with both sides of its walk can have a vault off one foot only)
                if (nSided && nPaired * 4 >= nSided * 3) for (auto& R : Rows) if (R.m_Is != request::CLIMB) R.m_pC->m_bMirrorable = false;
                return {};
            });
            if (nLegs > 2 && nWild * 2 > nLegs) { m_AddNote = "added, but the legs go where legs do not: the Retarget chosen for these files (Description, ImportSources) is made for another body"; m_bAddFailed = true; return; }
            if (!E.empty() && E != "no change") { m_AddNote = "added, but what each clip is could not be set: " + E; m_bAddFailed = true; return; }
            m_AddNote = bAgain ? "read: " : m_AddOn.empty() ? "added: " : "added on " + m_AddOn + ": "; const auto Told = [&](int n, const char* pOne, const char* pMany) { if (n) m_AddNote += std::format("{}{} {}", m_AddNote.ends_with(": ") ? "" : ", ", n, n == 1 ? pOne : pMany); };
            Told(nLoops, "loop", "loops"); Told(nWaits, "idle variation", "idle variations"); Told(nMoves, "start, stop or turn", "starts, stops and turns"); Told(nJumps, "jump, fall or landing", "jumps, falls and landings"); Told(nClimbs, "climb", "climbs"); Told(nAims, "aiming pose", "aiming poses"); Told(nActions, "action", "actions");
            if (E.empty()) { (void)m_Undo.Query("Save"); (void)m_Undo.Query("Compile"); }
        }

        // The Map panel: the package's clips by the way they go and how fast (xanim_package_clip_map.h). A click plays a clip, as SelectClip and Play do
        // What the descriptor says each clip is now, by compiled index; and a number that changes when any of it does
        static xanimation::clip_use DescUse(const xanim_package_desc::clip& C)
        {
            const auto Has = [&](std::initializer_list<const char*> Names) { return std::ranges::any_of(C.m_Events, [&](const auto& E) { return std::ranges::any_of(Names, [&](const char* p) { return E.m_Name == p; }); }); };
            using request = xanimation::clip_request; const bool bFight = Has({ "Strike", "React" });
            return { C.m_bLoop, Has({ "OpenEnd" }), bFight || Has({ "NoMatch", "Traverse", "Aim", "Air" }), bFight ? request::NONE : Has({ "Traverse" }) ? request::CLIMB : Has({ "Aim" }) ? request::AIM : Has({ "Air" }) ? request::JUMP : request::NONE };
        }
        static const char* RequestName(xanimation::clip_request R) noexcept { return R == xanimation::clip_request::JUMP ? "Air" : R == xanimation::clip_request::CLIMB ? "Traverse" : "Aim"; }      // (its marker)
        std::uint64_t UseStamp() noexcept
        {
            std::uint64_t H = 1469598103934665603ull; if (auto* pDesc = Desc()) for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) { const auto U = DescUse(C); H = (H ^ (1u + U.m_bLoop + 2u * U.m_bOpenEnd + 4u * U.m_bAction + 8u * C.m_bDelete + 16u * unsigned(U.m_Request) + 64u * unsigned(C.m_RootMotion) + 256u * C.m_Name.size())) * 1099511628211ull; }
            return H;
        }
        std::string ClipUse(const std::string& Clip, const std::string& As)
        {
            using kind = xanimation::clip_kind; const auto It = std::ranges::find_if(clip_map_view::s_Kinds, [&](kind K) { return As == clip_map_view::Name(K); }); if (It == clip_map_view::s_Kinds.end()) return "ClipUse: what is \"" + As + "\"? One of Loops, Starts, Stops, Pivots, Turns, \"Speed changes\", Stands, Jumps, Climbs, Aiming, Actions";
            const kind K = *It; const auto E = DirectOneStep(std::format("{} is one of the {}", Clip, As), [&](desc& D) -> std::string
            {
                for (auto& S : D.m_ImportSources) for (auto& C : S.m_Clips) if (!C.m_bDelete && C.m_Name == Clip)
                {
                    for (const auto& Ev : C.m_Events) if (K != kind::ACTION && (Ev.m_Name == "Strike" || Ev.m_Name == "React")) return std::format("{} has a \"{}\" marker: the fight asks for it while it has it", Clip, Ev.m_Name);
                    const bool bLoop = K == kind::MOVE || K == kind::STAND; const bool bHigh = K == kind::JUMP || K == kind::CLIMB; const char* pMark = K == kind::JUMP ? "Air" : K == kind::CLIMB ? "Traverse" : K == kind::AIM ? "Aim" : K == kind::ACTION ? "NoMatch" : K == kind::START || K == kind::STOP || K == kind::CHANGE ? "OpenEnd" : nullptr;
                    if (K != kind::ACTION && K != kind::JUMP) C.m_bLoop = bLoop;      // (an action may go round too: a fall, a carry)
                    // (its height is the game's to read in a jump and a climb only: with it anything that falls is taken for a jump)
                    if (bHigh) C.m_RootMotion = xanim_package::root_motion_mode::XYZ; else if (C.m_RootMotion == xanim_package::root_motion_mode::XYZ && UseNow(C).m_Request != xanimation::clip_request::NONE) C.m_RootMotion = xanim_package::root_motion_mode::XZ_ONLY;
                    std::erase_if(C.m_Events, [&](const auto& Ev) { return (Ev.m_Name == "NoMatch" || Ev.m_Name == "OpenEnd" || Ev.m_Name == "Air" || Ev.m_Name == "Traverse" || Ev.m_Name == "Aim") && (!pMark || Ev.m_Name != pMark); });
                    if (pMark && std::ranges::none_of(C.m_Events, [&](const auto& Ev) { return Ev.m_Name == pMark; })) AddMark(C, pMark);
                    return {};
                }
                return "no clip named \"" + Clip + "\"";
            });
            if (!E.empty() && E != "no change") { m_AddNote = E; m_bAddFailed = true; return "ClipUse: " + E; }
            m_AddNote.clear(); m_bAddFailed = false; (void)SelectDescriptorClipNamed(Clip); m_ClipMap.Clear();
            // the motion has the last word on which of them it is: said when it is another
            if (BuildClipMap()) if (const auto N = std::ranges::find(m_ClipMap.m_Names, Clip); N != m_ClipMap.m_Names.end())
                if (const kind Is = m_ClipMap.m_Map.m_Spots[std::size_t(N - m_ClipMap.m_Names.begin())].m_Kind; Is != K) m_AddNote = std::format("{} moves as one of the {}: it is shown there", Clip, clip_map_view::Name(Is));
            return std::format("ClipUse: {} -> {}{}{}", Clip, As, m_AddNote.empty() ? "" : "; ", m_AddNote);
        }
        static void AddMark(xanim_package_desc::clip& C, const char* pMark) { int Id = 0; for (const auto& O : C.m_Events) Id = std::max(Id, int(O.m_Id)); auto& Ev = C.m_Events.emplace_back(); Ev.m_Id = decltype(Ev.m_Id)(Id + 1); Ev.m_Name = pMark; }

        // The same, with what the compiled clip's motion adds: one that falls with its height in its root is a jump, marked or not (as the game has it)
        xanimation::clip_use UseNow(const xanim_package_desc::clip& C) noexcept
        {
            auto U = DescUse(C); if (U.m_Request != xanimation::clip_request::NONE || C.m_RootMotion != xanim_package::root_motion_mode::XYZ) return U;
            auto* pPackage = Package(); const int i = pPackage && !C.m_bDelete ? FindCompiledClip(*pPackage, C) : -1; if (i < 0 || !xanimation::Flies(*pPackage, i) || std::ranges::any_of(C.m_Events, [](const auto& Ev) { return Ev.m_Name == "Strike" || Ev.m_Name == "React"; })) return U;
            U.m_bAction = true; U.m_Request = xanimation::clip_request::JUMP; return U;
        }
        std::uint64_t m_UseStamp = 0;
        bool BuildClipMap() noexcept
        {
            auto* pPackage = Package(); const auto Stamp = UseStamp(); if (pPackage && m_UseStamp == Stamp && m_ClipMap.Built(*pPackage)) return true;
            m_UseStamp = Stamp; m_ClipMap.Clear(); auto* pSkeleton = pPackage ? xresource::g_Mgr.getResource(m_SkeletonRef) : nullptr; auto* pDesc = Desc(); if (!pSkeleton || !pDesc) return false;
            std::vector<std::string> Names(pPackage->m_nClips); std::vector<xanimation::clip_use> Uses; for (int i = 0; i < int(pPackage->m_nClips); ++i) Uses.push_back(xanimation::UseOf(*pPackage, i));
            for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) if (const int i = C.m_bDelete ? -1 : FindCompiledClip(*pPackage, C); i >= 0 && i < int(Names.size())) { Names[std::size_t(i)] = C.m_Name; Uses[std::size_t(i)] = UseNow(C); }
            if (static bool s_bTell = std::getenv("XLION_CLIP_GUESS") != nullptr; s_bTell)      // (what the motion says, beside what each clip is marked as)
            {
                const auto SD = xanimation::MakeSkeleton(*pSkeleton); const auto Limbs = xanimation::FindClimbLimbs(SD, pSkeleton->getRoles()); xanimation::details::rigid_worlds W; xanimation::details::Worlds(SD.view(), SD.m_Rest, W); const float Stand = SD.m_Warp.valid() ? W.m_P[std::size_t(SD.m_Warp.m_Hips)].m_Y : 0.0f;
                std::vector<int> Still; std::vector<xanimation::request_read> Rs; for (int i = 0; i < int(pPackage->m_nClips); ++i) { const auto& C = pPackage->getClips()[std::size_t(i)]; Rs.push_back(xanimation::ReadPackageRequest(SD, Limbs, *pPackage, i, Stand)); if (float(C.m_nFrames) <= 0.15f * float(C.m_FPS)) Still.push_back(i); }
                const auto Aims = xanimation::FindPackageAim(SD, Limbs, *pPackage, Still, Stand); constexpr const char* p[]{ "none", "jump", "climb", "aim" };
                for (int i = 0; i < int(Rs.size()); ++i)
                {
                    const auto& R = Rs[std::size_t(i)]; auto Is = xanimation::RequestOf(R, Names[std::size_t(i)]); if (const auto It = std::ranges::find(Still, i); It != Still.end() && Aims[std::size_t(It - Still.begin())]) Is = xanimation::clip_request::AIM;
                    std::printf("[ClipRequest] %s: motion %s, marked %s%s | falls %.2f, rises %.2f, ends %.2f up, feet %.2f up, tuck %.2f, over %.2f, hand %.2f%s%s\n", Names[std::size_t(i)].c_str(), p[int(Is)], p[int(Uses[std::size_t(i)].m_Request)], Is != Uses[std::size_t(i)].m_Request ? " DIFFERENT" : "", R.m_Fall, R.m_Up, R.m_Rise, R.m_High, R.m_Tuck, R.m_Over, R.m_Lean, R.m_bEndsUp ? ", ends off the floor" : "", xanimation::FallGoesRound(SD, *pPackage, i, R, Stand) ? ", goes round" : "");
                }
                std::fflush(stdout); s_bTell = false;
            }
            m_ClipMap.Build(*pPackage, *pSkeleton, std::move(Names), Uses);
            m_ClipMap.m_bUnread = m_NewSources.empty(); for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) if (!C.m_bDelete) { const auto U = DescUse(C); m_ClipMap.m_bUnread &= !U.m_bLoop && !U.m_bOpenEnd && !U.m_bAction; }
            return m_ClipMap.Built();
        }
        void RenderClipMap() noexcept
        {
            const ImVec2 P0 = ImGui::GetCursorScreenPos(), Room = ImGui::GetContentRegionAvail();
            if (!m_AddNote.empty())
            {
                if ((!m_NewSources.empty() || m_DropWait.m_Skeleton) && !m_bAddFailed) { ImGui::TextUnformatted(m_AddNote.c_str()); ImGui::ProgressBar(-1.0f * float(ImGui::GetTime()), { -FLT_MIN, 4 }, ""); }
                else { ImGui::PushTextWrapPos(0); if (m_bAddFailed) ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.2f, 1), "%s", m_AddNote.c_str()); else ImGui::TextDisabled("%s", m_AddNote.c_str()); ImGui::PopTextWrapPos(); if (ImGui::IsItemClicked()) m_AddNote.clear(); }
            }
            RenderClipMapBody();
            // files and folders dropped from the Assets tab, or from outside the editor
            if (ImGui::BeginDragDropTargetCustom(ImRect(P0, { P0.x + Room.x, P0.y + Room.y }), ImGui::GetID("##drop")))
            {
                if (const auto* pP = ImGui::AcceptDragDropPayload("XRESOURCE_EDITOR_ASSET_FILE_DRAG"))
                {
                    const auto& Drag = *static_cast<const xresource_editor::asset_file_drag_payload*>(pP->Data);
                    std::wstring From; if (Drag.m_bWholeSelection) for (const auto& P : xresource_editor::g_AssetFileDragSelection) From += (From.empty() ? L"Assets\\" : L"|Assets\\") + P; else From = L"Assets\\" + std::wstring(Drag.m_SourcePath);
                    (void)m_Undo.Query(std::format("AddClips -From {}", xeditor::Quote(xstrtool::To(From))));
                }
                // the same from Explorer, when there is something to use among them
                const auto isUsable = [](const std::wstring& F) { std::error_code Ec; return add_clips::isAnimationFile(F) || std::filesystem::is_directory(F, Ec); };
                if (const auto* pHeld = xresource_editor::external_files::Held(); pHeld && std::ranges::any_of(*pHeld, isUsable))
                    if (const auto* pFiles = xresource_editor::external_files::AcceptDrop())
                    {
                        std::wstring From; for (const auto& F : *pFiles) if (isUsable(F)) From += (From.empty() ? L"" : L"|") + F;
                        (void)m_Undo.Query(std::format("AddClips -From {}", xeditor::Quote(xstrtool::To(From))));
                    }
                ImGui::EndDragDropTarget();
            }
        }
        void RenderClipMapBody() noexcept
        {
            if (!BuildClipMap())      // (nothing yet: where to drop)
            {
                const ImVec2 A = ImGui::GetCursorScreenPos(), R = ImGui::GetContentRegionAvail(), O{ A.x + 0.5f * R.x, A.y + 0.45f * R.y }; const float Rad = std::max(20.0f, 0.3f * std::min(R.x, R.y)); auto* pD = ImGui::GetWindowDrawList(); const ImU32 C = ImGui::GetColorU32(ImGuiCol_Text, 0.35f);
                clip_map_view::Dashed(pD, O, Rad, C, 2); clip_map_view::Arrow(pD, { O.x, O.y - Rad * 0.55f }, { O.x, O.y + Rad * 0.5f }, C, 4, 16);
                const char* p = "Drop a folder of clips here"; const auto T = ImGui::CalcTextSize(p); pD->AddText({ O.x - 0.5f * T.x, O.y + Rad + 8 }, C, p);
                return;
            }
            if (const int c = m_ClipMap.Draw(*Package(), m_iSelectedClip, m_TimeSeconds, xanimation::g_LiveClips.Of(m_Document.m_Guid.m_Instance.m_Value)); c >= 0 && SelectDescriptorClipNamed(m_ClipMap.m_Names[std::size_t(c)])) { m_ClipMap.m_iShown = m_iSelectedClip; StartPlaying(); }
            if (std::exchange(m_ClipMap.m_bRead, false)) (void)m_Undo.Query("ReadClips");
            if (const int c = std::exchange(m_ClipMap.m_iMoved, -1); c >= 0 && c < int(m_ClipMap.m_Names.size())) (void)m_Undo.Query(std::format("ClipUse -Clip {} -As {}", xeditor::Quote(m_ClipMap.m_Names[std::size_t(c)]), xeditor::Quote(clip_map_view::Name(m_ClipMap.m_MovedTo))));      // (dropped on a picture)
        }

        void RenderClips() noexcept
        {
            if (!m_ErrorMessage.empty())
            {
                ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", m_ErrorMessage.c_str());
                ImGui::PopTextWrapPos();
                ImGui::Separator();
            }
            auto* pDesc = Desc();
            if (!pDesc) return;

            auto& Sources = pDesc->m_ImportSources;
            int Total = 0;
            for (auto& S : Sources) Total += static_cast<int>(S.m_Clips.size());
            ImGui::Text("%d clip(s) - click a name to preview, double-click to rename", Total);
            ImGui::Separator();

            constexpr ImGuiTableFlags TableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit;
            if (ImGui::BeginTable("###ClipsTable", 8, TableFlags))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Name",   ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Delete", ImGuiTableColumnFlags_WidthFixed, 32.0f);
                ImGui::TableSetupColumn("Loop",   ImGuiTableColumnFlags_WidthFixed, 34.0f);
                ImGui::TableSetupColumn("DS",     ImGuiTableColumnFlags_WidthFixed, 42.0f);
                ImGui::TableSetupColumn("In",     ImGuiTableColumnFlags_WidthFixed, 42.0f);
                ImGui::TableSetupColumn("Out",    ImGuiTableColumnFlags_WidthFixed, 42.0f);
                ImGui::TableSetupColumn("RM",     ImGuiTableColumnFlags_WidthFixed, 60.0f);
                ImGui::TableSetupColumn("###spacer", ImGuiTableColumnFlags_WidthFixed, 1.0f);

                ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
                auto Header = [](int Column, const char* pLabel, const char* pTip)
                {
                    ImGui::TableSetColumnIndex(Column);
                    ImGui::TableHeader(pLabel);
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", pTip);
                };
                Header(0, "Name",       "Compiled clip name - hover a row's name for its original import stats and source file");
                Header(1, g_DeleteIcon, "Delete Clip - excluded from the compiled output entirely (still listed here, so it can be re-enabled)");
                Header(2, "Loop",       "Loop - the clip repeats when it reaches its end; its frames are not changed");
                Header(3, "DS",         "Down Sample - 0 = keep the imported 60fps rate; lower it (e.g. 30) only to trade quality for memory");
                Header(4, "In",         "Trim In - first frame to keep (post-resample), -1 = from the start");
                Header(5, "Out",        "Trim Out - last frame to keep (post-resample), -1 = to the end");
                Header(6, "RM",         "Root Motion - extract the root bone's translation into a separate channel instead of animating in place");

                for (int iSource = 0; iSource < static_cast<int>(Sources.size()); ++iSource)
                {
                    auto& Source = Sources[iSource];
                    ImGui::PushID(iSource);
                    for (int i = 0; i < static_cast<int>(Source.m_Clips.size()); ++i)
                    {
                        auto& Clip = Source.m_Clips[i];
                        ImGui::PushID(i);
                        ImGui::TableNextRow();

                        ImGui::TableSetColumnIndex(0);
                        const bool bSelected = m_iSelectedSource == iSource && m_iSelectedDescriptorClip == i;
                        if (m_iRenameSource == iSource && m_iRenameClip == i)
                        {
                            static char Buffer[128];     // one row renames at a time
                            if (m_bRenameStarted)
                            {
                                std::snprintf(Buffer, sizeof(Buffer), "%s", m_RenameBuffer.c_str());
                                ImGui::SetKeyboardFocusHere();
                                m_bRenameStarted = false;
                            }
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            const bool bEnter = ImGui::InputText("##name", Buffer, sizeof(Buffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                            if (bEnter || ImGui::IsItemDeactivatedAfterEdit())
                            {
                                const std::string NewName = Buffer, OldName = Clip.m_Name;
                                m_iRenameSource = m_iRenameClip = -1;
                                if (NewName != OldName) SetClipProperty(iSource, i, "Name", NewName, OldName);
                            }
                            else if (ImGui::IsItemDeactivated()) m_iRenameSource = m_iRenameClip = -1;     // Escape: nothing changed
                        }
                        else
                        {
                            if (ImGui::Selectable(Clip.m_Name.c_str(), bSelected)) SelectDescriptorClip(iSource, i);
                            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                            {
                                m_iRenameSource = iSource; m_iRenameClip = i; m_bRenameStarted = true; m_RenameBuffer = Clip.m_Name;
                            }
                            if (ImGui::IsItemHovered())
                            {
                                const auto FileName = std::filesystem::path(Source.m_Path).filename().string();
                                const int iDetailsSource = m_Details.findSource(Source.m_Path);
                                const int iDetailsClip   = iDetailsSource == -1 ? -1 : m_Details.m_Sources[iDetailsSource].findClip(Clip.m_OriginalName);
                                if (iDetailsClip != -1)
                                {
                                    auto& D = m_Details.m_Sources[iDetailsSource].m_ClipList[iDetailsClip];
                                    xeditor::hint::Text("Imported as \"%s\"\nSource: %s\n%d fps, %d frames, %.2fs\n(double-click to rename)", Clip.m_OriginalName.c_str(), FileName.empty() ? "(no path set)" : FileName.c_str(), D.m_OriginalFPS, D.m_OriginalFrameCount, D.m_DurationSeconds);
                                }
                                else
                                    xeditor::hint::Text("Imported as \"%s\"\nSource: %s (not in the last import)\n(double-click to rename)", Clip.m_OriginalName.c_str(), FileName.empty() ? "(no path set)" : FileName.c_str());
                            }
                        }

                        ImGui::TableSetColumnIndex(1);
                        { bool V = Clip.m_bDelete; if (ImGui::Checkbox("##delete", &V)) SetClipProperty(iSource, i, "Delete", V ? "true" : "false", Clip.m_bDelete ? "true" : "false"); }
                        ImGui::TableSetColumnIndex(2);
                        { bool V = Clip.m_bLoop;   if (ImGui::Checkbox("##loop",   &V)) SetClipProperty(iSource, i, "Loop",   V ? "true" : "false", Clip.m_bLoop   ? "true" : "false"); }
                        ImGui::TableSetColumnIndex(3); IntField("##downsamplefps", Clip.m_DownsampleFPS,  iSource, i, "DownsampleFPS");
                        ImGui::TableSetColumnIndex(4); IntField("##trimstart",     Clip.m_TrimStartFrame, iSource, i, "TrimStartFrame");
                        ImGui::TableSetColumnIndex(5); IntField("##trimend",       Clip.m_TrimEndFrame,   iSource, i, "TrimEndFrame");

                        ImGui::TableSetColumnIndex(6);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        int Mode = static_cast<int>(Clip.m_RootMotion);
                        if (ImGui::Combo("##rootmotion", &Mode, "None\0XZ Only\0XYZ\0")) SetClipProperty(iSource, i, "RootMotion", std::to_string(Mode), std::to_string(static_cast<int>(Clip.m_RootMotion)));

                        ImGui::PopID();
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            if (Sources.empty()) ImGui::TextDisabled("No import sources yet: add one in the Description panel.");
        }

        //----------------------------------------------------------------------------------------
        // The 3D view and the transport bar
        //----------------------------------------------------------------------------------------

        // Motion space preview (R165 phase 2, editor side): the selected loop blended with its SpaceWith loop at weight W, phase-aligned over a
        // cycle of the lerped length (BlendLoops' idea on the source frames, trimmed as the compile trims). B's phase is put on A's first left
        // footstep as the game does (xlionrender_system's m_SpOff: OffB = stepB - stepA * LB / LA, from the Footstep events; 0 when one has none)
        float m_SpaceW = -1; std::vector<xmath::transform3> m_SpaceFrames; int m_SpaceN = 0, m_SpaceMover = 0;      // (m_SpaceMover: the bone that carries the travel - the hips, not always bone 0)
        std::string SpacePreview(float W) noexcept
        {
            auto* pOv = SelectedOv(); auto* pS = SelectedSource(); auto* pDesc = Desc();
            if (!pOv || !pS || !pDesc) return "SpaceWeight: select a clip first";
            if (W < 0) { m_SpaceW = -1; m_SpaceFrames.clear(); return "SpaceWeight: off (the clip plays as it is)"; }
            if (pOv->m_SpaceWith.empty()) return std::format("SpaceWeight: clip '{}' has no motion space (set its SpaceWith to another loop)", pOv->m_Name);
            const xanim_package_desc::import_source* pSB = nullptr; const xanim_package_desc::clip* pB = nullptr;
            for (const auto& S : pDesc->m_ImportSources) for (const auto& C : S.m_Clips) if (!C.m_bDelete && (C.m_Name.empty() ? C.m_OriginalName : C.m_Name) == pOv->m_SpaceWith) { pSB = &S; pB = &C; }
            if (!pB) return std::format("SpaceWeight: no clip named '{}' in this package", pOv->m_SpaceWith);
            const auto* FA = FindLayerSource(pS->key(), pOv->m_OriginalName); const auto* FB = FindLayerSource(pSB->key(), pB->m_OriginalName);
            if (!FA || !FB || FA->m_FPS <= 0 || FB->m_FPS <= 0) return "SpaceWeight: the source frames are not there yet (compile the package once)";
            const int nB = int(pDesc->m_ResolvedSkeletonBones.m_Bones.size());
            auto Span = [](const xanim_package_desc::clip& C, const xanim_package_layers::source_frames& F) { const int a = C.m_TrimStartFrame < 0 ? 0 : std::min(C.m_TrimStartFrame, F.m_nFrames - 1), b = C.m_TrimEndFrame < 0 ? F.m_nFrames - 1 : std::clamp(C.m_TrimEndFrame, a, F.m_nFrames - 1); return std::pair{ double(a) / F.m_FPS, double(std::max(1, b - a)) / F.m_FPS }; };
            const auto [A0, LA] = Span(*pOv, *FA); const auto [B0, LB] = Span(*pB, *FB);
            W = std::clamp(W, 0.0f, 1.0f);
            const double L = LA + (LB - LA) * W; const int n = std::max(2, int(std::lround(L * 30.0)));
            // the first left Footstep in the trimmed clip, in the compiled clip's seconds (the compile's event mapping: tick / tps - trim start)
            std::string RigErr; const std::string LeftFoot = PoseRig(RigErr) ? m_PT.m_Rig.m_Names[m_PT.m_Rig.m_LF] : std::string{};
            auto FirstStep = [&](const xanim_package_desc::clip& C, double T0, double Len) { double Best = -1; for (const auto& E : C.m_Events) if (E.m_Kind == xanim_package::event_kind::FOOTSTEP && E.m_Bone == LeftFoot) { const double t = double(E.m_Tick) / tl_tps_v - T0; if (t >= 0 && t <= Len && (Best < 0 || t < Best)) Best = t; } return Best; };
            const double SA = FirstStep(*pOv, A0, LA), SB = FirstStep(*pB, B0, LB);
            const double OffB = (SA < 0 || SB < 0) ? 0.0 : SB - SA * LB / LA;
            m_SpaceFrames.assign(std::size_t(n) * nB, {});
            const auto Bs = SamplePose(FB->m_Frames, FB->m_FPS, FB->m_nFrames, nB, B0), Be = SamplePose(FB->m_Frames, FB->m_FPS, FB->m_nFrames, nB, B0 + LB);
            for (int i = 0; i < n; ++i)
            {
                const double u = double(i) / double(n), tb = u * LB + OffB, k = std::floor(tb / LB);
                const auto Pa = SamplePose(FA->m_Frames, FA->m_FPS, FA->m_nFrames, nB, A0 + u * LA);
                auto Pb = SamplePose(FB->m_Frames, FB->m_FPS, FB->m_nFrames, nB, B0 + (tb - LB * k));
                for (int b = 0; b < nB; ++b) { auto d = Be[std::size_t(b)].m_Position - Bs[std::size_t(b)].m_Position; d.m_Y = 0; Pb[std::size_t(b)].m_Position += d * float(k); }      // (a wrapped sample keeps its cycles' travel: the loop goes on, it does not jump back)
                for (int b = 0; b < nB; ++b) m_SpaceFrames[std::size_t(i) * nB + b] = xmath::transform3::fromBlend(Pa[std::size_t(b)], Pb[std::size_t(b)], W);
            }
            m_SpaceN = n; m_SpaceW = W;
            auto Travel = [&](const std::vector<xmath::transform3>& Fr, int Fps, int nF, double T0, double Len, int b) { const auto P0 = SamplePose(Fr, Fps, nF, nB, T0), P1 = SamplePose(Fr, Fps, nF, nB, T0 + Len); auto d = P1[std::size_t(b)].m_Position - P0[std::size_t(b)].m_Position; d.m_Y = 0; return d.Length(); };
            m_SpaceMover = 0; { float Best = -1; for (int b = 0; b < std::min(nB, 4); ++b) if (const float t = Travel(m_SpaceFrames, 30, n, 0, double(n - 1) / 30.0, b); t > Best) { Best = t; m_SpaceMover = b; } }
            auto Speed = [&](const std::vector<xmath::transform3>& Fr, int Fps, int nF, double T0, double Len) { return Travel(Fr, Fps, nF, T0, Len, m_SpaceMover) / float(Len); };
            const float Va = Speed(FA->m_Frames, FA->m_FPS, FA->m_nFrames, A0, LA), Vb = Speed(FB->m_Frames, FB->m_FPS, FB->m_nFrames, B0, LB), Vw = Speed(m_SpaceFrames, 30, n, 0, double(n - 1) / 30.0);
            return std::format("SpaceWeight: '{}' <-> '{}' at {:.2f}: a {:.2f} s cycle; root speed {:.2f} (the ends: {:.2f} and {:.2f} units/s); B offset {:.3f} s{}", pOv->m_Name, pOv->m_SpaceWith, W, double(n) / 30.0, Vw, Va, Vb, OffB, (SA < 0 || SB < 0) ? " (no left Footstep in one clip: aligned at frame 0)" : "");
        }
        void EvaluateSpace(const xskeleton::skeleton& Skeleton) noexcept
        {
            const auto Bones = Skeleton.getBones(); const int nB = int(Bones.size());
            if (int(m_SpaceFrames.size()) != m_SpaceN * nB || m_SpaceN <= 0) { m_PoseWorlds = m_RestWorlds; return; }
            const float FT = std::fmod(std::max(0.0f, m_TimeSeconds) * 30.0f, float(m_SpaceN));
            const int A = int(FT) % m_SpaceN, B = (A + 1) % m_SpaceN; const float T = FT - std::floor(FT);
            m_PoseWorlds.resize(nB);
            for (int i = 0; i < nB; ++i)
            {
                auto Local = xmath::transform3::fromBlend(m_SpaceFrames[std::size_t(A) * nB + i], m_SpaceFrames[std::size_t(B) * nB + i], T);
                if (i == m_SpaceMover) { const auto& F0 = m_SpaceFrames[std::size_t(i)].m_Position; Local.m_Position.m_X = F0.m_X; Local.m_Position.m_Z = F0.m_Z; }      // (in place: the travel is the speed the line prints)
                const auto M = Local.toMatrix();
                m_PoseWorlds[i] = Bones[i].m_iParent < 0 ? M : m_PoseWorlds[Bones[i].m_iParent] * M;
            }
        }

        // The pose to show: the selected clip at the current time when there is one (with its root motion), the rest pose otherwise
        void EvaluatePose(const xskeleton::skeleton& Skeleton) noexcept
        {
            auto* pPackage = Package();
            UpdateLiveLayers();
            if (m_SpaceW >= 0 && !m_SpaceFrames.empty()) EvaluateSpace(Skeleton);      // (a motion space previewed at a weight)
            else if (LiveLayers()) EvaluateLiveLayers(Skeleton);        // the selected clip's layers composed now (what the compile will store)
            else if (auto* pClip = SelectedClip())
            {
                xgpu::tools::editors::ComputeAnimatedBoneWorlds(Skeleton, *pPackage, m_iSelectedClip, m_TimeSeconds, m_PoseWorlds);
                if (!m_OvPrevClip.empty()) PreviewOverlay(Skeleton, *pPackage);       // (KUX2: the runtime overlay slot, the same mix)
                if (pClip->m_RootMotionMode != xanim_package::root_motion_mode::NONE)
                {
                    // (record 210, Tomas 2026-12-06 05:22 UTC+8 'the 180 never turns and the feet and general animation look broken': the compile moves the
                    //  root's yaw out of the bones into the root-turn track; the preview played the travel but not the turn - a 180 stood facing forward
                    //  while its feet stepped round. The turn is applied about the root's start, as the game does)
                    const float Turn = xanimation::RootTurnAt(*pPackage, m_iSelectedClip, m_TimeSeconds);
                    if (std::fabs(Turn) > 1e-5f)
                    {   const xmath::fmat4 R(xmath::fvec3(1, 1, 1), xmath::fquat(xmath::fvec3(0, 1, 0), xmath::radian{ Turn }), xmath::fvec3(0, 0, 0));
                        for (auto& W : m_PoseWorlds) W = R * W; }
                    const auto Offset = xgpu::tools::editors::ComputeRootMotionOffset(*pClip, pPackage->getClipRootMotion(m_iSelectedClip), m_TimeSeconds, m_LoopsElapsed);
                    xgpu::tools::editors::ApplyWorldOffset(m_PoseWorlds, Offset);
                }
            }
            else m_PoseWorlds = m_RestWorlds;

            m_PoseBones.resize(m_PoseWorlds.size());
            for (std::size_t i = 0; i < m_PoseWorlds.size(); ++i)
            {
                m_PoseBones[i].m_Position = m_PoseWorlds[i].ExtractPosition();
                m_PoseBones[i].m_Right    = m_PoseWorlds[i].Right();
                m_PoseBones[i].m_Up       = m_PoseWorlds[i].Up();
            }
        }

        // KUX2 (R66): the selected clip with a runtime overlay slot mixed in as the Animation component mixes it (xlionrender_anim_pose.h's
        // ApplyOverlaySlot: FlattenMask from a bone, ApplyOverlay; the overlay at the preview's time, looped), at a fixed weight
        void PreviewOverlay(const xskeleton::skeleton& Skel, const xanim_package::anim_package& Pkg) noexcept
        {
            const int iOv = Pkg.findClipIndex(xstrtool::CRC32(m_OvPrevClip));
            if (iOv < 0 || m_iSelectedClip < 0) return;
            if (m_pOvPrevSkel != &Skel || m_OvPrevSD.m_Parent.size() != Skel.getBones().size()) { m_OvPrevSD = xanimation::MakeSkeleton(Skel); m_pOvPrevSkel = &Skel; m_OvPrevMaskFrom = "\x01"; }
            auto& S = m_OvPrevSD;
            if (!xanimation::SampleClip(S, Pkg, m_iSelectedClip, m_TimeSeconds, false, m_OvPrevBase, m_OvPrevScratch)) return;
            const auto& C = Pkg.getClips()[std::size_t(iOv)];
            const float Len = C.m_FPS > 0 ? float(C.m_nFrames) / float(C.m_FPS) : 0.0f;
            if (!xanimation::SampleClip(S, Pkg, iOv, Len > 0 ? std::fmod(std::max(0.0f, m_TimeSeconds), Len) : 0.0f, false, m_OvPrevPose, m_OvPrevScratch)) return;
            if (m_bOvPrevAdditive && !xanimation::SampleClip(S, Pkg, iOv, 0.0f, false, m_OvPrevRef, m_OvPrevScratch)) return;
            if (m_OvPrevMaskFrom != m_OvPrevFrom)
            {
                m_OvPrevMaskFrom = m_OvPrevFrom;
                xanimation::mask_rules M;
                const int B = m_OvPrevFrom.empty() ? 0 : Skel.findBoneIndex(xstrtool::CRC32(m_OvPrevFrom));
                if (B >= 0) M.m_Entries.push_back({ B, 1.0f, true, m_OvPrevFrom.empty() ? 0 : 2 });
                m_OvPrevMask = xanimation::FlattenMask(S.view(), M);
            }
            xanimation::ApplyOverlay(m_OvPrevBase, m_OvPrevPose, m_OvPrevMask, m_OvPrevWeight, m_bOvPrevAdditive, &m_OvPrevRef);
            m_PoseWorlds.resize(S.m_Parent.size());
            xanimation::ComputeBoneWorlds(S.view(), m_OvPrevBase, m_PoseWorlds);
        }

        // The overlay preview's row (in the Layers panel): which clip, from which bone, override or additive, the weight
        void RenderOverlayPreview() noexcept
        {
            auto* pDesc = Desc(); auto* pPackage = Package();
            if (!pDesc || !pPackage) return;
            ImGui::SetNextItemWidth(170);
            if (ImGui::BeginCombo("Overlay preview", m_OvPrevClip.empty() ? "(none)" : m_OvPrevClip.c_str()))
            {
                if (ImGui::Selectable("(none)", m_OvPrevClip.empty())) m_OvPrevClip.clear();
                for (const auto& Src : pDesc->m_ImportSources) for (const auto& Cl : Src.m_Clips)
                    if (!Cl.m_bDelete && pPackage->findClipIndex(xstrtool::CRC32(Cl.m_Name)) >= 0 && ImGui::Selectable(Cl.m_Name.c_str(), Cl.m_Name == m_OvPrevClip)) m_OvPrevClip = Cl.m_Name;
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) xeditor::hint::Text("A runtime overlay slot (the Animation component's Overlay) over the selected clip, mixed as the game mixes it:\nan upper-body action over a walk. Console: PreviewOverlay -Clip name [-From bone] [-Additive 1] [-Weight w]");
            if (m_OvPrevClip.empty()) return;
            ImGui::SameLine(); ImGui::SetNextItemWidth(150);
            if (ImGui::BeginCombo("from", m_OvPrevFrom.empty() ? "(whole body)" : m_OvPrevFrom.c_str(), ImGuiComboFlags_HeightLarge))
            {
                if (ImGui::Selectable("(whole body)", m_OvPrevFrom.empty())) m_OvPrevFrom.clear();
                for (const auto& B : pDesc->m_ResolvedSkeletonBones.m_Bones) if (ImGui::Selectable(B.m_Name.c_str(), B.m_Name == m_OvPrevFrom)) m_OvPrevFrom = B.m_Name;
                ImGui::EndCombo();
            }
            ImGui::SameLine(); ImGui::Checkbox("Additive##ovprev", &m_bOvPrevAdditive);
            ImGui::SameLine(); ImGui::SetNextItemWidth(90); ImGui::SliderFloat("##ovprevw", &m_OvPrevWeight, 0.0f, 1.0f, "weight %.2f");
        }

        // Smart Primitive v2 "edit anchor": the anchor moves relative to its prop and every IK key bound to it (all clips) follows - one undo
        // step. Placing an instance never comes here (it is a preview transform, no data changes).
        std::string AnchorMove(const std::string& PropName, const std::string& AnchorName, const xmath::fvec3& To) noexcept
        {
            int nKeys = 0, nStale = 0; xmath::fvec3 From; std::string Why;
            (void)DirectOneStep(std::format("Move anchor {}/{}", PropName, AnchorName), [&](desc& D) -> std::string
            {
                xanim_package_desc::preview_prop* pP = nullptr; for (auto& P : D.m_PreviewProps) if (P.m_Name == PropName) pP = &P;
                if (!pP) return Why = std::format("no preview prop '{}'", PropName);
                if (!pP->m_Bone.empty()) return Why = "anchors are on standing props";
                xanim_package_desc::prop_anchor* pA = nullptr; for (auto& A : pP->m_Anchors) if (A.m_Name == AnchorName) pA = &A;
                if (!pA) return Why = std::format("prop '{}' has no anchor '{}'", PropName, AnchorName);
                From = pA->m_Position; pA->m_Position = To;
                const auto Bound = PropName + "/" + AnchorName; const auto Delta = To - From;
                for (auto& S : D.m_ImportSources) for (auto& C : S.m_Clips) for (auto& L : C.m_Layers) for (auto& K : L.m_IkKeys)
                    if (K.m_Anchor == Bound) { K.m_PX += Delta.m_X; K.m_PY += Delta.m_Y; K.m_PZ += Delta.m_Z; ++nKeys; }
                for (auto& I : D.m_Interactions) if (I.m_Prop == PropName) for (auto& En : I.m_Entries) if (!En.m_bRevalidate) { En.m_bRevalidate = true; ++nStale; }     // (still playable, flagged)
                return {};
            });
            if (!Why.empty()) return "AnchorMove: " + Why;
            return std::format("AnchorMove: {}/{} {:.3f} {:.3f} {:.3f} -> {:.3f} {:.3f} {:.3f}; {} bound IK key(s) followed (one undo step){}", PropName, AnchorName, From.m_X, From.m_Y, From.m_Z, To.m_X, To.m_Y, To.m_Z, nKeys, nStale ? std::format("; {} accepted entr(ies) now need revalidation", nStale) : std::string());
        }

        // the description's PreviewProps as wire shapes over the bones (the shared shape the Ragdoll editor draws its bodies with)
        void DrawPreviewProps() noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return;
            const auto& Names = pDesc->m_ResolvedSkeletonBones.m_Bones;
            for (const auto& P : pDesc->m_PreviewProps)
            {
                xmath::fvec3 At = P.m_Offset; xmath::fquat Q = xmath::fquat::fromIdentity();
                if (!P.m_Bone.empty())
                {
                    int b = -1; for (int i = 0; i < int(Names.size()) && i < int(m_PoseWorlds.size()); ++i) if (Names[i].m_Name == P.m_Bone) { b = i; break; }
                    if (b < 0) continue;            // (a bone the skeleton lacks: nothing drawn; the Description shows the name)
                    const auto& W = m_PoseWorlds[std::size_t(b)];
                    Q = W.ExtractRotation().NormalizeSafeCopy();
                    At = W * P.m_Offset;
                }
                const int K = P.m_Shape == xanim_package_desc::prop_shape::CAPSULE ? 0 : P.m_Shape == xanim_package_desc::prop_shape::SPHERE ? 1 : 2;
                xskeleton_editor::EmitWireShape(m_Viewport.m_ExtraLines, K, P.m_Size.m_X, P.m_Size.m_Y, P.m_Size, At, Q, IM_COL32(255, 200, 60, 255));
                for (const auto& A : P.m_Anchors)      // (named contact points: a small cyan cross)
                {
                    const auto Pa = At + Q * A.m_Position; const auto C = IM_COL32(80, 220, 255, 255);
                    xskeleton_editor::EmitSegment(m_Viewport.m_ExtraLines, Pa - xmath::fvec3(0.04f, 0, 0), Pa + xmath::fvec3(0.04f, 0, 0), C, C);
                    xskeleton_editor::EmitSegment(m_Viewport.m_ExtraLines, Pa - xmath::fvec3(0, 0.04f, 0), Pa + xmath::fvec3(0, 0.04f, 0), C, C);
                    xskeleton_editor::EmitSegment(m_Viewport.m_ExtraLines, Pa - xmath::fvec3(0, 0, 0.04f), Pa + xmath::fvec3(0, 0, 0.04f), C, C);
                }
                const bool bPivot = P.m_PivotOffset.Length() > 0 || P.m_PivotYaw != 0, bBox = P.m_BoxHalf.m_X > 0 && P.m_BoxHalf.m_Z > 0;
                if (bPivot || bBox)     // (Smart Primitive: the pivot's arrow on the ground, the interaction box)
                {
                    const auto Qp = (Q * xmath::fquat(xmath::fvec3(0, 1, 0), xmath::radian(P.m_PivotYaw * 0.017453293f))).NormalizeSafeCopy();
                    xmath::fvec3 Pv = At + Q * P.m_PivotOffset; Pv.m_Y = 0;
                    const auto Fw = Qp * xmath::fvec3(0, 0, 0.4f), Sd = Qp * xmath::fvec3(0.1f, 0, 0);
                    const auto C = IM_COL32(120, 255, 160, 255);
                    xskeleton_editor::EmitSegment(m_Viewport.m_ExtraLines, Pv, Pv + Fw, C, C);
                    xskeleton_editor::EmitSegment(m_Viewport.m_ExtraLines, Pv + Fw, Pv + Fw * 0.7f + Sd, C, C);
                    xskeleton_editor::EmitSegment(m_Viewport.m_ExtraLines, Pv + Fw, Pv + Fw * 0.7f - Sd, C, C);
                    if (bBox) xskeleton_editor::EmitWireShape(m_Viewport.m_ExtraLines, 2, 0, 0, P.m_BoxHalf, Pv + Qp * P.m_BoxCenter, Qp, IM_COL32(120, 255, 160, 160));
                }
            }
            for (std::size_t i = 1; i < m_Flight.size(); ++i) xskeleton_editor::EmitSegment(m_Viewport.m_ExtraLines, m_Flight[i - 1], m_Flight[i], IM_COL32(90, 230, 255, 255), IM_COL32(90, 230, 255, 255));     // the last BallFlight
        }

        void RenderViewport() noexcept
        {
            if (const int f = m_Recorder.Frame(); f >= 0) { m_bPlaying = false; m_TimeSeconds = float(f) / float(m_Recorder.m_Fps); m_LoopsElapsed = 0; }
            else if (m_bRecorderWasRunning && !m_Recorder.Running()) { m_bRecorderWasRunning = false; xeditor::LogConsole(m_Recorder.m_Result, xeditor::log_source::User); }
            m_Viewport.m_Scene.m_State.m_bHideOverlay = m_Recorder.Running();
            m_CameraToolbar.Render(ImGui::GetContentRegionAvail(), m_Viewport.m_Scene.m_State, [this] { RenderViewportBody(); }
                                  , [this](bool bHorizontal, float ButtonHeight)
                                    {
                                        xgeom_skin_editor::skin_under::Button(m_bShowSkin, bHorizontal, ButtonHeight, "The preview skin (the description's PreviewSkin), lit, under the bones");
                                        if (bHorizontal) ImGui::SameLine();
                                        const bool bOn = m_bFollow;
                                        if (bOn) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_Header]);
                                        if (ImGui::Button(bHorizontal ? "Follow###Follow" : "F###Follow", bHorizontal ? ImVec2(60.0f, ButtonHeight) : ImVec2(32.0f, ButtonHeight))) { m_bFollow = !m_bFollow; m_bFollowHas = false; }
                                        if (bOn) ImGui::PopStyleColor();
                                        if (ImGui::IsItemHovered()) xeditor::hint::Text("The camera follows the character as it moves (%s)", bOn ? "on" : "off");
                                        if (bHorizontal) ImGui::SameLine();
                                        const bool bRec = m_Recorder.Running();
                                        if (bRec) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.15f, 0.15f, 1.0f));
                                        const std::string Label = bRec ? std::format("{}/{}###Video", m_Recorder.m_iShown, m_Recorder.m_nFrames) : std::string(bHorizontal ? "Video###Video" : "V###Video");
                                        if (ImGui::Button(Label.c_str(), bHorizontal ? ImVec2(60.0f, ButtonHeight) : ImVec2(32.0f, ButtonHeight)))
                                            xeditor::LogConsole(bRec ? m_Undo.Query("RenderVideo -Cancel 1") : m_Undo.Query("RenderVideo"), xeditor::log_source::User);
                                        if (bRec) ImGui::PopStyleColor();
                                        if (ImGui::IsItemHovered()) xeditor::hint::Text(bRec ? "Recording the clip to a video: click to stop" : "Render video: the selected clip as the preview shows it (skin, props, camera), 30 fps, to Cache\\Temp\\AnimVideo (ffmpeg encodes the .mp4)");
                                    });
            if (m_Recorder.Running())          // (this frame's view, read back at the flip; the next frame writes it)
                if (auto* pHost = xeditor::host::current())
                    if (auto* pWindow = pHost->find<xgpu::window>()) m_Recorder.Capture(*pWindow, m_Viewport.RectMin(), m_Viewport.RectSize());
        }

        void RenderViewportBody() noexcept
        {
            auto* pHost   = xeditor::host::current();
            auto* pWindow = pHost ? pHost->find<xgpu::window>() : nullptr;
            if (!m_bReady || !pWindow) { ImGui::TextDisabled("The 3D view needs a GPU device (open from the editor)."); return; }
            if (m_K.m_bPreview && !m_K.m_bShowSource && !m_K.m_Baked.empty())
                if (auto* pOwn = xresource::g_Mgr.getResource(m_SkeletonRef))
                {
                    KimodoEvaluateRetargeted();
                    const xskeleton_editor::viewport_item Item{ .m_pSkeleton = pOwn, .m_Bones = m_K.m_DstBones };
                    m_Viewport.Render(std::span<const xskeleton_editor::viewport_item>(&Item, 1));
                    return;
                }
            if (m_K.m_bPreview)
                if (auto* pSoma = xresource::g_Mgr.getResource(m_K.m_SkeletonRef))
                {
                    KimodoEvaluate();
                    const xskeleton_editor::viewport_item Item{ .m_pSkeleton = pSoma, .m_Bones = m_K.m_Bones, .m_NormalColor = 0xFF40C0FFu };
                    m_Viewport.Render(std::span<const xskeleton_editor::viewport_item>(&Item, 1));
                    return;
                }
            if (!m_bShowable) { ImGui::TextWrapped("%s", m_ErrorMessage.empty() ? "Nothing to show." : m_ErrorMessage.c_str()); return; }
            auto* pSkeleton = xresource::g_Mgr.getResource(m_SkeletonRef);
            if (!pSkeleton) return;

            // Play / pause is the AnimPackage/Preview/PlayPause action (P; Space belongs to the drawer).
            PoseToolbar();
            EvaluatePose(*pSkeleton);
            if (m_bFollow && !m_PoseBones.empty())      // the camera's target moves by the character's move (its bones' centre, on the ground plane): the user's own offset is kept
            {
                xmath::fvec3 C(0, 0, 0); for (const auto& B : m_PoseBones) C = C + B.m_Position; C = C * (1.0f / float(m_PoseBones.size())); C.m_Y = 0;
                if (m_bFollowHas) m_Viewport.m_Scene.m_Target = m_Viewport.m_Scene.m_Target + (C - m_FollowLast);
                m_FollowLast = C; m_bFollowHas = true;
            }
            UpdateMaskShown();
            PoseBeforeRender();
            KimodoPreviewBones();
            std::set<int> PoseSel; if (m_PT.m_bOn && m_PT.m_FKBone >= 0) PoseSel.insert(m_PT.m_FKBone);
            const std::set<int>* pSel = !m_MaskShown.empty() ? &m_MaskShown : PoseSel.empty() ? nullptr : &PoseSel;
            const xskeleton_editor::viewport_item Item{ .m_pSkeleton = pSkeleton, .m_Bones = m_PoseBones, .m_pSelected = pSel };
            // the preview skin under the bones: its own skeleton follows ours by bone name (skin_under::PoseFrom)
            if (auto* pDesc = Desc(); pDesc && pDesc->m_PreviewSkin.m_Instance.m_Value != m_SkinRef.m_Instance.m_Value)
            {
                xresource::g_Mgr.ReleaseRef(m_SkinRef); xresource::g_Mgr.ReleaseRef(m_SkinSkelRef);
                m_SkinRef = {}; m_SkinRef.m_Instance = pDesc->m_PreviewSkin.m_Instance; m_SkinSkelRef = {};
            }
            if (m_bShowSkin && !m_SkinRef.empty() && m_PoseWorlds.size() == pSkeleton->getBones().size())
                if (auto* pSkin = xresource::g_Mgr.getResource(m_SkinRef); pSkin && m_SkinUnder.Ready(m_pDevice))
                {
                    if (m_SkinSkelRef.empty()) { m_SkinSkelRef = {}; m_SkinSkelRef.m_Instance = pSkin->getSkeletonRef().m_Instance; }
                    if (auto* pSkinSkel = xresource::g_Mgr.getResource(m_SkinSkelRef))
                    {
                        m_SkinUnder.PoseFrom(*pSkeleton, m_PoseWorlds, *pSkinSkel, m_SkinWorlds);
                        m_Viewport.m_Under = [this, pSkin, pSkinSkel](const ImVec2& Min, const ImVec2& Avail) { m_SkinUnder.Render(*pSkin, *pSkinSkel, m_SkinWorlds, m_Viewport, Min, Avail, m_bOpen); };
                    }
                }
            DrawPreviewProps();
            m_Viewport.Render(std::span<const xskeleton_editor::viewport_item>(&Item, 1));
            m_Viewport.m_Under = nullptr;
            if (!m_Recorder.Running()) { MotionPathsAfterRender(); PoseAfterRender(Item); }     // (a video shows the clip, not the handles or the paths)

            // mask editing: a click on a bone adds it (with its branch; Shift: alone) to the selected layer's mask, or removes it
            if (m_bMaskEdit && m_Viewport.Over() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
            {
                int iBone = -1; float T = 0;
                auto* pDesc = Desc();
                if (pDesc && m_Viewport.PickBone(Item, ImGui::GetMousePos(), iBone, T) && iBone >= 0 && iBone < int(pDesc->m_ResolvedSkeletonBones.m_Bones.size()))
                    LayerMaskToggle(m_iLayer, pDesc->m_ResolvedSkeletonBones.m_Bones[iBone].m_Name, ImGui::GetIO().KeyShift);
            }
        }

        void RenderPlayback() noexcept
        {
            if (m_K.m_bPreview)
            {
                namespace ed = xgpu::tools::editors;
                const float Length = m_K.m_Preview.m_nFrames * m_K.m_Preview.m_FrameTime;
                if (ImGui::Button(m_K.m_bPlaying ? ed::g_PauseIcon : ed::g_PlayIcon)) m_K.m_bPlaying = !m_K.m_bPlaying;
                ImGui::SameLine(); ImGui::SetNextItemWidth(140.0f);
                ImGui::SliderInt("##speed", &m_iSpeedIndex, 0, ed::g_NumPlaybackSpeeds - 1, ed::g_PlaybackSpeedLabels[m_iSpeedIndex]);
                ImGui::SameLine(); ImGui::TextColored(ImVec4(0.25f, 0.75f, 1.0f, 1.0f), "Kimodo preview - not in the assets until accepted");
                const float Footer = ImGui::GetTextLineHeightWithSpacing();
                xgpu::tools::imgui::timeline::Draw(m_Timeline, m_K.m_Time, Length, 1.0f / m_K.m_Preview.m_FrameTime, {}, "kimodo_timeline", m_K.m_Name, std::max(ImGui::GetContentRegionAvail().y - Footer, 0.0f));
                ImGui::Text("Frames: %d    FPS: %.0f    Prompt: %s", m_K.m_Preview.m_nFrames, 1.0f / m_K.m_Preview.m_FrameTime, m_K.m_PromptUsed.c_str());
                return;
            }
            auto* pClip = SelectedClip();
            if (!pClip) { ImGui::TextDisabled("Select a clip to preview."); return; }
            namespace ed = xgpu::tools::editors;
            const float Length = ClipLength(*pClip);

            if (ImGui::Button(m_bPlaying ? ed::g_PauseIcon : ed::g_PlayIcon)) TogglePlay();
            if (ImGui::IsItemHovered()) xeditor::hint::Text(m_bPlaying ? "Pause" : "Play");
            ImGui::SameLine();
            if (ImGui::Button(ed::g_GoToStartIcon)) { m_TimeSeconds = 0.0f; m_LoopsElapsed = 0; }
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Go to start");
            ImGui::SameLine();
            if (ImGui::Button(ed::g_GoToEndIcon)) m_TimeSeconds = Length;
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Go to end");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140.0f);
            ImGui::SliderInt("##speed", &m_iSpeedIndex, 0, ed::g_NumPlaybackSpeeds - 1, ed::g_PlaybackSpeedLabels[m_iSpeedIndex]);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Playback speed");

            const char* pName = nullptr;
            if (auto* pDesc = Desc(); pDesc && m_iSelectedSource >= 0 && m_iSelectedSource < int(pDesc->m_ImportSources.size()))
            {
                auto& Clips = pDesc->m_ImportSources[m_iSelectedSource].m_Clips;
                if (m_iSelectedDescriptorClip >= 0 && m_iSelectedDescriptorClip < int(Clips.size())) pName = Clips[m_iSelectedDescriptorClip].m_Name.c_str();
            }

            // The footer line stays at the bottom; the layer timeline (the clip and its layers as rows) takes what is above it
            const float Footer = ImGui::GetTextLineHeightWithSpacing();
            (void)pName;
            if (SelectedOv()) RenderLayerTimeline(std::max(ImGui::GetContentRegionAvail().y - Footer, 60.0f));
            else if (xgpu::tools::imgui::timeline::Draw(m_Timeline, m_TimeSeconds, Length, static_cast<float>(pClip->m_FPS), {}, "playback_timeline", pName, std::max(ImGui::GetContentRegionAvail().y - Footer, 0.0f)))
                m_LoopsElapsed = 0;     // scrubbed by hand: the count of elapsed loops means nothing now

            ImGui::Text("Zoom: %.0f%%    FPS: %d    Frames: %d    Loop: %s    Root Motion: %s"
                , xgpu::tools::imgui::timeline::GetZoomPercent(m_Timeline, Length), pClip->m_FPS, pClip->m_nFrames, pClip->m_bLoop ? "Yes" : "No", RootMotionModeName(pClip->m_RootMotionMode));
        }
    };

    inline std::string playback_cmd::Query() noexcept
    {
        auto& S = m_Session;
        std::string A, B;
        switch (m_Kind)
        {
        case kind::select_clip:
        {
            int iSource = -1, iClip = -1;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, A))
            {
                if (!S.SelectDescriptorClipNamed(A)) return "SelectClip: no clip named " + A;
            }
            else
            {
                if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, A) || !xeditor::cmd_util::GetArg(m_Parser, m_hB, B)
                 || std::from_chars(A.data(), A.data() + A.size(), iSource).ec != std::errc() || std::from_chars(B.data(), B.data() + B.size(), iClip).ec != std::errc()) return "SelectClip: bad arguments";
                if (!S.SelectDescriptorClip(iSource, iClip)) return "SelectClip: no such clip";
            }
            return S.m_iSelectedClip >= 0 ? "SelectClip: selected" : "SelectClip: selected (it has no compiled clip to play: compile, or it is marked for delete)";
        }
        case kind::play:  if (!S.SelectedClip()) return "Play: no clip is selected"; S.StartPlaying();  return "Play: playing";
        case kind::pause: S.m_bPlaying = false; return "Pause: paused";
        case kind::seek:
        {
            float Time = 0;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, A) || std::from_chars(A.data(), A.data() + A.size(), Time).ec != std::errc()) return "Seek: bad arguments";
            auto* pClip = S.SelectedClip();
            if (!pClip) return "Seek: no clip is selected";
            S.m_TimeSeconds = std::clamp(Time, 0.0f, session::ClipLength(*pClip));
            S.m_LoopsElapsed = 0;
            return std::format("Seek: {:.3f}s", S.m_TimeSeconds);
        }
        case kind::set_speed:
        {
            int Index = -1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, A) || std::from_chars(A.data(), A.data() + A.size(), Index).ec != std::errc()) return "SetSpeed: bad arguments";
            if (Index < 0 || Index >= xgpu::tools::editors::g_NumPlaybackSpeeds) return std::format("SetSpeed: 0 to {}", xgpu::tools::editors::g_NumPlaybackSpeeds - 1);
            S.m_iSpeedIndex = Index;
            return std::format("SetSpeed: {}", xgpu::tools::editors::g_PlaybackSpeedLabels[Index]);
        }
        case kind::info:
        {
            auto* pClip = S.SelectedClip();
            std::string Text = std::format("compiled: {}\n", S.m_bShowable ? "yes" : "no");
            if (!S.m_ErrorMessage.empty()) Text += "note: " + S.m_ErrorMessage + "\n";
            Text += std::format("selected: source {} clip {} (compiled index {})\n", S.m_iSelectedSource, S.m_iSelectedDescriptorClip, S.m_iSelectedClip);
            if (pClip) Text += std::format("time: {:.3f} / {:.3f}s\nplaying: {}\nspeed: {}\nfps: {}  frames: {}  loop: {}  root motion: {}\n"
                , S.m_TimeSeconds, session::ClipLength(*pClip), S.m_bPlaying ? "yes" : "no", xgpu::tools::editors::g_PlaybackSpeedLabels[S.m_iSpeedIndex]
                , pClip->m_FPS, pClip->m_nFrames, pClip->m_bLoop ? "yes" : "no", RootMotionModeName(pClip->m_RootMotionMode));
            if (pClip) Text += std::format("does: moves {:.2f} units/s at {:.0f} deg from its facing, turns {:.1f} deg/s, ends {:.1f} deg apart{}, centroid height {:.2f}; {} events\n"
                , pClip->m_Speed, pClip->m_Direction, pClip->m_TurnRate, pClip->m_LoopError, pClip->m_LoopError < 5 ? " (loops)" : "", pClip->m_Height, pClip->m_nEvents);
            return Text;
        }
        case kind::clip_use:
        {
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, A) || !xeditor::cmd_util::GetArg(m_Parser, m_hB, B)) return "ClipUse: -Clip says which, -As what it is";
            return S.ClipUse(A, B);
        }
        case kind::add_clips:
        {
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, A) || A.empty()) return "AddClips: -From says which files or folders";
            std::vector<std::filesystem::path> Paths; for (std::size_t i = 0; i <= A.size();) { const auto j = std::min(A.size(), A.find('|', i)); if (j > i) Paths.emplace_back(xstrtool::To(A.substr(i, j - i))); i = j + 1; }
            return S.AddClips(Paths);
        }
        case kind::read_clips: return S.ReadClips();
        case kind::clip_map:
        {
            if (!S.BuildClipMap()) return "ClipMap: nothing to show (" + (S.m_ErrorMessage.empty() ? std::string("the package has no clips") : S.m_ErrorMessage) + ")" + (S.m_AddNote.empty() ? "" : "  note: " + S.m_AddNote);
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, A))
            {
                bool bFound = false; for (const auto K : clip_map_view::s_Kinds) if (A == clip_map_view::Name(K)) { S.m_ClipMap.m_Show = K; bFound = true; }
                if (!bFound) return "ClipMap: -Show takes Loops, Starts, Stops, Pivots, Turns, \"Speed changes\", Stands, Jumps, Climbs, Aiming or Actions";
            }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, B)) S.m_ClipMap.m_bLow = B == "1" && S.m_ClipMap.m_bHasLow;
            return S.m_ClipMap.Tell() + (S.m_AddNote.empty() ? "" : "  note: " + S.m_AddNote + "\n");
        }
        case kind::list_clips:
        {
            auto* pDesc = S.Desc();
            if (!pDesc) return "ListClips: nothing loaded";
            auto* pPackage = S.Package();
            std::string Text;
            for (int iSource = 0; iSource < int(pDesc->m_ImportSources.size()); ++iSource)
            {
                auto& Source = pDesc->m_ImportSources[iSource];
                Text += std::format("source {}: {}\n", iSource, xstrtool::To(Source.m_Path));
                for (int i = 0; i < int(Source.m_Clips.size()); ++i)
                {
                    auto& C = Source.m_Clips[i];
                    Text += std::format("  clip {}: \"{}\" (imported as \"{}\") delete={} loop={} downsample={} trim={}..{} root motion={} compiled={}\n"
                        , i, C.m_Name, C.m_OriginalName, C.m_bDelete, C.m_bLoop, C.m_DownsampleFPS, C.m_TrimStartFrame, C.m_TrimEndFrame
                        , RootMotionModeName(C.m_RootMotion), (pPackage && !C.m_bDelete && S.FindCompiledClip(*pPackage, C) >= 0) ? "yes" : "no");
                }
            }
            return Text.empty() ? "(no import sources)" : Text;
        }
        case kind::kimodo_generate:
        {
            std::string Prompt, Secs = "5", Seed = "1";
            if (std::string Video, Start = "0"; xeditor::cmd_util::GetArg(m_Parser, m_hF, Video))
            {
                xeditor::cmd_util::GetArg(m_Parser, m_hG, Start); xeditor::cmd_util::GetArg(m_Parser, m_hB, Secs);
                float s0 = 0, sec = 5; std::from_chars(Start.data(), Start.data() + Start.size(), s0); std::from_chars(Secs.data(), Secs.data() + Secs.size(), sec);
                return S.KimodoCapture(Video, s0, sec);
            }
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, Prompt)) return "KimodoGenerate: -Prompt (or -Video) is required";
            xeditor::cmd_util::GetArg(m_Parser, m_hB, Secs); xeditor::cmd_util::GetArg(m_Parser, m_hC, Seed);
            float Seconds = 5.0f; int iSeed = 1;
            std::from_chars(Secs.data(), Secs.data() + Secs.size(), Seconds); std::from_chars(Seed.data(), Seed.data() + Seed.size(), iSeed);
            std::snprintf(S.m_K.m_Prompt, sizeof(S.m_K.m_Prompt), "%s", Prompt.c_str()); S.m_K.m_Seconds = Seconds; S.m_K.m_Seed = iSeed;
            std::string Path; float Vx = 0, Vz = 0; bool bPath = false;
            if (std::string TrackFile; xeditor::cmd_util::GetArg(m_Parser, m_hH, TrackFile))
            {
                std::vector<std::array<float, 4>> Tk; std::ifstream In(TrackFile); std::array<float, 4> Row{};
                while (In >> Row[0] >> Row[1] >> Row[2] >> Row[3]) Tk.push_back(Row);
                if (Tk.empty()) return "KimodoGenerate: -Track wants a file of rows \"t x z yaw\": " + TrackFile;
                return S.KimodoGenerate(Prompt, Seconds, iSeed, nullptr, 0, nullptr, &Tk);
            }
            if (std::string Goal; xeditor::cmd_util::GetArg(m_Parser, m_hE, Goal))
            {
                float G[4]{};
                if (xanimation::Scan(Goal.c_str(), "%f %f %f %f", &G[0], &G[1], &G[2], &G[3]) != 4) return "KimodoGenerate: -Goal wants \"x z from to\" (metres, seconds)";
                return S.KimodoGenerate(Prompt, Seconds, iSeed, nullptr, 0, G);
            }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hD, Path))
            {
                if (xanimation::Scan(Path.c_str(), "%f %f", &Vx, &Vz) != 2) return "KimodoGenerate: -Path wants \"vx vz\" (metres per second)";
                bPath = true;
            }
            std::string Loop; xeditor::cmd_util::GetArg(m_Parser, m_hI, Loop);
            if ((Loop == "1" || Loop == "true") && !bPath) return "KimodoGenerate: -Loop needs -Path \"vx vz\" (the loop's root advance)";
            return S.KimodoGenerate(Prompt, Seconds, iSeed, bPath ? &Vx : nullptr, Vz, nullptr, nullptr, nullptr, Loop == "1" || Loop == "true");
        }
        case kind::kimodo_accept:
        {
            std::string Name, Layer; xeditor::cmd_util::GetArg(m_Parser, m_hA, Name); xeditor::cmd_util::GetArg(m_Parser, m_hB, Layer);
            return (Layer == "1" || Layer == "true") ? S.KimodoAcceptLayer(Name) : S.KimodoAccept(Name);
        }
        case kind::kimodo_discard: return S.KimodoDiscard() ? "KimodoDiscard: cancelled the running generation" : "KimodoDiscard: discarded";
        case kind::layer_add:
        {
            std::string Src, Clip, Name, Kind;
            xeditor::cmd_util::GetArg(m_Parser, m_hC, Name);
            xeditor::cmd_util::GetArg(m_Parser, m_hD, Kind);
            if (Kind == "Pose" || Kind == "pose") return S.LayerAdd({}, {}, Name, true);
            if (Kind == "Folder" || Kind == "folder") return S.LayerAddContainer(Name, false);
            if (Kind == "Group" || Kind == "group") return S.LayerAddContainer(Name, true);
            if (!Kind.empty() && Kind != "Clip" && Kind != "clip") return "LayerAdd: -Kind is Clip, Pose, Folder or Group";
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, Src) || !xeditor::cmd_util::GetArg(m_Parser, m_hB, Clip)) return "LayerAdd: -Source and -Clip are required";
            return S.LayerAdd(xstrtool::To(Src), Clip, Name);
        }
        case kind::pose_key:
        {
            std::string L, Bone, Time, Turn, Off; int iL = -1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, L) || !xeditor::cmd_util::GetArg(m_Parser, m_hB, Bone) || !xeditor::cmd_util::GetArg(m_Parser, m_hC, Time)
                || std::from_chars(L.data(), L.data() + L.size(), iL).ec != std::errc()) return "PoseKey: bad arguments";
            xeditor::cmd_util::GetArg(m_Parser, m_hD, Turn);
            xeditor::cmd_util::GetArg(m_Parser, m_hE, Off);
            double Secs = 0; float D[3] = {};
            if (std::from_chars(Time.data(), Time.data() + Time.size(), Secs).ec != std::errc() || Secs < 0) return "PoseKey: -Time is seconds (>= 0)";
            if (!Turn.empty() && xanimation::Scan(Turn.c_str(), "%f %f %f", &D[0], &D[1], &D[2]) != 3) return "PoseKey: -Turn is \"x y z\" degrees";
            constexpr float R = 3.14159265358979f / 180.0f;
            const xmath::fquat Q(xmath::radian3(xmath::radian{ D[0] * R }, xmath::radian{ D[1] * R }, xmath::radian{ D[2] * R }));
            std::string MoveArg; xeditor::cmd_util::GetArg(m_Parser, m_hF, MoveArg);
            xmath::fvec3 Mv(0, 0, 0);
            if (!MoveArg.empty() && xanimation::Scan(MoveArg.c_str(), "%f %f %f", &Mv.m_X, &Mv.m_Y, &Mv.m_Z) != 3) return "PoseKey: -Move is \"x y z\"";
            return S.PoseKey(iL, Bone, Secs, Q, Off == "1" || Off == "true", MoveArg.empty() ? nullptr : &Mv);
        }
        case kind::layer_mask:
        {
            std::string L, Bone, Only, Shared; int iL = -1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, L) || std::from_chars(L.data(), L.data() + L.size(), iL).ec != std::errc()) return "LayerMask: bad arguments";
            S.m_iLayer = iL;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hD, Shared)) return S.LayerMaskShared(iL, Shared);
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hB, Bone)) return "LayerMask: -Bone (or -Shared) is required";
            xeditor::cmd_util::GetArg(m_Parser, m_hC, Only);
            return S.LayerMaskToggle(iL, Bone, Only == "1" || Only == "true");
        }
        case kind::layer_parent:
        {
            std::string L, Pa; int iL = -1, iP = -2;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, L) || !xeditor::cmd_util::GetArg(m_Parser, m_hB, Pa)
                || std::from_chars(L.data(), L.data() + L.size(), iL).ec != std::errc() || std::from_chars(Pa.data(), Pa.data() + Pa.size(), iP).ec != std::errc()) return "LayerParent: bad arguments";
            return S.LayerParent(iL, iP);
        }
        case kind::suggest_pose:
        {
            std::string Time, Move, Pin, Seeds, Prompt; double Secs = 0;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, Time) || std::from_chars(Time.data(), Time.data() + Time.size(), Secs).ec != std::errc() || Secs < 0) return "SuggestPose: -Time is seconds (>= 0)";
            xeditor::cmd_util::GetArg(m_Parser, m_hB, Move); xeditor::cmd_util::GetArg(m_Parser, m_hC, Pin); xeditor::cmd_util::GetArg(m_Parser, m_hD, Seeds); xeditor::cmd_util::GetArg(m_Parser, m_hE, Prompt);
            return S.SuggestPose(Secs, Move, Pin.empty() ? "LeftFoot RightFoot" : Pin, Seeds.empty() ? "1" : Seeds, Prompt);
        }
        case kind::suggest_pose_accept:
        {
            std::string L, C; int iL = -1, iC = 0;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, L) || std::from_chars(L.data(), L.data() + L.size(), iL).ec != std::errc()) return "SuggestPoseAccept: bad arguments";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, C) && std::from_chars(C.data(), C.data() + C.size(), iC).ec != std::errc()) return "SuggestPoseAccept: -Candidate is an index";
            std::string Rf; const bool bRefine = !(xeditor::cmd_util::GetArg(m_Parser, m_hC, Rf) && (Rf == "0" || Rf == "false"));
            std::string Mw; double MaxW = 10.0;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hD, Mw) && (std::from_chars(Mw.data(), Mw.data() + Mw.size(), MaxW).ec != std::errc() || MaxW < 1.0)) return "SuggestPoseAccept: -MaxWindow is seconds (at least 1)";
            S.m_RefineMaxFrames = int(std::lround(std::min(MaxW, 10.0) * 30.0));
            return S.SuggestPoseAccept(iL, iC, bRefine);
        }
        case kind::layers_info: return S.LayersInfo();
        case kind::kimodo_layer_add:
        {
            std::string Pr, Se, St, Sd, Nm; double Secs = 2.0, Start = S.m_TimeSeconds; int Seed = 1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, Pr)) return "KimodoLayerAdd: -Prompt text";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Se) && std::from_chars(Se.data(), Se.data() + Se.size(), Secs).ec != std::errc()) return "KimodoLayerAdd: -Seconds is a number";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, St) && std::from_chars(St.data(), St.data() + St.size(), Start).ec != std::errc()) return "KimodoLayerAdd: -Start is seconds";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hD, Sd) && std::from_chars(Sd.data(), Sd.data() + Sd.size(), Seed).ec != std::errc()) return "KimodoLayerAdd: -Seed is a number";
            xeditor::cmd_util::GetArg(m_Parser, m_hE, Nm);
            return S.KimodoLayerAdd(Pr, Secs, Start, Seed, Nm);
        }
        case kind::kimodo_regenerate:
        {
            std::string L, Sd; int iL = -1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, L) || std::from_chars(L.data(), L.data() + L.size(), iL).ec != std::errc()) return "KimodoRegenerate: -Layer n";
            xeditor::cmd_util::GetArg(m_Parser, m_hB, Sd);
            std::string Wt; xeditor::cmd_util::GetArg(m_Parser, m_hC, Wt);
            auto R = S.KimodoRegenerate(iL, Sd);
            if (Wt != "1" || S.m_KL.m_Job != "running") return R;
            // -Wait 1: the same background run, waited on here (scripts); the editor's frame loop would poll it the same way
            for (int i = 0; i < 6000 && S.m_KL.m_Job == "running"; ++i) { Sleep(20); S.KimodoLayerPoll(); }
            return S.m_KL.m_Text + (S.m_KL.m_Job == "candidate" ? "  nothing is written yet: KimodoAcceptCandidate -Candidate i (one undo step; the current take is kept on disk)" : std::format("  KimodoRegenerate: {} - {}", S.m_KL.m_Job, S.m_KL.m_LastError));
        }
        case kind::kimodo_accept_candidate:
        {
            std::string C; int i = 0;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, C) && std::from_chars(C.data(), C.data() + C.size(), i).ec != std::errc()) return "KimodoAcceptCandidate: -Candidate is an index";
            return S.KimodoAcceptCandidate(i);
        }
        case kind::kimodo_show:
        {
            std::string C; int i = -1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, C) || std::from_chars(C.data(), C.data() + C.size(), i).ec != std::errc()) return "KimodoShow: -Candidate i";
            if (i >= 0 && !S.KimodoLayerDone(i)) return "KimodoShow: no such candidate ready";
            S.m_KL.m_iShow = i; return std::format("KimodoShow: {}", i < 0 ? "none" : std::format("candidate {}", i));
        }
        case kind::bake_to_pose:
        {
            std::string L, Ev; int iL = -1, E = 1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, L) || std::from_chars(L.data(), L.data() + L.size(), iL).ec != std::errc()) return "BakeToPose: -Layer n";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Ev) && std::from_chars(Ev.data(), Ev.data() + Ev.size(), E).ec != std::errc()) return "BakeToPose: -Every n";
            return S.BakeToPose(iL, E);
        }
        case kind::kimodo_take_check: return S.KimodoTakeCheck();
        case kind::pose_rotate:
        {
            std::string Bn, Tn, Tm; xmath::fvec3 Td(0, 0, 0); double T = S.m_TimeSeconds;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, Bn) || !xeditor::cmd_util::GetArg(m_Parser, m_hB, Tn) || xanimation::Scan(Tn.c_str(), "%f %f %f", &Td.m_X, &Td.m_Y, &Td.m_Z) != 3) return "PoseRotate: -Bone name -Turn \"x y z\"";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, Tm) && (std::from_chars(Tm.data(), Tm.data() + Tm.size(), T).ec != std::errc() || T < 0)) return "PoseRotate: -Time is seconds";
            return S.PoseRotate(Bn, Td, T);
        }
        case kind::kimodo_takes_to_layers:
        {
            std::string L; int iL = -1;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, L) || std::from_chars(L.data(), L.data() + L.size(), iL).ec != std::errc()) return "KimodoTakesToLayers: -Layer n";
            return S.KimodoTakesToLayers(iL);
        }
        case kind::pose_tool:
        {
            std::string On, Bone;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, On)) { S.m_PT.m_bOn = On == "1" || On == "true"; if (S.m_PT.m_bOn) S.PoseFrame(); }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Bone)) { std::string E; if (!S.PoseRig(E)) return "PoseTool: " + E; S.m_PT.m_FKBone = S.m_PT.m_Rig.Find(Bone); if (S.m_PT.m_FKBone < 0) return std::format("PoseTool: no bone '{}'", Bone); }
            return S.PoseToolInfo();
        }
        case kind::pose_drag:
        {
            std::string Eff, Mv, Pins, Only, Time, Commit; xmath::fvec3 M(0, 0, 0);
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, Eff) || !xeditor::cmd_util::GetArg(m_Parser, m_hB, Mv) || xanimation::Scan(Mv.c_str(), "%f %f %f", &M.m_X, &M.m_Y, &M.m_Z) != 3) return "PoseDrag: -Effector name -Move \"dx dy dz\" (cm)";
            xeditor::cmd_util::GetArg(m_Parser, m_hC, Pins); xeditor::cmd_util::GetArg(m_Parser, m_hD, Only); xeditor::cmd_util::GetArg(m_Parser, m_hF, Commit);
            if (std::string Solid; xeditor::cmd_util::GetArg(m_Parser, m_hG, Solid)) S.m_PT.m_bSolid = !(Solid == "0" || Solid == "false");
            double T = S.m_TimeSeconds;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hE, Time) && (std::from_chars(Time.data(), Time.data() + Time.size(), T).ec != std::errc() || T < 0)) return "PoseDrag: -Time is seconds";
            std::string At; xmath::fvec3 A(0, 0, 0); const bool bAt = xeditor::cmd_util::GetArg(m_Parser, m_hH, At);
            if (bAt && xanimation::Scan(At.c_str(), "%f %f %f", &A.m_X, &A.m_Y, &A.m_Z) != 3) return "PoseDrag: -Attach \"x y z\" (the bone's frame, model units)";
            return S.PoseDrag(Eff, M, Pins, Only == "1" || Only == "true", T, !(Commit == "0" || Commit == "false"), bAt ? &A : nullptr);
        }
        case kind::new_clip:
        {
            std::string Name, Sec, Fps, From; double Seconds = 2; int FPS = 30;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Name);
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Sec) && (std::from_chars(Sec.data(), Sec.data() + Sec.size(), Seconds).ec != std::errc() || !(Seconds > 0))) return "NewClip: -Seconds > 0";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, Fps) && (std::from_chars(Fps.data(), Fps.data() + Fps.size(), FPS).ec != std::errc() || FPS < 1 || FPS > 240)) return "NewClip: -FPS 1..240";
            xeditor::cmd_util::GetArg(m_Parser, m_hD, From);
            if (!From.empty() && From != "rest" && From != "playhead") return "NewClip: -FromPose rest|playhead";
            return S.NewClip(Name, Seconds, FPS, From == "playhead");
        }
        case kind::ik_key:
        {
            std::string Eff, Time, Pos, Pin, Rot, Del; double T = S.m_TimeSeconds;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Eff);
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Time) && (std::from_chars(Time.data(), Time.data() + Time.size(), T).ec != std::errc() || T < 0)) return "IkKey: -Time is seconds";
            xmath::fvec3 P; const bool bPos = xeditor::cmd_util::GetArg(m_Parser, m_hC, Pos);
            if (bPos && xanimation::Scan(Pos.c_str(), "%f %f %f", &P.m_X, &P.m_Y, &P.m_Z) != 3) return "IkKey: -Pos \"x y z\"";
            int PinState = -1; if (xeditor::cmd_util::GetArg(m_Parser, m_hD, Pin)) PinState = (Pin == "1" || Pin == "true") ? 1 : 0;
            xeditor::cmd_util::GetArg(m_Parser, m_hE, Rot); xeditor::cmd_util::GetArg(m_Parser, m_hF, Del);
            if (std::string Probe; xeditor::cmd_util::GetArg(m_Parser, m_hG, Probe) && (Probe == "1" || Probe == "true")) return S.HandleProbe(Eff, T);
            if (std::string Prop; xeditor::cmd_util::GetArg(m_Parser, m_hH, Prop))
            {
                if (bPos) return "IkKey: -Pos or -Prop, not both";
                std::string E; if (!S.PropAt(Prop, T, P, E)) return "IkKey: " + E;
                return S.IkKey(Eff, T, &P, PinState, Rot == "1" || Rot == "true", Del == "1" || Del == "true", Prop.find('/') != std::string::npos ? Prop : std::string()) + std::format(" (at prop '{}'{})", Prop, Prop.find('/') != std::string::npos ? ", bound" : "");
            }
            return S.IkKey(Eff, T, bPos ? &P : nullptr, PinState, Rot == "1" || Rot == "true", Del == "1" || Del == "true");
        }
        case kind::key_selected:
        {
            std::string All, Time; double T = S.m_TimeSeconds;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, All);
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Time) && (std::from_chars(Time.data(), Time.data() + Time.size(), T).ec != std::errc() || T < 0)) return "KeySelected: -Time is seconds";
            return S.KeySelected(T, All == "1" || All == "true");
        }
        case kind::clip_event:
        {
            std::string A, I, D, K, T, E, B, N;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, A); xeditor::cmd_util::GetArg(m_Parser, m_hB, I); xeditor::cmd_util::GetArg(m_Parser, m_hC, D); xeditor::cmd_util::GetArg(m_Parser, m_hD, K);
            xeditor::cmd_util::GetArg(m_Parser, m_hE, T); xeditor::cmd_util::GetArg(m_Parser, m_hF, E); xeditor::cmd_util::GetArg(m_Parser, m_hG, B); xeditor::cmd_util::GetArg(m_Parser, m_hH, N);
            return S.ClipEvent(A, I, D, K, T, E, B, N);
        }
        case kind::detect_footsteps: return S.DetectFootsteps();
        case kind::pose_settle:
        {
            std::string Tm, St, Cm; double T = S.m_TimeSeconds; int Steps = 60;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, Tm) && (std::from_chars(Tm.data(), Tm.data() + Tm.size(), T).ec != std::errc() || T < 0)) return "PoseSettle: -Time is seconds";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, St)) std::from_chars(St.data(), St.data() + St.size(), Steps);
            xeditor::cmd_util::GetArg(m_Parser, m_hC, Cm);
            return S.PoseSettle(T, std::clamp(Steps, 1, 1000), !(Cm == "0" || Cm == "false"));
        }
        case kind::motion_paths:
        {
            std::string On, Wn, On2, St;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, On)) S.m_Paths.m_bOn = On == "1" || On == "true";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Wn)) { float W = 1; std::from_chars(Wn.data(), Wn.data() + Wn.size(), W); S.m_Paths.m_Window = std::clamp(W, 0.1f, 10.0f); }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, On2)) { int n = 2; std::from_chars(On2.data(), On2.data() + On2.size(), n); S.m_Paths.m_Onion = std::clamp(n, 0, 4); }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hD, St)) { int n = 6; std::from_chars(St.data(), St.data() + St.size(), n); S.m_Paths.m_Step = std::clamp(n, 1, 60); }
            return S.MotionPathsReport();
        }
        case kind::preview_overlay:
        {
            std::string C, F, Ad, Wt;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, C); xeditor::cmd_util::GetArg(m_Parser, m_hB, F); xeditor::cmd_util::GetArg(m_Parser, m_hC, Ad); xeditor::cmd_util::GetArg(m_Parser, m_hD, Wt);
            if (!C.empty() && (!S.Package() || S.Package()->findClipIndex(xstrtool::CRC32(C)) < 0)) return std::format("PreviewOverlay: no compiled clip '{}'", C);
            S.m_OvPrevClip = C; S.m_OvPrevFrom = F; S.m_bOvPrevAdditive = Ad == "1" || Ad == "true";
            float W = 1; if (!Wt.empty()) std::from_chars(Wt.data(), Wt.data() + Wt.size(), W); S.m_OvPrevWeight = std::clamp(W, 0.0f, 1.0f);
            return C.empty() ? std::string("PreviewOverlay: off") : std::format("PreviewOverlay: '{}' over the selected clip from {} ({}, weight {:.2f})", C, F.empty() ? "the root" : F, S.m_bOvPrevAdditive ? "additive" : "override", S.m_OvPrevWeight);
        }
        case kind::render_video:
        {
            std::string F, Sec, Cancel; int Fps = 30; float Seconds = 0;
            xeditor::cmd_util::GetArg(m_Parser, m_hC, Cancel);
            if (Cancel == "1" || Cancel == "true") { if (!S.m_Recorder.Running()) return "RenderVideo: not recording"; S.m_Recorder.Cancel(); S.m_bRecorderWasRunning = false; return S.m_Recorder.m_Result; }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, F) && (std::from_chars(F.data(), F.data() + F.size(), Fps).ec != std::errc() || Fps < 1 || Fps > 120)) return "RenderVideo: -Fps is 1 to 120";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Sec) && (std::from_chars(Sec.data(), Sec.data() + Sec.size(), Seconds).ec != std::errc() || Seconds <= 0)) return "RenderVideo: -Seconds is a positive number";
            return S.StartVideo(Fps, Seconds);
        }
        case kind::ball_flight:
        {
            std::string Eff = "RightFoot", Time, Prop = "Ball", Off; double T = S.m_TimeSeconds;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Eff); xeditor::cmd_util::GetArg(m_Parser, m_hC, Prop); xeditor::cmd_util::GetArg(m_Parser, m_hD, Off);
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, Time) && (std::from_chars(Time.data(), Time.data() + Time.size(), T).ec != std::errc() || T < 0)) return "BallFlight: -Time is seconds";
            if (Off == "1" || Off == "true") { S.m_Flight.clear(); return "BallFlight: hidden"; }
            return S.BallFlight(Eff, T, Prop);
        }        case kind::auto_key:
        {
            std::string On; xeditor::cmd_util::GetArg(m_Parser, m_hA, On);
            S.m_PT.m_bAutoKey = On == "1" || On == "true";
            if (S.m_PT.m_bAutoKey) S.m_PT.m_bPending = false;
            return std::format("AutoKey: {}", S.m_PT.m_bAutoKey ? "on (edits write keys)" : "off (an edit is a pending pose; K keys it)");
        }
        case kind::pose_pin:
        {
            std::string H, P, E;
            if (!S.PoseRig(E)) return "PosePin: " + E;
            auto& R = S.m_PT.m_Rig;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, P))
            {
                auto Set = [&](std::initializer_list<int> B) { S.m_PT.m_Pins.clear(); for (int b : B) if (b >= 0) S.m_PT.m_Pins.insert(b); };
                if (P == "Feet") Set({ R.m_LF, R.m_RF }); else if (P == "Hands") Set({ R.m_LH, R.m_RH }); else if (P == "Both") Set({ R.m_LF, R.m_RF, R.m_LH, R.m_RH }); else if (P == "None") Set({});
                else if (P == "Auto 1" || P == "Auto 0") S.m_PT.m_bAutoPins = P == "Auto 1";
                else if (P == "Preserve 1" || P == "Preserve 0") S.m_PT.m_bPreserveFeet = P == "Preserve 1";
                else return "PosePin: -Preset Feet|Hands|Both|None|\"Auto 1|0\"|\"Preserve 1|0\"";
            }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, H))
            {
                const int b = R.Find(H);
                if (b < 0) return std::format("PosePin: no handle '{}'", H);
                if (S.m_PT.m_Pins.count(b)) S.m_PT.m_Pins.erase(b); else S.m_PT.m_Pins.insert(b);
            }
            return S.PoseToolInfo();
        }
        case kind::pose_mirror: case kind::pose_copy: case kind::pose_paste:
        {
            std::string Time; double T = S.m_TimeSeconds;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, Time) && (std::from_chars(Time.data(), Time.data() + Time.size(), T).ec != std::errc() || T < 0)) return "Pose: -Time is seconds";
            if (m_Kind == kind::pose_mirror) return S.PoseMirror(T);
            if (m_Kind == kind::pose_paste) return S.PosePasteAt(T);
            std::string E; xanimation::pose P;
            if (!S.PoseRig(E) || !S.PoseAt(T, P, E)) return "PoseCopy: " + E;
            S.m_PT.m_Copy.resize(P.count()); for (int b = 0; b < P.count(); ++b) S.m_PT.m_Copy[b] = P.get(b);
            return std::format("PoseCopy: the pose at {:.3f} s ({} bones)", T, P.count());
        }
        case kind::pose_suggest:
        {
            std::string Seeds, Prompt, Acc, Show; int i = 0;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, Acc)) { if (std::from_chars(Acc.data(), Acc.data() + Acc.size(), i).ec != std::errc()) return "PoseSuggest: -Accept is an index"; return S.PoseSuggestAccept(i); }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hD, Show))
            {
                if (std::from_chars(Show.data(), Show.data() + Show.size(), i).ec != std::errc() || i >= int(S.m_Suggest.m_Candidates.size())) return "PoseSuggest: -Show is a candidate index or -1";
                S.m_PT.m_Cand = i; return std::format("PoseSuggest: showing {}", i);
            }
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Seeds); xeditor::cmd_util::GetArg(m_Parser, m_hB, Prompt);
            return S.PoseSuggest(Seeds, Prompt);
        }
        case kind::layer_timeline_edit:
        {
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hA, A)) return "LayerTimelineEdit: -Ops is required";
            const auto E = S.TLApply(A);
            return E.empty() ? std::format("LayerTimelineEdit: done (revision {})", S.TLRevision()) : "LayerTimelineEdit: " + E;
        }
        case kind::layer_timeline:
        {
            std::string T0, T1, T2, T3, T4;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, T0); xeditor::cmd_util::GetArg(m_Parser, m_hB, T1); xeditor::cmd_util::GetArg(m_Parser, m_hC, T2);
            xeditor::cmd_util::GetArg(m_Parser, m_hD, T3); xeditor::cmd_util::GetArg(m_Parser, m_hE, T4);
            return S.TLInfo(T0, T1, T2, T3, T4);
        }
        case kind::kimodo_inbetween:
        {
            std::string L, F, T, Sd = "1";
            xeditor::cmd_util::GetArg(m_Parser, m_hA, L); xeditor::cmd_util::GetArg(m_Parser, m_hB, F); xeditor::cmd_util::GetArg(m_Parser, m_hC, T); xeditor::cmd_util::GetArg(m_Parser, m_hD, Sd);
            int iL = -1, iSeed = 1; float f0 = 0, f1 = 0;
            std::from_chars(L.data(), L.data() + L.size(), iL); std::from_chars(Sd.data(), Sd.data() + Sd.size(), iSeed);
            if (xanimation::Scan(F.c_str(), "%f", &f0) != 1 || xanimation::Scan(T.c_str(), "%f", &f1) != 1 || f1 <= f0) return "KimodoInbetween: -From and -To want seconds, From < To";
            if (std::string Ss; xeditor::cmd_util::GetArg(m_Parser, m_hE, Ss))
            {
                std::vector<int> Seeds; std::istringstream In(Ss); int v = 0; while (In >> v) Seeds.push_back(v);
                if (Seeds.empty() || Seeds.size() > 8) return "KimodoInbetween: -Seeds wants 1 to 8 numbers";
                return S.KimodoInbetweenCandidates(iL, f0, f1, Seeds);
            }
            return S.KimodoInbetween(iL, f0, f1, iSeed);
        }
        case kind::kimodo_inbetween_accept:
        {
            std::string V = "0"; xeditor::cmd_util::GetArg(m_Parser, m_hA, V); int i = 0; std::from_chars(V.data(), V.data() + V.size(), i);
            return S.KimodoInbetweenAccept(i);
        }
        case kind::kimodo_inbetween_discard: return S.IbDiscard();
        case kind::interaction_list: return S.InteractionList();
        case kind::space_weight: { std::string V; xeditor::cmd_util::GetArg(m_Parser, m_hA, V); float w = -1; std::from_chars(V.data(), V.data() + V.size(), w); return S.SpacePreview(w); }
        case kind::interaction_accept:
        {
            std::string Name = "Sit", Prop, From; float F[3]{};
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Name); xeditor::cmd_util::GetArg(m_Parser, m_hB, Prop); xeditor::cmd_util::GetArg(m_Parser, m_hC, From);
            if (xanimation::Scan(From.c_str(), "%f %f %f", &F[0], &F[1], &F[2]) != 3) return "InteractionAccept: -From wants \"x z yaw\"";
            return S.InteractionAccept(Name, Prop, F[0], F[1], F[2]);
        }
        case kind::interaction_validate:
        {
            std::string Prop, From; float F[3]{};
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Prop); xeditor::cmd_util::GetArg(m_Parser, m_hB, From);
            if (xanimation::Scan(From.c_str(), "%f %f %f", &F[0], &F[1], &F[2]) != 3) return "InteractionValidate: -From wants \"x z yaw\"";
            return S.InteractionValidate(Prop, F[0], F[1], F[2]);
        }
        case kind::anchor_move:
        {
            std::string Prop, Anchor, Pos; xmath::fvec3 P;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Prop); xeditor::cmd_util::GetArg(m_Parser, m_hB, Anchor); xeditor::cmd_util::GetArg(m_Parser, m_hC, Pos);
            if (xanimation::Scan(Pos.c_str(), "%f %f %f", &P.m_X, &P.m_Y, &P.m_Z) != 3) return "AnchorMove: -Pos \"x y z\"";
            return S.AnchorMove(Prop, Anchor, P);
        }
        case kind::primitive_approach:
        {
            std::string Prop, From, Secs, Seed = "1", Prompt = "A person walks over and stops."; float F[3]{}; float Sec = -1; int iSeed = 1;
            xeditor::cmd_util::GetArg(m_Parser, m_hA, Prop); xeditor::cmd_util::GetArg(m_Parser, m_hB, From);
            if (xanimation::Scan(From.c_str(), "%f %f %f", &F[0], &F[1], &F[2]) != 3) return "PrimitiveApproach: -From wants \"x z yaw\"";
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, Secs)) std::from_chars(Secs.data(), Secs.data() + Secs.size(), Sec);
            xeditor::cmd_util::GetArg(m_Parser, m_hD, Seed); std::from_chars(Seed.data(), Seed.data() + Seed.size(), iSeed); xeditor::cmd_util::GetArg(m_Parser, m_hE, Prompt);
            std::vector<std::array<float, 4>> Route; std::vector<int> Seeds;
            if (std::string Rf; xeditor::cmd_util::GetArg(m_Parser, m_hF, Rf)) { std::ifstream In(Rf); std::array<float, 4> Row{}; while (In >> Row[0] >> Row[1] >> Row[2] >> Row[3]) Route.push_back(Row); if (Route.size() < 2) return "PrimitiveApproach: -Route wants a file of 2+ rows \"t x z yaw\": " + Rf; }
            if (std::string Ss; xeditor::cmd_util::GetArg(m_Parser, m_hG, Ss)) { std::istringstream In(Ss); int v; while (In >> v) Seeds.push_back(v); if (Seeds.empty() || Seeds.size() > 6) return "PrimitiveApproach: -Seeds wants 1 to 6 numbers"; }
            return S.PrimitiveApproach(Prop, F[0], F[1], F[2], Sec, iSeed, Prompt, Route.empty() ? nullptr : &Route, Seeds.empty() ? nullptr : &Seeds);
        }
        case kind::kimodo_settings:
        {
            std::string V;
            if (xeditor::cmd_util::GetArg(m_Parser, m_hA, V)) { int n = 0; std::from_chars(V.data(), V.data() + V.size(), n); if (n < 0 || n > 1000) return "KimodoSettings: -Steps wants 0 (default) to 1000"; S.m_K.m_Steps = n; }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hB, V)) { float t = 0, c = 0; if (xanimation::Scan(V.c_str(), "%f %f", &t, &c) != 2 || t < 0 || c < 0) return "KimodoSettings: -Guidance wants \"text constraint\" (two numbers, 0 0 = default)"; S.m_K.m_CfgText = t; S.m_K.m_CfgConstraint = c; }
            if (xeditor::cmd_util::GetArg(m_Parser, m_hC, V)) S.m_K.m_bNoPost = V == "1";
            S.m_K.ApplySettings();
            return S.m_K.SettingsText();
        }
        case kind::kimodo_info:
        {
            auto* pDesc = S.Desc();
            std::string Text = std::format("running: {}\npreview: {}\n", S.m_K.m_Job.m_bRunning ? "yes" : "no", S.m_K.m_bPreview ? "yes" : "no");
            if (S.m_K.m_bPreview)
            {
                Text += std::format("preview frames: {}  prompt: \"{}\"  seed: {}  name: {}\n", S.m_K.m_Preview.m_nFrames, S.m_K.m_PromptUsed, S.m_K.m_SeedUsed, S.m_K.m_Name);
                Text += S.m_K.m_Baked.empty() ? std::format("preview on: Kimodo's skeleton ({})\n", S.m_K.m_RetargetError)
                                              : std::format("preview on: {}\n", S.m_K.m_bShowSource ? "Kimodo's skeleton (Show Kimodo's skeleton is on)" : "this package's skeleton (retargeted)");
            }
            if (!S.m_K.m_VideoTex.empty()) Text += std::format("video frames shown beside the preview: {} ({}x{})\n", S.m_K.m_VideoTex.size(), S.m_K.m_VideoW, S.m_K.m_VideoH);
            Text += std::format("status: {}{}\n", S.m_K.m_bStatusError ? "ERROR " : "", S.m_K.m_Status);
            if (auto* pWhy = S.KimodoWhyNot()) Text += std::format("not ready: {}\n", pWhy);
            if (pDesc) Text += std::format("retarget: {:016X}  folder: {}\n", pDesc->m_Kimodo.m_Retarget.m_Instance.m_Value, xstrtool::To(pDesc->m_Kimodo.m_Folder));
            const auto Exe = kimodo::FindExe();
            Text += std::format("xkimodo: {}\n", Exe.empty() ? std::string("NOT FOUND") : xstrtool::To(Exe));
            return Text;
        }
        }
        return {};
    }

    inline const char* anim_actions::WhyNoPlayPause() const noexcept { return m_pS->SelectedClip() ? nullptr : "select a clip first"; }
    inline void anim_actions::PlayPause() noexcept { m_pS->TogglePlay(); }
    inline const char* anim_actions::WhyNoRegenerate() const noexcept { int iL; double A, B; return m_pS->IbSpan(iL, A, B); }
    inline void anim_actions::RegenerateBetweenKeys() noexcept { int iL; double A, B; if (m_pS->IbSpan(iL, A, B)) return; const int s0 = m_pS->m_IbNextSeed; m_pS->m_IbNextSeed += 3; xeditor::Run(m_pS->m_Undo, std::format("KimodoInbetween -Layer {} -From {:.4f} -To {:.4f} -Seeds \"{} {} {}\"", iL, A, B, s0, s0 + 1, s0 + 2)); }
    inline const char* anim_actions::WhyNoUse1() const noexcept { return m_pS->IbWhyNoUse(0); }
    inline const char* anim_actions::WhyNoUse2() const noexcept { return m_pS->IbWhyNoUse(1); }
    inline const char* anim_actions::WhyNoUse3() const noexcept { return m_pS->IbWhyNoUse(2); }
    inline void anim_actions::Use1() noexcept { if (!m_pS->IbWhyNoUse(0)) xeditor::Run(m_pS->m_Undo, "KimodoInbetweenAccept -Candidate 0"); }
    inline void anim_actions::Use2() noexcept { if (!m_pS->IbWhyNoUse(1)) xeditor::Run(m_pS->m_Undo, "KimodoInbetweenAccept -Candidate 1"); }
    inline void anim_actions::Use3() noexcept { if (!m_pS->IbWhyNoUse(2)) xeditor::Run(m_pS->m_Undo, "KimodoInbetweenAccept -Candidate 2"); }

    inline const xeditor::auto_register_resource_editor g_Registration
    { xrsc::anim_package_type_guid_v
    , [](xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) -> std::unique_ptr<xeditor::resource_editor>
      { return std::make_unique<session>(Guid, LibraryGuid, pDevice); }
    };
}

#endif // XANIM_PACKAGE_EDITOR_H
