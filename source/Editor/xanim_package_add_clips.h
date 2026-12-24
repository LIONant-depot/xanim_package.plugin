#ifndef XANIM_PACKAGE_ADD_CLIPS_H
#define XANIM_PACKAGE_ADD_CLIPS_H
#pragma once
// Adding clips by dropping files: what a file holds, read straight from it without importing it (its bones' names and its takes' names), and which of the
// project's Retargets fits it. The importing is the compiler's; what each new clip is (a loop, a start, an action) is read from its motion after the first
// compile (xanimation_clip_guess.h). So the person drops files and names nothing.
#include "plugins/xretarget.plugin/source/xretarget_descriptor.h"
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace xanim_package_editor::add_clips
{
    struct file_names { std::set<std::string> m_Nodes; std::vector<std::string> m_Takes; };

    inline bool isAnimationFile(const std::filesystem::path& P) noexcept
    {
        auto E = P.extension().wstring(); for (auto& c : E) c = wchar_t(std::towlower(c));
        return E == L".fbx" || E == L".bvh" || E == L".glb" || E == L".gltf";
    }

    // Files and folders (each folder with what is under it), sorted, animation files only
    inline std::vector<std::filesystem::path> Gather(const std::vector<std::filesystem::path>& From)
    {
        std::vector<std::filesystem::path> Out; std::error_code Ec;
        for (const auto& P : From)
            if (std::filesystem::is_directory(P, Ec)) { for (std::filesystem::recursive_directory_iterator It(P, std::filesystem::directory_options::skip_permission_denied, Ec), End; !Ec && It != End; It.increment(Ec)) if (It->is_regular_file(Ec) && isAnimationFile(It->path())) Out.push_back(It->path()); }
            else if (std::filesystem::is_regular_file(P, Ec) && isAnimationFile(P)) Out.push_back(P);
        std::sort(Out.begin(), Out.end()); Out.erase(std::unique(Out.begin(), Out.end()), Out.end()); return Out;
    }

    inline file_names Read(const std::filesystem::path& P)
    {
        file_names N; std::ifstream F(P, std::ios::binary); std::string S((std::istreambuf_iterator<char>(F)), {});
        if (S.starts_with("HIERARCHY"))      // .bvh: one motion, which the importer calls "Motion"
        {
            for (const char* pKey : { "ROOT ", "JOINT " }) for (std::size_t i = S.find(pKey); i != std::string::npos; i = S.find(pKey, i + 1))
            {
                const std::size_t a = i + std::string_view(pKey).size(), b = S.find_first_of("\r\n", a); auto Name = S.substr(a, b - a); while (!Name.empty() && Name.back() == ' ') Name.pop_back(); N.m_Nodes.insert(std::move(Name));
            }
            N.m_Takes.push_back("Motion");
        }
        else if (S.starts_with("Kaydara FBX Binary"))      // an object's name is written "<name>\0\1<class>"
        {
            for (std::size_t i = S.find(std::string_view("\0\1", 2)); i != std::string::npos; i = S.find(std::string_view("\0\1", 2), i + 2))
            {
                const std::string_view Class(S.data() + i + 2, std::min<std::size_t>(10, S.size() - i - 2)); const bool bTake = Class.starts_with("AnimStack"); if (!bTake && !Class.starts_with("Model")) continue;
                std::size_t a = i; while (a > 0 && i - a < 200 && static_cast<unsigned char>(S[a - 1]) >= 0x20) --a;
                // (the byte before the name is the high byte of its length, 0: the walk back stops there)
                if (a == i) continue; auto Name = S.substr(a, i - a); if (bTake) { if (std::ranges::find(N.m_Takes, Name) == N.m_Takes.end()) N.m_Takes.push_back(std::move(Name)); } else N.m_Nodes.insert(std::move(Name));
            }
        }
        else      // .glb, .gltf: the names in its JSON (nodes, meshes, animations alike: enough to know the bones; the takes are found at the first compile)
            for (std::size_t i = S.find("\"name\""); i != std::string::npos; i = S.find("\"name\"", i + 6)) { const auto a = S.find('"', i + 6), b = a == std::string::npos ? a : S.find('"', a + 1); if (b != std::string::npos && b - a < 200) N.m_Nodes.insert(S.substr(a + 1, b - a - 1)); }
        return N;
    }

    // How much of a skeleton a file has, 0..1
    inline float Fits(const file_names& N, const std::vector<std::string>& Bones) noexcept
    {
        if (Bones.empty()) return 0; int n = 0; for (const auto& B : Bones) n += N.m_Nodes.contains(B); return float(n) / float(Bones.size());
    }

    // The way a file comes into the package: as it is (no Retarget) or through one of the project's Retargets
    struct way_in { std::uint64_t m_Retarget = 0; std::vector<std::string> m_Bones; };

    // Every way into a package on this skeleton: the skeleton itself first, then the project's Retargets that end on it
    inline std::vector<way_in> WaysIn(const std::filesystem::path& Project, std::uint64_t Skeleton)
    {
        const auto Bones = [&](std::uint64_t Id)
        {
            std::vector<std::string> Out; std::ifstream F(Project / std::format(L"Cache/Resources/Logs/Skeleton/{:02X}/{:02X}/{:X}.log/AnimPackage.txt", Id & 0xff, (Id & 0xff00) >> 8, Id));      // (the skeleton compiler's list of its bones)
            for (std::string L; std::getline(F, L);) if (L.find("/Name\"") != std::string::npos) if (const auto a = L.find('"', L.find(";string")), b = L.rfind('"'); a != std::string::npos && b > a) Out.push_back(L.substr(a + 1, b - a - 1));
            return Out;
        };
        std::vector<way_in> Out; Out.push_back({ 0, Bones(Skeleton) }); std::error_code Ec;
        for (std::filesystem::recursive_directory_iterator It(Project / L"Descriptors/Retarget", std::filesystem::directory_options::skip_permission_denied, Ec), End; !Ec && It != End; It.increment(Ec))
        {
            if (It->path().filename() != L"Descriptor.txt") continue;
            xretarget_desc::descriptor R; xproperty::settings::context C{}; if (auto Err = R.Serialize(true, It->path().wstring(), C); Err || R.m_Source.empty() || R.m_Destination.m_Instance.m_Value != Skeleton) continue;
            std::uint64_t Id = 0; try { Id = std::stoull(It->path().parent_path().stem().wstring(), nullptr, 16); } catch (...) { continue; }
            Out.push_back({ Id, Bones(R.m_Source.m_Instance.m_Value) });
        }
        return Out;
    }
}
#endif
