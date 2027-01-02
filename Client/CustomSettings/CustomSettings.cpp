#include "CustomSettings.h"

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <utility>

namespace CoreV2::CustomSettings
{
    Settings Settings;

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
        std::vector<std::pair<std::string, std::string>> ReadPairs(const std::wstring& path)
        {
            std::vector<std::pair<std::string, std::string>> out;
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f)
                return out;

            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (size > 0 && size < 256 * 1024)
            {
                std::string text((size_t)size, '\0');
                fread(text.data(), 1, (size_t)size, f);
                size_t pos = 0;
                while (pos < text.size())
                {
                    size_t end = text.find('\n', pos);
                    if (end == std::string::npos) end = text.size();
                    std::string line = text.substr(pos, end - pos);
                    pos = end + 1;
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    if (line.empty() || line[0] == '#' || line[0] == ';') continue;
                    size_t eq = line.find('=');
                    if (eq == std::string::npos) continue;
                    out.emplace_back(line.substr(0, eq), line.substr(eq + 1));
                }
            }
            fclose(f);
            return out;
        }

        bool GetBool(const std::string& v) { return v == "1" || v == "true" || v == "True"; }
    }

    bool Load()
    {
        auto pairs = ReadPairs(FilePath());
        if (pairs.empty()) return false;

        for (const auto& [k, v] : pairs)
        {
            if (k == "SettingsVersion") Settings.SettingsVersion = atoi(v.c_str());
            else if (k == "bStretchedResolution") Settings.bStretchedResolution = GetBool(v);
            else if (k == "ResolutionX") Settings.ResolutionX = atoi(v.c_str());
            else if (k == "ResolutionY") Settings.ResolutionY = atoi(v.c_str());
            else if (k == "bViewDistance") Settings.bViewDistance = GetBool(v);
            else if (k == "ViewDistanceScale") Settings.ViewDistanceScale = (float)atof(v.c_str());
            else if (k == "MeshSimplify") Settings.MeshSimplify = (float)atof(v.c_str());
            else if (k == "bCharacterDetail") Settings.bCharacterDetail = GetBool(v);
            else if (k == "TextureBlur") Settings.TextureBlur = (float)atof(v.c_str());
            else if (k == "GrassDensity") Settings.GrassDensity = (float)atof(v.c_str());
            else if (k == "ShadowResolution") Settings.ShadowResolution = (float)atof(v.c_str());
            else if (k == "bAmbientOcclusion") Settings.bAmbientOcclusion = GetBool(v);
            else if (k == "bVolumetricFog") Settings.bVolumetricFog = GetBool(v);
            else if (k == "bFog") Settings.bFog = GetBool(v);
            else if (k == "bReflections") Settings.bReflections = GetBool(v);
            else if (k == "EffectsQuality") Settings.EffectsQuality = atoi(v.c_str());
            else if (k == "ParticleAmount") Settings.ParticleAmount = (float)atof(v.c_str());
            else if (k == "bBloom") Settings.bBloom = GetBool(v);
            else if (k == "bMotionBlur") Settings.bMotionBlur = GetBool(v);
            else if (k == "bDepthOfField") Settings.bDepthOfField = GetBool(v);
            else if (k == "bLensFlares") Settings.bLensFlares = GetBool(v);
            else if (k == "bDisablePreEdits") Settings.bDisablePreEdits = GetBool(v);
            else if (k == "bResetOnRelease") Settings.bResetOnRelease = GetBool(v);
            else if (k == "bPerformanceGraphicsQuality") Settings.bPerformanceGraphicsQuality = GetBool(v);
            else if (k == "FrameRateLimit") Settings.FrameRateLimit = atoi(v.c_str());
            else if (k.rfind("PreferredSlot", 0) == 0 && k.size() == 14)
            {
                int idx = k[13] - '1';
                if (idx >= 0 && idx < 5) Settings.PreferredSlots[idx] = atoi(v.c_str());
            }
        }
        return true;
    }

    bool Save()
    {
        std::wstring path = FilePath();
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f)
            return false;

        fprintf(f, "# CoreV2 client settings\n");
        fprintf(f, "SettingsVersion=%d\n", Settings.SettingsVersion);
        fprintf(f, "bStretchedResolution=%d\n", Settings.bStretchedResolution ? 1 : 0);
        fprintf(f, "ResolutionX=%d\n", Settings.ResolutionX);
        fprintf(f, "ResolutionY=%d\n", Settings.ResolutionY);
        fprintf(f, "bViewDistance=%d\n", Settings.bViewDistance ? 1 : 0);
        fprintf(f, "ViewDistanceScale=%.3f\n", Settings.ViewDistanceScale);
        fprintf(f, "MeshSimplify=%.3f\n", Settings.MeshSimplify);
        fprintf(f, "bCharacterDetail=%d\n", Settings.bCharacterDetail ? 1 : 0);
        fprintf(f, "TextureBlur=%.3f\n", Settings.TextureBlur);
        fprintf(f, "GrassDensity=%.3f\n", Settings.GrassDensity);
        fprintf(f, "ShadowResolution=%.3f\n", Settings.ShadowResolution);
        fprintf(f, "bAmbientOcclusion=%d\n", Settings.bAmbientOcclusion ? 1 : 0);
        fprintf(f, "bVolumetricFog=%d\n", Settings.bVolumetricFog ? 1 : 0);
        fprintf(f, "bFog=%d\n", Settings.bFog ? 1 : 0);
        fprintf(f, "bReflections=%d\n", Settings.bReflections ? 1 : 0);
        fprintf(f, "EffectsQuality=%d\n", Settings.EffectsQuality);
        fprintf(f, "ParticleAmount=%.3f\n", Settings.ParticleAmount);
        fprintf(f, "bBloom=%d\n", Settings.bBloom ? 1 : 0);
        fprintf(f, "bMotionBlur=%d\n", Settings.bMotionBlur ? 1 : 0);
        fprintf(f, "bDepthOfField=%d\n", Settings.bDepthOfField ? 1 : 0);
        fprintf(f, "bLensFlares=%d\n", Settings.bLensFlares ? 1 : 0);
        fprintf(f, "bDisablePreEdits=%d\n", Settings.bDisablePreEdits ? 1 : 0);
        fprintf(f, "bResetOnRelease=%d\n", Settings.bResetOnRelease ? 1 : 0);
        fprintf(f, "bPerformanceGraphicsQuality=%d\n", Settings.bPerformanceGraphicsQuality ? 1 : 0);
        fprintf(f, "FrameRateLimit=%d\n", Settings.FrameRateLimit);
        for (int i = 0; i < 5; ++i)
            fprintf(f, "PreferredSlot%d=%d\n", i + 1, Settings.PreferredSlots[i]);

        fclose(f);
        return true;
    }
}
