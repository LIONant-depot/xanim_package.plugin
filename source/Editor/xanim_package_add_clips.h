#ifndef XANIM_PACKAGE_ADD_CLIPS_H
#define XANIM_PACKAGE_ADD_CLIPS_H
#pragma once
// Adding clips by dropping files: what a file holds, read straight from it without importing it (its bones' names and its takes' names), and which of the
// project's Retargets fits it. The importing is the compiler's; what each new clip is (a loop, a start, an action) is read from its motion after the first
// compile (xanimation_clip_guess.h). So the person drops files and names nothing.
#include "plugins/xretarget.plugin/source/xretarget_descriptor.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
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
    struct file_names { std::set<std::string> m_Nodes; std::vector<std::string> m_Takes; bool m_bRootWalks = false, m_bModel = false; };      // (RootWalks: a root of its own, on the floor, that goes where the character goes; Model: a mesh on its bones too)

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

    // The names a glTF file gives its nodes and its animations: "name" of the objects right in those two lists, nowhere else (a mesh, a material has one too)
    inline void ReadGltfNames(std::string_view J, file_names& N)
    {
        struct open { bool m_bList; std::string m_Key; }; std::vector<open> Open; std::string Key; bool bValue = false;
        const auto In = [&](const char* pList) { return Open.size() == 3 && Open[1].m_bList && !Open[2].m_bList && Open[1].m_Key == pList; };
        const auto Hex = [&](std::size_t i) { unsigned v = 0; for (std::size_t k = i; k < i + 4 && k < J.size(); ++k) { const char c = J[k]; v = v * 16 + unsigned(c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'); } return v; };
        for (std::size_t i = 0; i < J.size(); ++i)
            switch (const char c = J[i]; c)
            {
            case '"':
            {
                std::string W;
                for (++i; i < J.size() && J[i] != '"'; ++i)
                {
                    if (J[i] != '\\' || i + 1 >= J.size()) { W += J[i]; continue; }
                    const char e = J[++i]; if (e != 'u') { W += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e; continue; }
                    unsigned v = Hex(i + 1); i += 4; if (v >= 0xD800 && v < 0xDC00 && i + 6 < J.size() && J[i + 1] == '\\' && J[i + 2] == 'u') { v = 0x10000 + ((v - 0xD800) << 10) + ((Hex(i + 3) - 0xDC00) & 0x3FF); i += 6; }
                    if (v < 0x80) W += char(v); else if (v < 0x800) { W += char(0xC0 | v >> 6); W += char(0x80 | (v & 63)); } else if (v < 0x10000) { W += char(0xE0 | v >> 12); W += char(0x80 | (v >> 6 & 63)); W += char(0x80 | (v & 63)); } else { W += char(0xF0 | v >> 18); W += char(0x80 | (v >> 12 & 63)); W += char(0x80 | (v >> 6 & 63)); W += char(0x80 | (v & 63)); }
                }
                if (!bValue && !Open.empty() && !Open.back().m_bList) { Key = std::move(W); break; }
                if (Key == "name") { if (In("nodes")) N.m_Nodes.insert(std::move(W)); else if (In("animations")) N.m_Takes.back() = std::move(W); }
                break;
            }
            case ':': bValue = true; break;
            case ',': bValue = false; break;
            case '{': case '[': Open.push_back({ c == '[', bValue ? Key : std::string{} }); bValue = false; Key.clear(); if (c == '{' && In("animations")) N.m_Takes.emplace_back(); N.m_bModel |= c == '{' && In("skins"); break;      // (one without a name counts too)
            case '}': case ']': if (!Open.empty()) Open.pop_back(); bValue = false; break;
            }
        std::vector<std::string> Once; for (auto& T : N.m_Takes) if (std::ranges::find(Once, T) == Once.end()) Once.push_back(std::move(T)); N.m_Takes = std::move(Once);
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
            if (const auto m = S.find("Frame Time:"); m != std::string::npos)      // (the first three numbers of a frame: the root's place)
            {
                const auto Root = [&](std::size_t Line) { std::array<float, 3> V{}; char* p = S.data() + Line; for (auto& v : V) v = std::strtof(p, &p); return V; };
                const auto First = S.find('\n', m) + 1; auto Last = S.find_last_not_of(" \r\n"); Last = Last == std::string::npos ? First : S.rfind('\n', Last) + 1;
                const auto a = Root(First), b = Root(std::max(First, Last)); const float Gone = std::hypot(b[0] - a[0], b[2] - a[2]); N.m_bRootWalks = Gone > 1e-3f && std::max(std::fabs(a[1]), std::fabs(b[1])) < 0.02f * Gone;
            }
        }
        else if (S.starts_with("Kaydara FBX Binary"))      // an object's name is written "<name>\0\1<class>"
        {
            for (std::size_t i = S.find(std::string_view("\0\1", 2)); i != std::string::npos; i = S.find(std::string_view("\0\1", 2), i + 2))
            {
                const std::string_view Class(S.data() + i + 2, std::min<std::size_t>(10, S.size() - i - 2)); const bool bTake = Class.starts_with("AnimStack"); N.m_bModel |= Class.starts_with("Deformer") && std::string_view(S).substr(i + 10, 9) == std::string_view("S\4\0\0\0Skin", 9); if (!bTake && !Class.starts_with("Model")) continue;
                std::size_t a = i; while (a > 0 && i - a < 200 && static_cast<unsigned char>(S[a - 1]) >= 0x20) --a;
                // (the byte before the name is the high byte of its length, 0: the walk back stops there)
                if (a == i) continue; auto Name = S.substr(a, i - a); if (bTake) { if (std::ranges::find(N.m_Takes, Name) == N.m_Takes.end()) N.m_Takes.push_back(std::move(Name)); } else N.m_Nodes.insert(std::move(Name));
            }
        }
        else if (S.starts_with("glTF") && S.size() > 20)      // .glb: its first block is the JSON
        {
            const auto At = [&](std::size_t i) { std::size_t v = 0; for (int k = 3; k >= 0; --k) v = v << 8 | static_cast<unsigned char>(S[i + std::size_t(k)]); return v; };
            ReadGltfNames(std::string_view(S).substr(20, At(12)), N);
        }
        else ReadGltfNames(S, N);      // .gltf: all of it is
        return N;
    }

    // How alike the bones are, 0..1: those both have over those either has. (Of two skeletons a file has every bone of, the one that knows more of the file's is its own)
    inline float Alike(const file_names& N, const std::vector<std::string>& Bones) noexcept
    {
        int n = 0; for (const auto& B : Bones) n += N.m_Nodes.contains(B); return float(n) / float(std::max<std::size_t>(1, Bones.size() + N.m_Nodes.size() - std::size_t(n)));
    }

    // How much of a skeleton a file has, 0..1
    inline float Fits(const file_names& N, const std::vector<std::string>& Bones) noexcept
    {
        if (Bones.empty()) return 0; int n = 0; for (const auto& B : Bones) n += N.m_Nodes.contains(B); return float(n) / float(Bones.size());
    }

    // The way a file comes into the package: as it is (no Retarget) or through one of the project's Retargets
    struct way_in { std::uint64_t m_Retarget = 0; std::vector<std::string> m_Bones; std::filesystem::path m_Folder; };      // (Folder: where the file is that its skeleton was made from)

    inline std::filesystem::path DescriptorOf(const std::filesystem::path& Project, const wchar_t* pType, std::uint64_t Id) { return Project / std::format(L"Descriptors/{}/{:02X}/{:02X}/{:X}.desc/Descriptor.txt", pType, Id & 0xff, (Id & 0xff00) >> 8, Id); }

    // Every resource of a type in the project: F(id, its descriptor's path)
    template<class F_ONE> void ForEach(const std::filesystem::path& Project, const wchar_t* pType, F_ONE&& F)
    {
        std::error_code Ec;
        for (std::filesystem::recursive_directory_iterator It(Project / L"Descriptors" / pType, std::filesystem::directory_options::skip_permission_denied, Ec), End; !Ec && It != End; It.increment(Ec))
        {
            if (It->path().filename() != L"Descriptor.txt") continue; std::uint64_t Id = 0; try { Id = std::stoull(It->path().parent_path().stem().wstring(), nullptr, 16); } catch (...) { continue; }
            F(Id, It->path());
        }
    }

    // A skeleton's bones (its compiler's list of them; none: it is not converted), and the folder of the file it was made from
    inline std::vector<std::string> BonesOf(const std::filesystem::path& Project, std::uint64_t Id)
    {
        std::vector<std::string> Out; std::ifstream F(Project / std::format(L"Cache/Resources/Logs/Skeleton/{:02X}/{:02X}/{:X}.log/AnimPackage.txt", Id & 0xff, (Id & 0xff00) >> 8, Id));
        for (std::string L; std::getline(F, L);) if (L.find("/Name\"") != std::string::npos) if (const auto a = L.find('"', L.find(";string")), b = L.rfind('"'); a != std::string::npos && b > a) Out.push_back(L.substr(a + 1, b - a - 1));
        return Out;
    }
    inline std::filesystem::path FolderOf(const std::filesystem::path& Project, std::uint64_t Id)
    {
        std::ifstream F(DescriptorOf(Project, L"Skeleton", Id));
        for (std::string L; std::getline(F, L);) if (L.find("Skeleton/ImportAsset\"") != std::string::npos) if (const auto a = L.find('"', L.find(";wstring")), b = L.rfind('"'); a != std::string::npos && b > a) return (Project / std::filesystem::path(L.substr(a + 1, b - a - 1))).lexically_normal().parent_path();
        return {};
    }

    struct retarget_here { std::uint64_t m_Id = 0, m_From = 0, m_To = 0; };
    inline std::vector<retarget_here> Retargets(const std::filesystem::path& Project)
    {
        std::vector<retarget_here> Out;
        ForEach(Project, L"Retarget", [&](std::uint64_t Id, const std::filesystem::path& P) { xretarget_desc::descriptor R; xproperty::settings::context C{}; if (auto Err = R.Serialize(true, P.wstring(), C); !Err && !R.m_Source.empty()) Out.push_back({ Id, R.m_Source.m_Instance.m_Value, R.m_Destination.m_Instance.m_Value }); });
        return Out;
    }

    // Every way into a package on this skeleton: the skeleton itself first, then the project's Retargets that end on it
    inline std::vector<way_in> WaysIn(const std::filesystem::path& Project, std::uint64_t Skeleton)
    {
        std::vector<way_in> Out; Out.push_back({ 0, BonesOf(Project, Skeleton), FolderOf(Project, Skeleton) });
        for (const auto& R : Retargets(Project)) if (R.m_To == Skeleton) Out.push_back({ R.m_Id, BonesOf(Project, R.m_From), FolderOf(Project, R.m_From) });
        return Out;
    }

    // The first number a descriptor gives a reference (0: none, or empty)
    inline std::uint64_t RefOf(const std::filesystem::path& Descriptor, std::string_view Property)
    {
        std::ifstream F(Descriptor); for (std::string L; std::getline(F, L);) if (L.find(Property) != std::string::npos) if (const auto a = L.find('#'); a != std::string::npos) return std::strtoull(L.c_str() + a + 1, nullptr, 16);
        return 0;
    }

    // The project's skeletons, for a package that has none yet. Skin: a model that wears it, or the one it is shown with; Owned: a model brought it along, so nothing else may use it
    enum class standing : std::uint8_t { FREE, OWNED, GONE };
    struct body { std::uint64_t m_Id = 0, m_Skin = 0; bool m_bOwned = false; std::vector<std::string> m_Bones; std::filesystem::path m_Folder; };
    template<class F_STANDING> std::vector<body> Bodies(const std::filesystem::path& Project, F_STANDING&& Standing)      // Standing(is a model, id)
    {
        std::vector<body> Out;
        ForEach(Project, L"Skeleton", [&](std::uint64_t Id, const std::filesystem::path&) { const auto S = Standing(false, Id); if (S == standing::GONE) return; if (auto B = BonesOf(Project, Id); !B.empty()) Out.push_back({ Id, 0, S == standing::OWNED, std::move(B), FolderOf(Project, Id) }); });
        ForEach(Project, L"GeomSkin", [&](std::uint64_t Id, const std::filesystem::path& P)
        {
            const auto Wears = RefOf(P, "GeomSkin/SkeletonRef\""); for (auto& B : Out) if (Wears && B.m_Id == Wears && !B.m_Skin && Standing(true, Id) != standing::GONE) B.m_Skin = Id;
        });
        for (auto& B : Out) if (!B.m_Skin) if (const auto S = RefOf(DescriptorOf(Project, L"Skeleton", B.m_Id), "Skeleton/PreviewSkin\""); S && Standing(true, S) != standing::GONE) B.m_Skin = S;
        return Out;
    }

    // The one these files were made for: the most alike, the files counted together; of equals one that is free, that a model wears, that came from the same folder
    inline const body* Theirs(const std::vector<body>& Bodies, const std::vector<file_names>& Files, const std::filesystem::path& Folder)
    {
        const body* pBest = nullptr; float Best = 0; int Rank = -1; const float Same = 0.005f * float(Files.size());
        for (const auto& B : Bodies)
        {
            float S = 0; for (const auto& N : Files) if (Fits(N, B.m_Bones) > 0.9f) if (const float a = Alike(N, B.m_Bones); a > 0.5f) S += a; if (S <= 0) continue;
            const int r = 4 * !B.m_bOwned + 2 * (B.m_Skin != 0) + (B.m_Folder == Folder); if (S > Best + Same || (S > Best - Same && r > Rank)) { Best = std::max(Best, S); Rank = r; pBest = &B; }
        }
        return pBest;
    }
}
#endif
