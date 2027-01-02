#include "CustomSettings.h"

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace CoreV2::CustomSettings
{
    Settings Settings;
    volatile long SettingsVersion = 1;

    std::wstring FilePath()
    {
        wchar_t* local = nullptr;
        size_t len = 0;
        if (_wdupenv_s(&local, &len, L"LOCALAPPDATA") != 0 || !local)
            return L"client.ini";

        std::wstring dir = local;
        free(local);
        dir += L"\\CoreV2";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\client.ini";
    }

    namespace
    {
        std::vector<std::pair<std::string, std::string>> ReadPairs(const std::wstring& Path)
        {
            std::vector<std::pair<std::string, std::string>> Out;
            FILE* File = nullptr;
            if (_wfopen_s(&File, Path.c_str(), L"rb") != 0 || !File) return Out;

            fseek(File, 0, SEEK_END);
            long Size = ftell(File);
            fseek(File, 0, SEEK_SET);
            if (Size > 0 && Size < 256 * 1024)
            {
                std::string Text((size_t)Size, '\0');
                fread(Text.data(), 1, (size_t)Size, File);
                size_t Pos = 0;
                while (Pos < Text.size())
                {
                    size_t End = Text.find('\n', Pos);
                    if (End == std::string::npos) End = Text.size();
                    std::string Line = Text.substr(Pos, End - Pos);
                    Pos = End + 1;
                    if (!Line.empty() && Line.back() == '\r') Line.pop_back();
                    if (Line.empty() || Line[0] == '#' || Line[0] == ';') continue;
                    size_t Eq = Line.find('=');
                    if (Eq == std::string::npos) continue;
                    Out.emplace_back(Line.substr(0, Eq), Line.substr(Eq + 1));
                }
            }
            fclose(File);
            return Out;
        }

        bool GetBool(const std::string& V) { return V == "1" || V == "true" || V == "True"; }
    }

    bool Load()
    {
        auto Pairs = ReadPairs(FilePath());
        if (Pairs.empty()) return false;

        for (const auto& [K, V] : Pairs)
        {
            if (K == "bCustomResolution") Settings.bCustomResolution = GetBool(V);
            else if (K == "ResolutionWidth") Settings.ResolutionWidth = atoi(V.c_str());
            else if (K == "ResolutionHeight") Settings.ResolutionHeight = atoi(V.c_str());
            else if (K == "bPerformanceMode") Settings.bPerformanceMode = GetBool(V);
            else if (K == "RenderDistance") Settings.RenderDistance = atoi(V.c_str());
            else if (K == "TextureBlur") Settings.TextureBlur = atoi(V.c_str());
            else if (K == "MeshDetail") Settings.MeshDetail = atoi(V.c_str());
            else if (K == "CharacterDetail") Settings.CharacterDetail = atoi(V.c_str());
            else if (K == "FoliageDensity") Settings.FoliageDensity = atoi(V.c_str());
            else if (K == "ShadowQuality") Settings.ShadowQuality = atoi(V.c_str());
            else if (K == "bAmbientOcclusion") Settings.bAmbientOcclusion = GetBool(V);
            else if (K == "bVolumetricFog") Settings.bVolumetricFog = GetBool(V);
            else if (K == "bFog") Settings.bFog = GetBool(V);
            else if (K == "bReflections") Settings.bReflections = GetBool(V);
            else if (K == "EffectsQuality") Settings.EffectsQuality = atoi(V.c_str());
            else if (K == "ParticleRate") Settings.ParticleRate = atoi(V.c_str());
            else if (K == "bBloom") Settings.bBloom = GetBool(V);
            else if (K == "bMotionBlur") Settings.bMotionBlur = GetBool(V);
            else if (K == "bDepthOfField") Settings.bDepthOfField = GetBool(V);
            else if (K == "bLensFlares") Settings.bLensFlares = GetBool(V);
            else if (K == "bDisablePreEdits") Settings.bDisablePreEdits = GetBool(V);
            else if (K == "bResetOnRelease") Settings.bResetOnRelease = GetBool(V);
            else if (K == "bPreferredSlots") Settings.bPreferredSlots = GetBool(V);
            else if (K.rfind("LoadoutSlot", 0) == 0 && K.size() == 12)
            {
                int Idx = K[11] - '1';
                if (Idx >= 0 && Idx < 5) Settings.LoadoutSlot[Idx] = atoi(V.c_str());
            }
        }
        return true;
    }

    bool Save()
    {
        std::wstring Path = FilePath();
        FILE* File = nullptr;
        if (_wfopen_s(&File, Path.c_str(), L"wb") != 0 || !File) return false;

        fprintf(File, "# CoreV2 client settings\n");
        fprintf(File, "bCustomResolution=%d\n", Settings.bCustomResolution ? 1 : 0);
        fprintf(File, "ResolutionWidth=%d\n", Settings.ResolutionWidth);
        fprintf(File, "ResolutionHeight=%d\n", Settings.ResolutionHeight);
        fprintf(File, "bPerformanceMode=%d\n", Settings.bPerformanceMode ? 1 : 0);
        fprintf(File, "RenderDistance=%d\n", Settings.RenderDistance);
        fprintf(File, "TextureBlur=%d\n", Settings.TextureBlur);
        fprintf(File, "MeshDetail=%d\n", Settings.MeshDetail);
        fprintf(File, "CharacterDetail=%d\n", Settings.CharacterDetail);
        fprintf(File, "FoliageDensity=%d\n", Settings.FoliageDensity);
        fprintf(File, "ShadowQuality=%d\n", Settings.ShadowQuality);
        fprintf(File, "bAmbientOcclusion=%d\n", Settings.bAmbientOcclusion ? 1 : 0);
        fprintf(File, "bVolumetricFog=%d\n", Settings.bVolumetricFog ? 1 : 0);
        fprintf(File, "bFog=%d\n", Settings.bFog ? 1 : 0);
        fprintf(File, "bReflections=%d\n", Settings.bReflections ? 1 : 0);
        fprintf(File, "EffectsQuality=%d\n", Settings.EffectsQuality);
        fprintf(File, "ParticleRate=%d\n", Settings.ParticleRate);
        fprintf(File, "bBloom=%d\n", Settings.bBloom ? 1 : 0);
        fprintf(File, "bMotionBlur=%d\n", Settings.bMotionBlur ? 1 : 0);
        fprintf(File, "bDepthOfField=%d\n", Settings.bDepthOfField ? 1 : 0);
        fprintf(File, "bLensFlares=%d\n", Settings.bLensFlares ? 1 : 0);
        fprintf(File, "bDisablePreEdits=%d\n", Settings.bDisablePreEdits ? 1 : 0);
        fprintf(File, "bResetOnRelease=%d\n", Settings.bResetOnRelease ? 1 : 0);
        fprintf(File, "bPreferredSlots=%d\n", Settings.bPreferredSlots ? 1 : 0);
        for (int i = 0; i < 5; ++i) fprintf(File, "LoadoutSlot%d=%d\n", i + 1, Settings.LoadoutSlot[i]);

        fclose(File);
        return true;
    }
}
