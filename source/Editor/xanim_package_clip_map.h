#ifndef XANIM_PACKAGE_CLIP_MAP_H
#define XANIM_PACKAGE_CLIP_MAP_H
#pragma once
// THE CLIP MAP, drawn (xLION_Docs areas/animation/plans/playable_character_ux_2026-12-24.md): the package seen from above its character. Forward is up; each clip
// is a small figure at the way it goes and how fast, one ring per gait; a place the set has no clip for is a dashed circle, one served by the other side's
// clip mirrored is dim. The icons on top pick what is shown: loops, starts, stops, pivots, turns, changes of speed, stands, jumps, climbs, aiming poses, actions. Nothing is typed and nothing
// is named: the places come from the clips' motion (xAnimation's clip map, the one the game plays from), for any skeleton with legs.
#include "dependencies/xAnimation/source/adapters/xanimation_package_map.h"
#include "dependencies/xAnimation/source/adapters/xanimation_live_clips.h"
#include "dependencies/xeditor/include/xeditor/hint.h"
#include "imgui.h"
#include <array>
#include <format>
#include <string>
#include <span>
#include <vector>

namespace xanim_package_editor
{
    struct clip_map_view
    {
        using kind = xanimation::clip_kind;
        static constexpr std::array<kind, 11> s_Kinds{ kind::MOVE, kind::START, kind::STOP, kind::PIVOT, kind::TURN, kind::CHANGE, kind::STAND, kind::JUMP, kind::CLIMB, kind::AIM, kind::ACTION };
        static const char* Name(kind K) noexcept { constexpr const char* p[]{ "Actions", "Stands", "Loops", "Starts", "Stops", "Pivots", "Turns", "Speed changes", "Jumps", "Climbs", "Aiming" }; return p[int(K)]; }
        static const char* Help(kind K) noexcept
        {
            constexpr const char* p[]{ "Played when asked for: a blow, a roll, a wave.", "Standing still.", "Going on at one speed.", "From a stand into a gait.", "From a gait to a stand.",
                                       "Turning round without stopping.", "Turning on the spot.", "From one gait to another.",
                                       "Off the floor: taking off, falling, landing. The game picks one by how the character leaves the floor and comes down.", "Onto something or over it. The game picks one by what is in front of the character.",
                                       "Still poses that point one way each. The game mixes them to point at a target." };
            return p[int(K)];
        }

        struct place { ImVec2 m_At{}; float m_Size = 0; std::vector<int> m_Clips; int m_Gait = -1; float m_Way = 0; bool m_bMirrored = false; };      // (what is drawn at one place: the clips there, the top one first; none: a gap)

        xanimation::skeleton_data               m_SD;
        std::vector<xanimation::matching_clip>  m_Clips;
        xanimation::clip_map                    m_Map;
        std::vector<char>                       m_Mirrors;
        std::vector<std::string>                m_Names;
        std::vector<int>                        m_Bones;            // the ones the figure is drawn with: under the hips, not the short ones
        std::vector<signed char>                m_Side;             // per bone: 1 left, -1 right, 0 middle
        float                                   m_Figure = 1;       // the figure's size at rest, units
        std::array<int, 11>                     m_Count{}, m_Gaps{};
        struct lofty { float m_Low = 0, m_High = 0, m_Top = 0, m_Far = 0; bool m_bTall = false; xanimation::air_clip m_Air; xanimation::traversal_clip m_Over; };      // how far up, down and along a jump or a climb takes its character, and what the game reads from it
        std::vector<lofty>                      m_Lofty;            // per clip (only those are filled in)
        xanimation::aim_space                   m_Aim;              // where each aiming pose points
        bool                                    m_bHasLow = false;
        kind                                    m_Show = kind::MOVE;
        bool                                    m_bLow = false;
        int                                     m_iShown = -1;      // the selected clip the map was last turned to
        int                                     m_iPress = -1;      // the clip under the mouse as its button went down: what a drag takes
        bool                                    m_bUnread = false, m_bRead = false;     // nobody has said what the clips are; the wand was pressed (the panel reads them, then clears this)
        int                                     m_iMoved = -1;      // a clip was dropped on a picture (the panel makes it that, then clears this)
        kind                                    m_MovedTo = kind::MOVE;
        std::vector<place>                      m_Places;           // as drawn last (the ClipMap command tells them)

        const void                             *m_pPkg = nullptr, *m_pPkgClips = nullptr;     // what the clips below read from: a package loaded again (a compile) is another one

        bool Built() const noexcept { return !m_Clips.empty(); }
        bool Built(const xanim_package::anim_package& Pkg) const noexcept { return Built() && m_pPkg == &Pkg && m_pPkgClips == Pkg.m_pClips && m_Clips.size() == Pkg.m_nClips; }
        void Clear() noexcept { m_Clips.clear(); m_Map = {}; m_Places.clear(); m_iShown = -1; }
        bool Mirrors(int c) const noexcept { return c >= 0 && c < int(m_Mirrors.size()) && m_Mirrors[std::size_t(c)]; }

        // Names: the compiled clips' names, by index. Uses: what each is marked as now (a change shows at once, before it is compiled)
        void Build(const xanim_package::anim_package& Pkg, const xskeleton::skeleton& Skel, std::vector<std::string> Names, const std::vector<xanimation::clip_use>& Uses)
        {
            Clear(); m_pPkg = &Pkg; m_pPkgClips = Pkg.m_pClips; m_SD = xanimation::MakeSkeleton(Skel); m_Names = std::move(Names); m_Names.resize(Pkg.m_nClips); m_Mirrors.assign(Pkg.m_nClips, 0);
            for (int c = 0; c < int(Pkg.m_nClips); ++c) { m_Clips.push_back(xanimation::PackageClip(m_SD, Pkg, c, Uses[std::size_t(c)])); m_Mirrors[std::size_t(c)] = xanimation::isMirrorable(m_SD, Pkg, c); }
            m_Map = xanimation::MapPackage(m_SD, m_Clips); if (xanimation::StandsSideOn(m_SD, m_Clips, m_Map) != 0) m_Mirrors.assign(Pkg.m_nClips, 0); m_Lofty.assign(Pkg.m_nClips, {}); m_Aim = {};
            const auto Limbs = xanimation::FindClimbLimbs(m_SD, Skel.getRoles()); float HipsUp = 1; { xanimation::details::rigid_worlds Wr; xanimation::details::Worlds(m_SD.view(), m_SD.m_Rest, Wr); if (m_SD.m_Warp.valid()) HipsUp = std::max(1e-3f, Wr.m_P[std::size_t(m_SD.m_Warp.m_Hips)].m_Y); }
            std::vector<int> Aims;
            for (auto& S : m_Map.m_Spots) if (S.m_Clip >= 0 && !Uses[std::size_t(S.m_Clip)].m_bAction && xanimation::isIdleVariation(S, m_Clips[std::size_t(S.m_Clip)].m_Length, m_Clips[std::size_t(S.m_Clip)].m_bLoop, m_Map.gait(0))) S.m_Kind = kind::STAND;      // (what he does while he stands)
            for (auto& S : m_Map.m_Spots) if (S.m_Kind == kind::ACTION && S.m_Clip >= 0)      // (the actions the game finds a use for by itself)
            {
                const int c = S.m_Clip; const auto Is = Uses[std::size_t(c)].m_Request; if (Is == xanimation::clip_request::AIM) { S.m_Kind = kind::AIM; Aims.push_back(c); } if (Is != xanimation::clip_request::JUMP && Is != xanimation::clip_request::CLIMB) continue;
                S.m_Kind = Is == xanimation::clip_request::JUMP ? kind::JUMP : kind::CLIMB; auto& L = m_Lofty[std::size_t(c)]; const auto& C = Pkg.getClips()[std::size_t(c)]; L.m_bTall = C.m_RootMotionMode == xanim_package::root_motion_mode::XYZ; if (!L.m_bTall) continue;
                for (const auto& P : Pkg.getClipRootMotion(c)) { L.m_Low = std::min(L.m_Low, P.m_Y); L.m_High = std::max(L.m_High, P.m_Y); L.m_Far = std::max(L.m_Far, std::hypot(P.m_X, P.m_Z)); }
                if (S.m_Kind == kind::JUMP) L.m_Air = xanimation::PackageAir(m_SD, Pkg, c, HipsUp); else L.m_Over = xanimation::PackageTraversal(m_SD, Limbs, Pkg, c);
                L.m_Top = std::max(L.m_High, L.m_Over.valid() ? L.m_Over.m_Height : 0.0f);      // (the room it needs: a root that stays on the floor leaves the height to the pose)
                if (m_SD.m_Warp.valid()) for (int i = 0; i <= 12; ++i) { const float t = float(i) / 12 * Seconds(Pkg, c) * 0.999f; xanimation::pose P, Scr; if (!xanimation::SampleClip(m_SD, Pkg, c, t, false, P, Scr)) break; xanimation::details::rigid_worlds Wp; xanimation::details::Worlds(m_SD.view(), P, Wp); L.m_Top = std::max(L.m_Top, xanimation::RootMotionAt(Pkg, c, t).m_Y + Wp.m_P[std::size_t(m_SD.m_Warp.m_Hips)].m_Y - HipsUp); }
            }
            if (Aims.size() >= 2 && m_SD.m_LookAt.valid())
            {
                std::vector<xanimation::pose> Ps(Aims.size()); xanimation::pose Scr; bool bOk = true; for (std::size_t i = 0; i < Aims.size(); ++i) bOk &= xanimation::SampleClip(m_SD, Pkg, Aims[i], 0, false, Ps[i], Scr);
                if (bOk) m_Aim = xanimation::MeasureAimSpace(m_SD.view(), Aims, Ps, Limbs.m_Hands, m_SD.m_LookAt.m_Head, m_SD.m_LookAt.m_Forward);
            }
            m_Count = {}; m_Gaps = {}; m_bHasLow = false;
            for (const auto& S : m_Map.m_Spots) { ++m_Count[std::size_t(S.m_Kind)]; m_bHasLow |= S.m_Kind == kind::MOVE && m_Map.isLow(S); }
            for (const kind K : s_Kinds) for (const bool bLow : { false, true }) for (const auto& C : Cells(K, bLow)) m_Gaps[std::size_t(K)] += C.m_Clip < 0;
            if (!m_Count[std::size_t(m_Show)]) m_Show = m_Count[std::size_t(kind::MOVE)] ? kind::MOVE : kind::ACTION;
            m_bLow &= m_bHasLow;

            // the figure: every bone under the hips long enough to be seen
            const auto& Par = m_SD.m_Parent; const int N = int(Par.size()), Hips = std::max(0, m_SD.m_Warp.m_Hips);
            xanimation::details::rigid_worlds W; xanimation::details::Worlds(m_SD.view(), m_SD.m_Rest, W);
            std::vector<char> Under(std::size_t(N), 0); m_Bones.clear(); m_Side.assign(std::size_t(N), 0);
            float Top = 0, Front = -1e9f, Back = 1e9f;
            for (int i = 0; i < N; ++i) if (Under[std::size_t(i)] = i == Hips || (Par[std::size_t(i)] >= 0 && Under[std::size_t(Par[std::size_t(i)])]))
            {
                const auto& P = W.m_P[std::size_t(i)]; Top = std::max(Top, P.m_Y); Front = std::max(Front, P.m_Z); Back = std::min(Back, P.m_Z);
            }
            m_Figure = std::max({ 1e-3f, Top * 1.08f, (Front - Back) * 0.9f });
            for (int i = 0; i < N; ++i) if (Under[std::size_t(i)] && i != Hips)
            {
                const auto &A = W.m_P[std::size_t(i)], &B = W.m_P[std::size_t(Par[std::size_t(i)])];
                if ((A - B).Length() < 0.03f * m_Figure) continue;
                m_Bones.push_back(i); const float x = A.m_X - W.m_P[std::size_t(Hips)].m_X; m_Side[std::size_t(i)] = x > 0.03f * m_Figure ? 1 : x < -0.03f * m_Figure ? -1 : 0;
            }
        }

        std::vector<xanimation::clip_cell> Cells(kind K, bool bLow) const { return Asked(K) ? std::vector<xanimation::clip_cell>{} : xanimation::MapCells(m_Map, K, bLow, [this](int c) { return Mirrors(c); }); }

        static constexpr bool Asked(kind K) noexcept { return K == kind::ACTION || K == kind::JUMP || K == kind::CLIMB || K == kind::AIM; }      // (no way it goes)
        static float Seconds(const xanim_package::anim_package& Pkg, int c) noexcept { const auto& C = Pkg.getClips()[std::size_t(c)]; return float(C.m_nFrames) / float(std::max<int>(1, C.m_FPS)); }

        // A clip's figure standing at At, Size pixels tall: seen from behind and a little above, so that forward is up as on the map
        void Figure(ImDrawList* pD, const xanim_package::anim_package& Pkg, int c, float t, ImVec2 At, float Size, bool bMirrored, float Alpha) const
        {
            thread_local xanimation::pose P; thread_local xanimation::details::rigid_worlds W;
            m_Clips[std::size_t(c)].m_Sample(t, P); if (P.count() != int(m_SD.m_Parent.size())) return;
            xanimation::details::Worlds(m_SD.view(), P, W);
            const float Turn = xanimation::RootTurnAt(Pkg, c, t), ct = std::cos(Turn), st = std::sin(Turn), k = Size / m_Figure;
            const auto Hips = W.m_P[std::size_t(std::max(0, m_SD.m_Warp.m_Hips))];
            const auto Put = [&](int i)
            {
                const auto V = W.m_P[std::size_t(i)]; const float x0 = V.m_X - Hips.m_X, z0 = V.m_Z - Hips.m_Z; float x = x0 * ct + z0 * st; const float z = -x0 * st + z0 * ct;
                if (bMirrored) x = -x;
                constexpr float c1 = 0.8192f, s1 = 0.5736f, c2 = 0.9397f, s2 = 0.3420f;      // (35 deg round, 20 deg above)
                return ImVec2(At.x + k * (-x * c1 + z * s1), At.y - k * (V.m_Y * c2 + (z * c1 + x * s1) * s2));
            };
            const auto Col = [&](ImGuiCol C, float a) { auto V = ImGui::GetStyleColorVec4(C); V.w *= a * Alpha; return ImGui::GetColorU32(V); };
            const float Thick = std::max(1.3f, Size * 0.04f);
            for (const int Pass : { -1, 0, 1 })      // (far side, middle, near side)
                for (const int i : m_Bones) if ((bMirrored ? -m_Side[std::size_t(i)] : m_Side[std::size_t(i)]) == Pass)
                    pD->AddLine(Put(m_SD.m_Parent[std::size_t(i)]), Put(i), Pass < 0 ? Col(ImGuiCol_Text, 0.5f) : Pass > 0 ? Col(ImGuiCol_CheckMark, 1.0f) : Col(ImGuiCol_Text, 0.9f), Thick);
            if (m_SD.m_LookAt.m_Head >= 0) { auto H = Put(m_SD.m_LookAt.m_Head); H.y -= Size * 0.045f; pD->AddCircleFilled(H, Size * 0.065f, Col(ImGuiCol_Text, 0.9f)); }
        }

        static void Arrow(ImDrawList* pD, ImVec2 A, ImVec2 B, ImU32 C, float Thick, float Head) noexcept
        {
            const float dx = B.x - A.x, dy = B.y - A.y, l = std::max(1e-3f, std::hypot(dx, dy)), x = dx / l, y = dy / l;
            pD->AddLine(A, { B.x - x * Head * 0.7f, B.y - y * Head * 0.7f }, C, Thick);
            pD->AddTriangleFilled(B, { B.x - x * Head - y * Head * 0.6f, B.y - y * Head + x * Head * 0.6f }, { B.x - x * Head + y * Head * 0.6f, B.y - y * Head - x * Head * 0.6f }, C);
        }
        static void ArcArrow(ImDrawList* pD, ImVec2 O, float R, float A0, float A1, ImU32 C, float Thick, float Head) noexcept      // (angles as ImGui's: 0 to the right, clockwise)
        {
            pD->PathArcTo(O, R, A0, A1, 20); pD->PathStroke(C, 0, Thick);
            const float s = A1 > A0 ? 1.0f : -1.0f; const ImVec2 E{ O.x + R * std::cos(A1), O.y + R * std::sin(A1) }, T{ -std::sin(A1) * s, std::cos(A1) * s }, N{ std::cos(A1), std::sin(A1) };
            pD->AddTriangleFilled({ E.x + T.x * Head, E.y + T.y * Head }, { E.x + N.x * Head * 0.6f, E.y + N.y * Head * 0.6f }, { E.x - N.x * Head * 0.6f, E.y - N.y * Head * 0.6f }, C);
        }
        static void Dashed(ImDrawList* pD, ImVec2 O, float R, ImU32 C, float Thick) noexcept
        {
            constexpr int n = 10; for (int i = 0; i < n; ++i) { const float a = 6.2831853f * float(i) / n; pD->PathArcTo(O, R, a, a + 0.36f, 4); pD->PathStroke(C, 0, Thick); }
        }
        static void Icon(ImDrawList* pD, kind K, ImVec2 O, float R, ImU32 C) noexcept
        {
            const float T = std::max(1.5f, R * 0.18f), H = R * 0.62f; constexpr float Pi = 3.14159265f;
            switch (K)
            {
            case kind::MOVE:   ArcArrow(pD, O, R * 0.8f, -0.4f * Pi, 1.25f * Pi, C, T, H); break;
            case kind::START:  pD->AddCircleFilled({ O.x, O.y + R * 0.7f }, R * 0.28f, C); Arrow(pD, { O.x, O.y + R * 0.7f }, { O.x, O.y - R }, C, T, H); break;
            case kind::STOP:   Arrow(pD, { O.x, O.y + R }, { O.x, O.y - R * 0.55f }, C, T, H); pD->AddLine({ O.x - R * 0.7f, O.y - R * 0.8f }, { O.x + R * 0.7f, O.y - R * 0.8f }, C, T); break;
            case kind::PIVOT:  pD->AddLine({ O.x + R * 0.5f, O.y + R * 0.9f }, { O.x + R * 0.5f, O.y - R * 0.3f }, C, T); pD->PathArcTo({ O.x, O.y - R * 0.3f }, R * 0.5f, 0, -Pi, 14); pD->PathStroke(C, 0, T);
                               Arrow(pD, { O.x - R * 0.5f, O.y - R * 0.3f }, { O.x - R * 0.5f, O.y + R * 0.9f }, C, T, H); break;
            case kind::TURN:   pD->AddCircleFilled(O, R * 0.28f, C); ArcArrow(pD, O, R * 0.8f, 0.0f, -0.85f * Pi, C, T, H); break;
            case kind::CHANGE: for (int i = 0; i < 2; ++i) { const float y = O.y + R * (i ? -0.55f : 0.55f), w = R * (i ? 0.85f : 0.45f); pD->PathLineTo({ O.x - w, y + w * 0.6f }); pD->PathLineTo({ O.x, y - w * 0.2f }); pD->PathLineTo({ O.x + w, y + w * 0.6f }); pD->PathStroke(C, 0, T); } break;
            case kind::STAND:  pD->AddCircleFilled({ O.x, O.y - R * 0.65f }, R * 0.26f, C); pD->AddLine({ O.x, O.y - R * 0.4f }, { O.x, O.y + R * 0.8f }, C, T * 1.6f); pD->AddLine({ O.x - R * 0.6f, O.y + R * 0.9f }, { O.x + R * 0.6f, O.y + R * 0.9f }, C, T); break;
            case kind::ACTION: { ImVec2 P[10]; for (int i = 0; i < 10; ++i) { const float a = -0.5f * Pi + Pi * float(i) / 5, r = R * (i & 1 ? 0.45f : 1.0f); P[i] = { O.x + r * std::cos(a), O.y + r * std::sin(a) }; } pD->AddConcavePolyFilled(P, 10, C); } break;
            case kind::JUMP:   pD->AddLine({ O.x - R, O.y + R * 0.85f }, { O.x + R, O.y + R * 0.85f }, C, T); pD->PathArcTo({ O.x, O.y + R * 0.45f }, R * 0.75f, -Pi, -0.12f * Pi, 16); pD->PathStroke(C, 0, T); pD->AddTriangleFilled({ O.x + R * 0.75f, O.y + R * 0.6f }, { O.x + R * 0.38f, O.y + R * 0.12f }, { O.x + R * 1.05f, O.y + R * 0.02f }, C); break;
            case kind::CLIMB:  pD->AddRectFilled({ O.x, O.y - R * 0.05f }, { O.x + R, O.y + R * 0.9f }, C, R * 0.12f); pD->PathLineTo({ O.x - R * 0.6f, O.y + R * 0.9f }); pD->PathLineTo({ O.x - R * 0.6f, O.y - R * 0.55f }); pD->PathStroke(C, 0, T); Arrow(pD, { O.x - R * 0.6f, O.y - R * 0.55f }, { O.x + R * 0.65f, O.y - R * 0.55f }, C, T, H); break;
            case kind::AIM:    pD->AddCircle(O, R * 0.68f, C, 24, T); for (int i = 0; i < 4; ++i) { const float a = 0.5f * Pi * float(i), x = std::cos(a), y = std::sin(a); pD->AddLine({ O.x + x * R * 0.42f, O.y + y * R * 0.42f }, { O.x + x * R, O.y + y * R }, C, T); } break;
            }
        }

        // A button that is only its picture; true: pressed
        template<class F> static bool PictureButton(const char* pId, float Size, bool bOn, F&& Paint)
        {
            const ImVec2 P = ImGui::GetCursorScreenPos(); const bool bPressed = ImGui::InvisibleButton(pId, { Size, Size }); auto* pD = ImGui::GetWindowDrawList();
            if (bOn || ImGui::IsItemHovered()) pD->AddRectFilled(P, { P.x + Size, P.y + Size }, ImGui::GetColorU32(bOn ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered), 5);
            Paint(pD, ImVec2(P.x + 0.5f * Size, P.y + 0.5f * Size));
            return bPressed;
        }

        // A loop that goes round a curve: beside the straight one, the farther the tighter, with its path drawn
        static bool Curves(const xanimation::clip_spot& S) noexcept { return S.m_Kind == kind::MOVE && std::fabs(S.m_Turn) > 0.35f; }
        static float Round(const xanim_package::anim_package& Pkg, const xanimation::clip_spot& S) noexcept { return Curves(S) ? S.m_Turn / std::max(0.05f, Seconds(Pkg, S.m_Clip)) : 0.0f; }      // (radians a second)
        static float WayOf(const xanim_package::anim_package& Pkg, const xanimation::clip_spot& S) noexcept { return Curves(S) ? std::clamp(0.25f * Round(Pkg, S), -0.6f, 0.6f) : xanimation::clip_map::Way(S); }
        static std::string WayText(float Way)
        {
            constexpr const char* p[]{ "forward", "forward and to the left", "to the left", "back and to the left", "back", "back and to the right", "to the right", "forward and to the right" };
            return p[int(std::lround(Way / 0.7853982f)) & 7];
        }
        std::string Describe(int c, const xanim_package::anim_package& Pkg) const
        {
            const auto& S = m_Map.m_Spots[std::size_t(c)]; const float L = Seconds(Pkg, c); const int Deg = int(std::lround(std::fabs(xanimation::clip_map::Way(S)) * 57.29578f)); const char* pSide = xanimation::clip_map::Way(S) > 0 ? "left" : "right";
            switch (S.m_Kind)
            {
            case kind::MOVE:   if (Curves(S)) return std::format("Goes round to the {} at {:.2f} m/s, {} degrees a second; {:.2f} s, again and again", S.m_Turn > 0 ? "left" : "right", S.m_Speed, int(std::lround(std::fabs(S.m_Turn) * 57.29578f / std::max(0.05f, L))), L);
                               return std::format("Goes {} at {:.2f} m/s; {:.2f} s, again and again", WayText(S.m_Dir), S.m_Speed, L);
            case kind::START:  return std::format("From a stand, {} to {:.2f} m/s in {:.2f} s", WayText(xanimation::clip_map::Way(S)), S.m_Out, L);
            case kind::STOP:   return std::format("From {:.2f} m/s, going {}, to a stand in {:.2f} s", S.m_In, WayText(S.m_DirIn), L);
            case kind::PIVOT:  return std::format("Turns {} degrees to the {} at {:.2f} m/s in {:.2f} s", Deg, pSide, S.m_Speed, L);
            case kind::TURN:   return std::format("Turns {} degrees to the {} on the spot in {:.2f} s", Deg, pSide, L);
            case kind::CHANGE: return std::format("From {:.2f} to {:.2f} m/s in {:.2f} s", S.m_In, S.m_Out, L);
            case kind::STAND:  return m_Clips[std::size_t(c)].m_bLoop ? std::format("Stands; {:.2f} s, again and again", L) : std::format("Does this now and then while standing; {:.2f} s", L);
            case kind::JUMP:
            {
                const auto& A = m_Lofty[std::size_t(c)].m_Air; if (!m_Lofty[std::size_t(c)].m_bTall) return "Compile the package to measure it"; if (!A.valid()) return m_Lofty[std::size_t(c)].m_High > 0.1f * m_Figure && m_Lofty[std::size_t(c)].m_Low > -0.1f * m_Figure ? "It ends on its way up: the game does not use it yet" : "Nothing in it leaves the floor or comes down on it: the game does not use it";
                const float V = std::hypot(A.m_VelLeave.m_X, A.m_VelLeave.m_Z), On = std::hypot(A.m_VelOut.m_X, A.m_VelOut.m_Z); const std::string Lands = On > 0.3f ? std::format("goes on at {:.1f} m/s", On) : std::string("stands");
                if (A.m_bRises) return std::format("Jumps {:.2f} m up at {:.1f} m/s{}; {:.2f} s", A.m_Rise, V, A.m_bLands ? ", lands and " + Lands : "", L);
                if (A.m_bDrops) return std::format("Goes off an edge at {:.1f} m/s{}; {:.2f} s", V, A.m_bLands ? ", lands and " + Lands : "", L);
                return A.m_bFalls ? std::format("Falls; {:.2f} s{}", L, A.m_bLoop ? ", again and again" : "") : std::format("Lands and {}; {:.2f} s", Lands, L);
            }
            case kind::CLIMB:
            {
                const auto& T = m_Lofty[std::size_t(c)].m_Over; if (!m_Lofty[std::size_t(c)].m_bTall) return "Compile the package to measure it"; if (!T.valid()) return "No hand or foot of it finds an edge: the game does not use it";
                return std::format("Goes {} something {:.2f} m high{}, coming at {:.1f} m/s; {:.2f} s", T.m_bOnto ? "onto" : "over", T.m_Height, T.m_bFalls ? " with a drop behind it" : "", T.m_Speed, L);
            }
            case kind::AIM:
                for (const auto& A : m_Aim.m_Poses) if (A.m_Clip == c)
                {
                    const int y = int(std::lround(A.m_Yaw * 57.29578f)), p = int(std::lround(A.m_Pitch * 57.29578f)); std::string T = "Points"; if (std::abs(y) < 4 && std::abs(p) < 4) return "Points straight ahead";
                    if (std::abs(y) >= 4) T += std::format(" {} degrees to the {}", std::abs(y), y > 0 ? "left" : "right"); if (std::abs(p) >= 4) T += std::format("{} {} degrees {}", std::abs(y) >= 4 ? "," : "", std::abs(p), p > 0 ? "up" : "down"); return T;
                }
                return "The game needs two of these at least";
            default:           return std::format("{:.2f} s", L);
            }
        }

        // Draws the panel. iPlaying: the compiled clip the editor plays (-1: none), at PlayTime. Returns the clip that was clicked, or -1
        // The round map's place in the panel: a ring per gait, forward up, + is the left
        struct rings
        {
            ImVec2 m_O{}; float m_Step = 1, m_Fig = 20; int m_n = 1; bool m_bRound = true; const std::vector<float>* m_pGaits = nullptr;
            ImVec2 At(float Way, float R) const noexcept { return { m_O.x - R * std::sin(Way), m_O.y - R * std::cos(Way) }; }
            float  Radius(float Speed) const noexcept      // (a ring per gait, evenly: between them by the speed)
            {
                if (!m_bRound || m_pGaits->empty()) return m_Step;
                float R = 0, V0 = 0; for (const float g : *m_pGaits) { if (Speed <= g) return R + m_Step * (Speed - V0) / std::max(1e-4f, g - V0); R += m_Step; V0 = g; }
                return R + m_Step * std::min(0.4f, (Speed - V0) / V0);
            }
        };
        rings Rings(ImDrawList* pD, ImVec2 P0, ImVec2 Room, bool bRound) const
        {
            const auto Col = [](ImGuiCol C, float a) { return ImGui::GetColorU32(C, a); };
            rings G; G.m_bRound = bRound; G.m_pGaits = &m_Map.m_Gaits; G.m_n = bRound ? std::max(1, int(m_Map.m_Gaits.size())) : 1;
            G.m_Step = (0.5f * std::min(Room.x, Room.y) - 4) / (float(G.m_n) + 0.55f); G.m_Fig = std::clamp(G.m_Step * 0.8f, 18.0f, 78.0f); G.m_O = { P0.x + 0.5f * Room.x, P0.y + 0.5f * Room.y + 0.2f * G.m_Fig };
            for (int g = 1; g <= G.m_n; ++g) pD->AddCircle(G.m_O, G.m_Step * float(g), Col(ImGuiCol_Text, 0.16f), 96, 1.5f);
            for (int k = 0; k < 8; ++k) pD->AddLine(G.At(float(k) * 0.7853982f, G.m_Step * 0.45f), G.At(float(k) * 0.7853982f, G.m_Step * float(G.m_n)), Col(ImGuiCol_Text, 0.07f));
            {   const ImVec2 T = G.At(0, G.m_Step * float(G.m_n) + G.m_Fig * 0.95f); const float h = 7; if (T.y > P0.y + 2) pD->AddTriangleFilled({ T.x, T.y - h }, { T.x - h, T.y + h * 0.5f }, { T.x + h, T.y + h * 0.5f }, Col(ImGuiCol_Text, 0.5f)); }      // (forward)
            return G;
        }
        // The speed of each ring, last: over the figures that stand on it, on a little of the window's own colour (under them a walk's 0.7 m/s could not be read)
        void RingSpeeds(ImDrawList* pD, const rings& G) const
        {
            if (!G.m_bRound) return;
            for (int g = 0; g < int(m_Map.m_Gaits.size()); ++g)
            {
                const auto Txt = std::format("{:.1f} m/s", m_Map.m_Gaits[std::size_t(g)]); const float Px = ImGui::GetFontSize() * 0.75f, W = ImGui::GetFont()->CalcTextSizeA(Px, 1e9f, 0, Txt.c_str()).x; const ImVec2 T = G.At(-0.3927f, G.m_Step * float(g + 1)); pD->AddRectFilled({ T.x - 0.5f * W - 3, T.y - 0.5f * Px - 1 }, { T.x + 0.5f * W + 3, T.y + 0.5f * Px + 1 }, ImGui::GetColorU32(ImGuiCol_WindowBg, 0.75f), 3); pD->AddText(ImGui::GetFont(), Px, { T.x - 0.5f * W, T.y - 0.5f * Px }, ImGui::GetColorU32(ImGuiCol_Text, 0.75f), Txt.c_str());
            }
        }

        // THE LIVE VIEW: while the game plays, the clip its character is using lights up where it lies, the last ones fade behind it, and a needle shows where
        // the character is asked to go and how fast. Another character: click its dot.
        struct lit { int m_Clip = -1; bool m_bMirrored = false; int m_With = -1; float m_Mix = 0, m_Time = 0; double m_Till = 0; };
        bool                m_bFollow = true;       // (the live button; choosing a kind of clip leaves it)
        std::uint64_t       m_Follow = 0;           // the character followed; 0: the player, else the first
        std::vector<lit>    m_Lit;                  // the last one is now
        std::string         m_LiveTold;             // the same in words
        const xanimation::live_clip* Followed(std::span<const xanimation::live_clip> Live) const noexcept { for (const auto& L : Live) if (L.m_Entity == m_Follow) return &L; return Live.empty() ? nullptr : &Live.front(); }

        void DrawLive(const xanim_package::anim_package& Pkg, std::span<const xanimation::live_clip> Live)
        {
            constexpr double Fade = 0.7; const double Now = ImGui::GetTime(); const auto& L = *Followed(Live); if (L.m_Clip < 0 || L.m_Clip >= int(m_Clips.size())) return;
            if (m_Lit.empty() || m_Lit.back().m_Clip != L.m_Clip || m_Lit.back().m_bMirrored != L.m_bMirrored) m_Lit.push_back({ L.m_Clip, L.m_bMirrored });
            m_Lit.back().m_Time = L.m_Time; m_Lit.back().m_With = L.m_With < int(m_Clips.size()) ? L.m_With : -1; m_Lit.back().m_Mix = L.m_Mix; m_Lit.back().m_Till = Now; std::erase_if(m_Lit, [&](const lit& E) { return Now - E.m_Till > Fade; });
            const auto& S = m_Map.m_Spots[std::size_t(L.m_Clip)]; m_Show = S.m_Kind; if (S.m_Kind == kind::MOVE || S.m_Kind == kind::START || S.m_Kind == kind::STOP) m_bLow = m_bHasLow && m_Map.isLow(S);

            const auto Col = [](ImGuiCol C, float a = 1) { return ImGui::GetColorU32(C, a); };
            ImVec2 Room = ImGui::GetContentRegionAvail(); Room.y -= ImGui::GetTextLineHeightWithSpacing() * 3.2f; const ImVec2 P0 = ImGui::GetCursorScreenPos(); if (Room.x < 60 || Room.y < 60) return;
            ImGui::InvisibleButton("##live", Room); const bool bClick = ImGui::IsItemClicked(); auto* pD = ImGui::GetWindowDrawList(); pD->PushClipRect(P0, { P0.x + Room.x, P0.y + Room.y }, true);
            const auto G = Rings(pD, P0, Room, true);
            const auto PlaceOf = [&](int c, bool bMirrored)
            {
                const auto& Q = m_Map.m_Spots[std::size_t(c)]; if (Q.m_Kind == kind::STAND || Asked(Q.m_Kind)) return G.m_O;
                const float Way = WayOf(Pkg, Q); return G.At(bMirrored ? -Way : Way, Q.m_Kind == kind::TURN ? G.m_Step * 0.55f : G.Radius(Q.m_Speed));
            };
            const auto LitAt = [&](const lit& E)      // (two clips mixed: between them)
            {
                const ImVec2 A = PlaceOf(E.m_Clip, E.m_bMirrored); if (E.m_With < 0) return A; const ImVec2 B = PlaceOf(E.m_With, E.m_bMirrored); return ImVec2(A.x + (B.x - A.x) * E.m_Mix, A.y + (B.y - A.y) * E.m_Mix);
            };
            // the loops, faint: the ground it moves on
            for (const auto& Q : m_Map.m_Spots) if (Q.m_Kind == kind::MOVE && m_Map.isLow(Q) == m_bLow && Q.m_Clip != L.m_Clip) { const ImVec2 P = PlaceOf(Q.m_Clip, false); Figure(pD, Pkg, Q.m_Clip, 0, { P.x, P.y + 0.35f * G.m_Fig }, G.m_Fig * 0.75f, false, 0.16f); }
            // where it is asked to go
            const ImU32 Ask = Col(ImGuiCol_CheckMark); const ImVec2 A = L.m_AskSpeed > 0.05f ? G.At(L.m_AskWay, G.Radius(L.m_AskSpeed)) : G.m_O;
            if (L.m_AskSpeed > 0.05f) pD->AddLine(G.m_O, A, Col(ImGuiCol_CheckMark, 0.55f), 3);
            // the clips, the last ones fading, joined in the order they came
            for (std::size_t i = 0; i < m_Lit.size(); ++i)
            {
                const auto& E = m_Lit[i]; const bool bNow = i + 1 == m_Lit.size(); const float a = bNow ? 1.0f : 0.6f * float(1.0 - (Now - E.m_Till) / Fade); const ImVec2 P = LitAt(E); const kind K = m_Map.m_Spots[std::size_t(E.m_Clip)].m_Kind;
                if (i) pD->AddLine(LitAt(m_Lit[i - 1]), P, Col(ImGuiCol_Text, 0.35f * float(1.0 - (Now - m_Lit[i - 1].m_Till) / Fade)), 2);
                if (bNow) pD->AddCircleFilled(P, G.m_Fig * 0.62f, Col(ImGuiCol_Header, 0.9f), 40);
                const bool bOther = E.m_With >= 0 && E.m_Mix > 0.5f; const float t = bOther ? E.m_Time / std::max(0.05f, Seconds(Pkg, E.m_Clip)) * Seconds(Pkg, E.m_With) : E.m_Time;      // (drawn as the one there is more of)
                Figure(pD, Pkg, bOther ? E.m_With : E.m_Clip, t, { P.x, P.y + 0.5f * G.m_Fig }, G.m_Fig * (bNow ? 1.2f : 1.0f), E.m_bMirrored, a);
                if (bNow && (K == kind::START || K == kind::STOP) && m_Map.m_Spots[std::size_t(E.m_Clip)].m_Speed > 0) { const ImVec2 M{ G.m_O.x + (P.x - G.m_O.x) * 0.35f, G.m_O.y + (P.y - G.m_O.y) * 0.35f }, F{ G.m_O.x + (P.x - G.m_O.x) * 0.72f, G.m_O.y + (P.y - G.m_O.y) * 0.72f }; if (K == kind::START) Arrow(pD, M, F, Ask, 2, 8); else Arrow(pD, F, M, Ask, 2, 8); }
            }
            pD->AddCircleFilled(A, 5, Ask); pD->AddCircle(A, 8, Ask, 24, 1.5f);
            // the others that play from this set
            const ImVec2 Mouse = ImGui::GetIO().MousePos;
            for (const auto& Q : Live) if (Q.m_Entity != L.m_Entity && Q.m_Clip >= 0 && Q.m_Clip < int(m_Clips.size()))
            {
                const ImVec2 P = PlaceOf(Q.m_Clip, Q.m_bMirrored); const bool bHot = std::hypot(P.x - Mouse.x, P.y - Mouse.y) < 9; pD->AddCircleFilled(P, bHot ? 6.0f : 4.0f, Col(ImGuiCol_Text, bHot ? 0.9f : 0.5f));
                if (bHot && bClick) { m_Follow = Q.m_Entity; m_Lit.clear(); break; }
            }
            RingSpeeds(pD, G); pD->PopClipRect();
            m_LiveTold = std::format("{}{}{} at {:.2f} s, asked {:.1f} units/s {}, {} character{}", m_Names[std::size_t(L.m_Clip)], L.m_bMirrored ? " (mirrored)" : "", m_Lit.back().m_With >= 0 ? std::format(" with {:.0f}% of {}", L.m_Mix * 100, m_Names[std::size_t(m_Lit.back().m_With)]) : "", L.m_Time, L.m_AskSpeed, WayText(L.m_AskWay), Live.size(), Live.size() == 1 ? "" : "s");
            if (const auto& E = m_Lit.back(); E.m_With >= 0) Footer(Pkg, L.m_Clip, std::format("{} + {}", m_Names[std::size_t(E.m_Clip)], m_Names[std::size_t(E.m_With)]), std::format("{:.0f}% and {:.0f}%", (1 - E.m_Mix) * 100, E.m_Mix * 100)); else Footer(Pkg, L.m_Clip, "", "");
        }

        // A jump's or a climb's tile: how high it goes over the floor, and what it goes onto or over
        void Loft(ImDrawList* pD, const xanim_package::anim_package& Pkg, int c, float t, ImVec2 P, float Tile) const
        {
            const auto& L = m_Lofty[std::size_t(c)]; const float Tall = L.m_Top - L.m_Low, Span = std::min(Tall, 2.0f * m_Figure), k = Tile * 0.82f / (m_Figure + Span), y0 = P.y + Tile * 0.94f; const bool bFromTop = (L.m_Air.leaves() && !L.m_Air.m_bLands) || L.m_Over.m_bFalls;      // (a long fall: the part next to the floor it knows)
            const auto Up = [&](float y) { return bFromTop ? Span - std::min(L.m_Top - y, Span) : std::min(y - L.m_Low, Span); }; const auto X = [&](float d) { return P.x + Tile * (L.m_Far > 0.3f * m_Figure ? 0.22f + 0.56f * std::clamp(d / L.m_Far, 0.0f, 1.0f) : 0.5f); };
            const auto At = [&](float s) { const auto R = xanimation::RootMotionAt(Pkg, c, s); return ImVec2(X(std::hypot(R.m_X, R.m_Z)), y0 - k * Up(R.m_Y)); }; const ImU32 Faint = ImGui::GetColorU32(ImGuiCol_Text, 0.3f);
            if (const auto& T = L.m_Over; T.valid()) { const float x = X(T.m_HandAhead), y = y0 - k * Up(T.m_Height); if (T.m_bOnto) pD->AddRectFilled({ x, y }, { P.x + Tile, y0 }, Faint); else pD->AddRectFilled({ x - Tile * 0.04f, y }, { x + Tile * 0.04f, y0 }, Faint); if (T.m_bFalls) pD->AddRectFilled({ P.x, y0 - k * Up(0) }, { x - Tile * 0.04f, y0 }, Faint); }
            else if (L.m_Air.leaves() || L.m_Air.m_bLands)      // (the floor it leaves, the floor it comes down on)
            {
                const float End = Seconds(Pkg, c); if (L.m_Air.leaves()) { const ImVec2 A = At(0), B = At(L.m_Air.m_Leave); pD->AddLine({ P.x + 2, A.y }, { std::max(B.x, A.x + Tile * 0.08f), A.y }, Faint, 2); }
                if (L.m_Air.m_bLands) { const ImVec2 A = At(L.m_Air.m_Touch), B = At(End); pD->AddLine({ std::min(A.x, B.x - Tile * 0.08f), B.y }, { P.x + Tile - 2, B.y }, Faint, 2); }
            }
            const float End = Seconds(Pkg, c); constexpr int n = 20; for (int i = 0; i <= n; ++i) pD->PathLineTo(At(End * float(i) / n * 0.999f)); pD->PathStroke(ImGui::GetColorU32(ImGuiCol_CheckMark, 0.45f), 0, 1.5f);
            Figure(pD, Pkg, c, t, At(std::min(t, End * 0.999f)), k * m_Figure, false, 1);
        }

        // The aiming poses where they point: straight ahead in the middle, up above it, + is the left
        int Aiming(const xanim_package::anim_package& Pkg, int iPlaying, ImVec2 P0, ImVec2 Room, std::string& Title, std::string& Body)
        {
            ImGui::InvisibleButton("##aim", Room); const bool bOver = ImGui::IsItemHovered(), bClick = ImGui::IsItemClicked(); if (bClick) m_iPress = -1; else if (m_iPress >= 0) Drag(Pkg, m_iPress);
            auto* pD = ImGui::GetWindowDrawList(); const auto Col = [](ImGuiCol C, float a) { return ImGui::GetColorU32(C, a); }; int Clicked = -1; const auto& A = m_Aim; std::vector<int> Lost; for (const auto& S : m_Map.m_Spots) if (S.m_Kind == kind::AIM && std::ranges::none_of(A.m_Poses, [&](const auto& Q) { return Q.m_Clip == S.m_Clip; })) Lost.push_back(S.m_Clip);
            const float Wide = std::max(0.8f, A.m_MaxYaw - A.m_MinYaw), High = std::max(0.8f, A.m_MaxPitch - A.m_MinPitch), Fig = std::clamp(0.9f * std::min(Room.x / (Wide / 0.785f + 1), Room.y / (High / 0.785f + 1)), 24.0f, 84.0f), kx = (Room.x - 1.2f * Fig) / Wide, ky = (Room.y - 1.3f * Fig) / High;
            const auto At = [&](float Yaw, float Pitch) { return ImVec2(P0.x + 0.6f * Fig + (A.m_MaxYaw - Yaw) * kx, P0.y + 0.65f * Fig + (A.m_MaxPitch - Pitch) * ky); };
            pD->PushClipRect(P0, { P0.x + Room.x, P0.y + Room.y }, true); const ImVec2 O = At(0, 0); pD->AddLine({ P0.x, O.y }, { P0.x + Room.x, O.y }, Col(ImGuiCol_Text, 0.12f), 1.5f); pD->AddLine({ O.x, P0.y }, { O.x, P0.y + Room.y }, Col(ImGuiCol_Text, 0.12f), 1.5f); Icon(pD, kind::AIM, O, Fig * 0.55f, Col(ImGuiCol_Text, 0.12f));
            for (const auto& Q : A.m_Poses)
            {
                const ImVec2 P = At(Q.m_Yaw, Q.m_Pitch); place* pAt = nullptr; for (auto& X : m_Places) if (std::hypot(X.m_At.x - P.x, X.m_At.y - P.y) < 0.2f * Fig) { pAt = &X; break; }
                if (!pAt) pAt = &m_Places.emplace_back(place{ P, Fig, {}, -1, Q.m_Yaw }); pAt->m_Clips.push_back(Q.m_Clip);
            }
            for (std::size_t i = 0; i < Lost.size(); ++i) m_Places.push_back({ { P0.x + Fig * (0.6f + float(i)), P0.y + Room.y - 0.6f * Fig }, Fig, { Lost[i] } });      // (one alone points nowhere yet)
            for (auto& Q : m_Places) if (auto It = std::ranges::find(Q.m_Clips, iPlaying); It != Q.m_Clips.end()) std::rotate(Q.m_Clips.begin(), It, Q.m_Clips.end());
            const ImVec2 Mouse = ImGui::GetIO().MousePos; int iHot = -1; float Best = 0.55f * Fig; if (bOver) for (int i = 0; i < int(m_Places.size()); ++i) if (const float d = std::hypot(m_Places[std::size_t(i)].m_At.x - Mouse.x, m_Places[std::size_t(i)].m_At.y - Mouse.y); d < Best) { Best = d; iHot = i; }
            for (int i = 0; i < int(m_Places.size()); ++i)
            {
                const auto& Q = m_Places[std::size_t(i)]; const int c = Q.m_Clips.front(); const bool bOn = c == iPlaying, bHot = i == iHot; if (bOn || bHot) pD->AddCircleFilled(Q.m_At, Fig * 0.52f, Col(bOn ? ImGuiCol_Header : ImGuiCol_HeaderHovered, bOn ? 1.0f : 0.6f), 40);
                Figure(pD, Pkg, c, 0, { Q.m_At.x, Q.m_At.y + 0.45f * Fig }, bHot ? Fig * 1.15f : Fig, false, 1); if (Q.m_Clips.size() > 1) pD->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.8f, { Q.m_At.x + 0.3f * Fig, Q.m_At.y + 0.2f * Fig }, Col(ImGuiCol_Text, 0.8f), std::to_string(Q.m_Clips.size()).c_str());
            }
            pD->PopClipRect();
            if (iHot >= 0) { const auto& Q = m_Places[std::size_t(iHot)]; const int c = Q.m_Clips[Q.m_Clips.front() == iPlaying && Q.m_Clips.size() > 1 ? 1 : 0]; if (bClick) Clicked = m_iPress = c; Title = m_Names[std::size_t(c)]; Body = Describe(c, Pkg); if (Q.m_Clips.size() > 1) Body += std::format(". One of {} here: click again for the next", Q.m_Clips.size()); }
            return Clicked;
        }

        // The last item can be dragged as a clip, onto the picture of what it is
        void Drag(const xanim_package::anim_package& Pkg, int c) const
        {
            if (c >= int(m_Clips.size()) || !ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoHoldToOpenOthers)) return;
            ImGui::SetDragDropPayload("XANIM_CLIP_MAP_CLIP", &c, sizeof(c)); const float Px = ImGui::GetFontSize() * 4; const ImVec2 P = ImGui::GetCursorScreenPos(); ImGui::Dummy({ Px, Px });
            Figure(ImGui::GetWindowDrawList(), Pkg, c, float(std::fmod(ImGui::GetTime(), double(std::max(0.05f, Seconds(Pkg, c))))), { P.x + 0.5f * Px, P.y + 0.95f * Px }, Px * 0.85f, false, 1);
            ImGui::TextDisabled("Drop it on the picture\nof what it is"); ImGui::EndDragDropSource();
        }

        // Live: the characters of the running game that play from this package now
        int Draw(const xanim_package::anim_package& Pkg, int iPlaying, float PlayTime, std::span<const xanimation::live_clip> Live = {})
        {
            int Clicked = -1; m_Places.clear();
            if (!Built()) return -1;
            const bool bLive = !Live.empty() && m_bFollow; if (Live.empty()) { m_Lit.clear(); m_Follow = 0; } if (!bLive) m_LiveTold.clear();
            const bool bTurned = !bLive && iPlaying != m_iShown;
            if (!bLive && iPlaying != m_iShown && iPlaying >= 0 && iPlaying < int(m_Clips.size()))      // (a clip chosen elsewhere: the map turns to where it is)
            {
                const auto& S = m_Map.m_Spots[std::size_t(iPlaying)]; m_Show = S.m_Kind; if (S.m_Kind != kind::STAND && !Asked(S.m_Kind) && S.m_Kind != kind::TURN) m_bLow = m_bHasLow && m_Map.isLow(S);
            }
            m_iShown = iPlaying;

            const double Now0 = ImGui::GetTime(); const float Btn = ImGui::GetFrameHeight() * 1.35f; const auto Col = [](ImGuiCol C, float a = 1) { return ImGui::GetColorU32(C, a); };
            const ImU32 Warn = ImGui::GetColorU32(ImVec4(0.95f, 0.65f, 0.2f, 1.0f));
            for (const kind K : s_Kinds)
            {
                const int n = m_Count[std::size_t(K)], Gaps = m_Gaps[std::size_t(K)]; if (K == kind::CHANGE && !n && !ImGui::GetDragDropPayload()) continue;
                ImGui::PushID(int(K));
                if (PictureButton("##kind", Btn, K == m_Show, [&](ImDrawList* pD, ImVec2 O) { Icon(pD, K, O, Btn * 0.27f, Col(ImGuiCol_Text, n ? 1.0f : 0.35f)); if (Gaps) pD->AddCircleFilled({ O.x + Btn * 0.36f, O.y - Btn * 0.36f }, Btn * 0.08f, Warn); })) { m_Show = K; m_bFollow = false; }
                if (ImGui::BeginDragDropTarget())      // (a clip dragged here is one of these)
                {
                    if (const auto* pP = ImGui::AcceptDragDropPayload("XANIM_CLIP_MAP_CLIP"); pP && pP->DataSize == int(sizeof(int))) { m_iMoved = *static_cast<const int*>(pP->Data); m_MovedTo = K; }
                    ImGui::EndDragDropTarget();
                }
                if (ImGui::IsItemHovered()) xeditor::hint::Text("%s\n%s\n%d clip%s%s", Name(K), Help(K), n, n == 1 ? "" : "s", Gaps ? std::format("; {} place{} without one", Gaps, Gaps == 1 ? "" : "s").c_str() : "");
                ImGui::PopID(); ImGui::SameLine(0, 2); if (ImGui::GetContentRegionAvail().x < Btn) ImGui::NewLine();      // (a narrow panel: on the next row)
            }
            const bool bGrid = m_Show == kind::STAND || m_Show == kind::ACTION || m_Show == kind::JUMP || m_Show == kind::CLIMB, bRound = !bGrid && m_Show != kind::TURN && m_Show != kind::AIM;
            if (!Live.empty())      // (the game plays: a figure's dot on its rings)
            {
                ImGui::SameLine(0, 14); if (PictureButton("##live", Btn, bLive, [&](ImDrawList* pD, ImVec2 O) { const float r = Btn * 0.3f; const ImU32 C = Col(bLive ? ImGuiCol_CheckMark : ImGuiCol_Text); pD->AddCircle(O, r, C, 24, 1.5f); pD->AddCircleFilled(O, r * (0.4f + 0.15f * float(std::sin(ImGui::GetTime() * 5))), C); })) m_bFollow = !m_bFollow;
                if (ImGui::IsItemHovered()) xeditor::hint::Text(m_bFollow ? "Live\nShowing what the game's character plays. Click to look around the map instead." : "Live\nShow what the game's character plays.");
            }
            if (bLive) { ImGui::NewLine(); DrawLive(Pkg, Live); return -1; }
            if (m_bHasLow && bRound)
            {
                ImGui::SameLine(0, 14); int iLow = -1; for (const auto& S : m_Map.m_Spots) if (iLow < 0 && S.m_Kind == kind::MOVE && m_Map.isLow(S) == !m_bLow) iLow = S.m_Clip;
                if (iLow >= 0 && PictureButton("##low", Btn, false, [&](ImDrawList* pD, ImVec2 O) { Figure(pD, Pkg, iLow, 0, { O.x, O.y + Btn * 0.38f }, Btn * 0.8f, false, 1); })) m_bLow = !m_bLow;
                if (ImGui::IsItemHovered()) xeditor::hint::Text(m_bLow ? "Upright\nShow the clips that go upright." : "Low\nShow the clips that go crouched.");
            }
            ImGui::SameLine(0, 14);      // (the wand: every clip read from its motion; it glows while nobody has said what any of them is)
            if (PictureButton("##read", Btn, m_bUnread, [&](ImDrawList* pD, ImVec2 O)
            {
                const ImU32 C = m_bUnread ? Col(ImGuiCol_CheckMark, 0.6f + 0.4f * float(std::sin(Now0 * 4))) : Col(ImGuiCol_Text); const float r = Btn * 0.3f; pD->AddLine({ O.x - r, O.y + r }, { O.x + r * 0.25f, O.y - r * 0.25f }, C, 2.5f);
                for (const auto& [x, y, s] : { std::array{ 0.55f, -0.55f, 0.45f }, std::array{ -0.35f, -0.65f, 0.25f }, std::array{ 0.75f, 0.25f, 0.25f } }) { const ImVec2 P{ O.x + r * x, O.y + r * y }; pD->AddLine({ P.x - r * s, P.y }, { P.x + r * s, P.y }, C, 1.5f); pD->AddLine({ P.x, P.y - r * s }, { P.x, P.y + r * s }, C, 1.5f); }
            })) m_bRead = true;
            if (ImGui::IsItemHovered()) xeditor::hint::Text("Read the clips\nWhat each one is, from its motion: a loop, a start, a stop, a turn, a jump, a climb, an action.\n%s", m_bUnread ? "Nobody has said it for these yet." : "It replaces what was set by hand; undo brings that back.");
            ImGui::NewLine();

            // (what is under the mouse is told at the bottom of the panel, where it covers nothing)
            ImVec2 Room = ImGui::GetContentRegionAvail(); const float Foot = ImGui::GetTextLineHeightWithSpacing() * 3.2f; Room.y -= Foot; std::string Title, Body; const double Now = ImGui::GetTime();
            const auto TimeOf = [&](int c, bool bLive)      // (the one that plays: as in the view; a loop goes on; another is still until the mouse is on it)
            {
                const float L = Seconds(Pkg, c); if (c == iPlaying) return std::min(PlayTime, L);
                const kind K = m_Map.m_Spots[std::size_t(c)].m_Kind;
                return bLive || K == kind::MOVE ? float(std::fmod(Now, double(std::max(0.05f, L)))) : L * (K == kind::START ? 0.7f : K == kind::STOP ? 0.25f : 0.5f);
            };
            if (bGrid)
            {
                if (ImGui::BeginChild("##tiles", Room))
                {
                    const float Tile = ImGui::GetFontSize() * 5.5f, W = ImGui::GetContentRegionAvail().x; const int nCol = std::max(1, int(W / (Tile + 4))); int i = 0;
                    std::vector<const xanimation::clip_spot*> Shown; for (const auto& S : m_Map.m_Spots) if (S.m_Kind == m_Show) Shown.push_back(&S);
                    std::ranges::stable_sort(Shown, {}, [&](const auto* p)      // (what is alike side by side: jumps, falls, landings; onto, over, over with a drop behind; the lower and the slower first)
                    {
                        const auto& L = m_Lofty[std::size_t(p->m_Clip)]; const auto& A = L.m_Air; const auto& T = L.m_Over;
                        if (m_Show == kind::JUMP) return std::pair<int, float>(A.m_bRises ? 0 : A.m_bDrops ? 1 : A.m_bFalls ? 2 : A.m_bLands ? 3 : 4, A.leaves() ? std::hypot(A.m_VelLeave.m_X, A.m_VelLeave.m_Z) : std::hypot(A.m_VelLand.m_X, A.m_VelLand.m_Z));
                        if (m_Show == kind::CLIMB) return std::pair<int, float>(!T.valid() ? 3 : T.m_bOnto ? 0 : T.m_bFalls ? 2 : 1, 100 * std::round(10 * T.m_Height) + T.m_Speed);
                        return std::pair<int, float>(m_Show == kind::STAND && !m_Clips[std::size_t(p->m_Clip)].m_bLoop, 0.0f);
                    });
                    // (the words every name here begins with say nothing: the ones that differ are read in the little room there is)
                    std::size_t Same = 0; if (Shown.size() > 1)
                    {
                        const auto& N0 = m_Names[std::size_t(Shown.front()->m_Clip)]; Same = N0.size(); for (const auto* p : Shown) { const auto& N = m_Names[std::size_t(p->m_Clip)]; std::size_t k = 0; while (k < Same && k < N.size() && N[k] == N0[k]) ++k; Same = k; }
                        while (Same > 0 && N0[Same - 1] != '_' && N0[Same - 1] != ' ' && N0[Same - 1] != '-') --Same;
                    }
                    for (const auto* pS : Shown)
                    {
                        const auto& S = *pS;
                        if (i++ % nCol) ImGui::SameLine(0, 4);
                        ImGui::PushID(S.m_Clip); const ImVec2 P = ImGui::GetCursorScreenPos(); const float Hgt = Tile + ImGui::GetTextLineHeight();
                        if (ImGui::InvisibleButton("##tile", { Tile, Hgt })) Clicked = S.m_Clip;
                        if (bTurned && S.m_Clip == iPlaying) ImGui::SetScrollHereY();
                        Drag(Pkg, S.m_Clip);
                        if (ImGui::IsRectVisible(P, { P.x + Tile, P.y + Hgt }))
                        {
                            const bool bHot = ImGui::IsItemHovered(); auto* pD = ImGui::GetWindowDrawList(); const auto& N = m_Names[std::size_t(S.m_Clip)];
                            pD->AddRectFilled(P, { P.x + Tile, P.y + Hgt }, Col(S.m_Clip == iPlaying ? ImGuiCol_Header : bHot ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg), 5);
                            pD->PushClipRect(P, { P.x + Tile, P.y + Hgt }, true);
                            if (m_Lofty[std::size_t(S.m_Clip)].m_bTall) Loft(pD, Pkg, S.m_Clip, TimeOf(S.m_Clip, bHot), P, Tile); else Figure(pD, Pkg, S.m_Clip, TimeOf(S.m_Clip, bHot), { P.x + 0.5f * Tile, P.y + Tile * 0.92f }, Tile * 0.72f, false, 1);
                            pD->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.8f, { P.x + 3, P.y + Tile }, Col(ImGuiCol_Text, 0.8f), N.c_str() + std::min(Same, N.size()));
                            pD->PopClipRect();
                            if (bHot) { Title = N; Body = Describe(S.m_Clip, Pkg); }
                            m_Places.push_back({ { P.x + 0.5f * Tile, P.y + 0.5f * Tile }, Tile, { S.m_Clip } });
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
                Footer(Pkg, iPlaying, Title, Body); return Clicked;
            }

            const ImVec2 P0 = ImGui::GetCursorScreenPos(); if (Room.x < 60 || Room.y < 60) return -1;
            if (m_Show == kind::AIM) { Clicked = Aiming(Pkg, iPlaying, P0, Room, Title, Body); Footer(Pkg, iPlaying, Title, Body); return Clicked; }
            ImGui::InvisibleButton("##map", Room); const bool bOver = ImGui::IsItemHovered(), bClick = ImGui::IsItemClicked(); if (bClick) m_iPress = -1; else if (m_iPress >= 0) Drag(Pkg, m_iPress); auto* pD = ImGui::GetWindowDrawList();
            pD->PushClipRect(P0, { P0.x + Room.x, P0.y + Room.y }, true);
            const auto G = Rings(pD, P0, Room, bRound); const float Step = G.m_Step, Fig = G.m_Fig; const ImVec2 O = G.m_O;
            const auto Radius = [&](const xanimation::clip_spot& S) { return G.Radius(S.m_Speed); };
            const auto At = [&](float Way, float R) { return G.At(Way, R); };
            for (const auto& S : m_Map.m_Spots) if (S.m_Kind == kind::STAND) { Figure(pD, Pkg, S.m_Clip, TimeOf(S.m_Clip, true), { O.x, O.y + 0.3f * Fig }, Fig * 0.8f, false, 0.55f); break; }

            // the clips where their motion puts them; those on the same place share it
            for (const auto& S : m_Map.m_Spots) if (S.m_Kind == m_Show && (!bRound || m_Map.isLow(S) == m_bLow))
            {
                const float Way = WayOf(Pkg, S); const ImVec2 P = At(Way, Radius(S)); place* pAt = nullptr;
                for (auto& Q : m_Places) if (std::hypot(Q.m_At.x - P.x, Q.m_At.y - P.y) < 0.42f * Fig) { pAt = &Q; break; }
                if (!pAt) pAt = &m_Places.emplace_back(place{ P, Fig, {}, S.m_Gait, Way });
                pAt->m_Clips.push_back(S.m_Clip);
            }
            for (const auto& C : Cells(m_Show, m_bLow && bRound)) if (C.m_Clip < 0 || C.m_bMirrored)
            {
                place Q{ At(C.m_Way, C.m_Gait < 0 ? Step : Step * float(C.m_Gait + 1)), Fig, {}, C.m_Gait, C.m_Way, C.m_bMirrored }; if (C.m_Clip >= 0) Q.m_Clips.push_back(C.m_Clip); m_Places.push_back(std::move(Q));
            }
            // the chosen clip on top of its place
            for (auto& Q : m_Places) if (auto It = std::ranges::find(Q.m_Clips, iPlaying); It != Q.m_Clips.end() && !Q.m_bMirrored) std::rotate(Q.m_Clips.begin(), It, Q.m_Clips.end());
            const ImVec2 Mouse = ImGui::GetIO().MousePos; int iHot = -1; float Best = 0.55f * Fig;
            if (bOver) for (int i = 0; i < int(m_Places.size()); ++i) if (const float d = std::hypot(m_Places[std::size_t(i)].m_At.x - Mouse.x, m_Places[std::size_t(i)].m_At.y - Mouse.y); d < Best) { Best = d; iHot = i; }
            for (const bool bGaps : { true, false })
                for (int i = 0; i < int(m_Places.size()); ++i)
                {
                    const auto& Q = m_Places[std::size_t(i)]; const bool bHot = i == iHot; if (Q.m_Clips.empty() != bGaps) continue;
                    if (bGaps) { Dashed(pD, Q.m_At, Fig * 0.3f, bHot ? Warn : ImGui::GetColorU32(ImVec4(0.95f, 0.65f, 0.2f, 0.6f)), bHot ? 2.0f : 1.4f); continue; }
                    const int c = Q.m_Clips.front(); const bool bOn = c == iPlaying && !Q.m_bMirrored;
                    if (bOn || bHot) pD->AddCircleFilled(Q.m_At, Fig * 0.52f, Col(bOn ? ImGuiCol_Header : ImGuiCol_HeaderHovered, bOn ? 1.0f : 0.6f), 40);
                    if (bHot && bRound && m_Show != kind::MOVE)      // (what it does: out of the middle, into it, or round)
                    {
                        const ImU32 A = Col(ImGuiCol_CheckMark, 0.9f); const ImVec2 M = At(Q.m_Way, Step * 0.3f);
                        if (m_Show == kind::START) Arrow(pD, M, Q.m_At, A, 2, 9); else if (m_Show == kind::STOP) Arrow(pD, Q.m_At, M, A, 2, 9);
                        else if (m_Show == kind::PIVOT) ArcArrow(pD, O, Step * 0.5f, -1.5707963f, -1.5707963f - Q.m_Way, A, 2, 7);
                    }
                    Figure(pD, Pkg, c, TimeOf(c, bHot), { Q.m_At.x, Q.m_At.y + 0.45f * Fig }, bHot ? Fig * 1.15f : Fig, Q.m_bMirrored, Q.m_bMirrored ? 0.4f : 1.0f);
                    if (const auto& S = m_Map.m_Spots[std::size_t(c)]; Curves(S))
                    {   // (the way it goes in half a second, from its feet)
                        const float w = Round(Pkg, S); const ImU32 A = Col(ImGuiCol_CheckMark, bHot || bOn ? 1.0f : 0.7f); ImVec2 F{ Q.m_At.x, Q.m_At.y + 0.45f * Fig }; constexpr int n = 12;
                        for (int k = 0; k < n; ++k) { const ImVec2 D = At(w * 0.8f * (float(k) + 0.5f) / n, 1.0f), E{ F.x + (D.x - O.x) * 0.9f * Fig / n, F.y + (D.y - O.y) * 0.9f * Fig / n }; if (k == n - 1) Arrow(pD, F, E, A, 2, 6); else pD->AddLine(F, E, A, 2); F = E; }
                    }
                    if (Q.m_Clips.size() > 1) pD->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.8f, { Q.m_At.x + 0.3f * Fig, Q.m_At.y + 0.2f * Fig }, Col(ImGuiCol_Text, 0.8f), std::to_string(Q.m_Clips.size()).c_str());
                }
            RingSpeeds(pD, G); pD->PopClipRect();
            if (iHot >= 0)
            {
                const auto& Q = m_Places[std::size_t(iHot)];
                if (Q.m_Clips.empty()) { Title = "No clip here"; Body = std::format("{} {}: the nearest one is bent to fit.", m_Show == kind::TURN || m_Show == kind::PIVOT ? "Turning" : "Going", WayText(Q.m_Way)); }
                else
                {
                    const bool bNext = Q.m_Clips.front() == iPlaying && !Q.m_bMirrored && Q.m_Clips.size() > 1; const int c = Q.m_Clips[bNext ? 1 : 0];      // (click again: the next one here, S1b)
                    if (bClick) { Clicked = c; if (!Q.m_bMirrored) m_iPress = c; }
                    Title = m_Names[std::size_t(c)]; Body = Describe(c, Pkg); if (Q.m_Clips.size() > 1) Body += std::format(". One of {} here: click again for the next", Q.m_Clips.size()); if (Q.m_bMirrored) Body += ". The other side's, mirrored: this side has none";
                }
            }
            Footer(Pkg, iPlaying, Title, Body);
            return Clicked;
        }
        void Footer(const xanim_package::anim_package& Pkg, int iPlaying, std::string Title, std::string Body) const
        {
            if (Title.empty() && iPlaying >= 0 && iPlaying < int(m_Names.size())) { Title = m_Names[std::size_t(iPlaying)]; Body = Describe(iPlaying, Pkg); }      // (nothing under the mouse: the one that plays)
            ImGui::TextUnformatted(Title.c_str()); ImGui::PushTextWrapPos(0); ImGui::TextDisabled("%s", Body.c_str()); ImGui::PopTextWrapPos();
        }

        // The map in words, for the console and the tests: the set's gaits, what is shown and where on the screen
        std::string Tell() const
        {
            std::string S = "ClipMap: gaits"; for (const float g : m_Map.m_Gaits) S += std::format(" {:.2f}", g); S += std::format("; showing {}{}\n", Name(m_Show), m_bLow ? " (low)" : ""); if (!m_LiveTold.empty()) S += "  live: " + m_LiveTold + "\n";
            for (const kind K : s_Kinds) S += std::format("  {}: {} clips, {} gaps\n", Name(K), m_Count[std::size_t(K)], m_Gaps[std::size_t(K)]);
            const ImVec2 V = ImGui::GetMainViewport()->Pos;      // (in the editor's window, as its mouse commands take it)
            for (const auto& Q : m_Places)
            {
                S += std::format("  at {:.0f},{:.0f} gait {} way {:.0f}:", Q.m_At.x - V.x, Q.m_At.y - V.y, Q.m_Gait, Q.m_Way * 57.29578f); if (Q.m_Clips.empty()) S += " (gap)"; if (Q.m_bMirrored) S += " (mirrored)";
                for (const int c : Q.m_Clips) S += " " + m_Names[std::size_t(c)]; S += "\n";
            }
            return S;
        }
    };
}
#endif
