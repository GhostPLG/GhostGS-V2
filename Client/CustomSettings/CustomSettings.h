#pragma once

// Valores do mod de settings do cliente (aba nova nas Configuracoes).
//
// Porte de kkaaaarll/ogfn-custom-settings (12.41) para o Client do GhostGS-V2, sem FOV, crosshair e
// Simple Edit. Escalas iguais as do mod: RenderDistance em % (100 = padrao), MeshDetail em %,
// FoliageDensity/ParticleRate em % (100 = padrao), ShadowQuality 0..6 (0 = do jogo), EffectsQuality
// 0..4 (0 = do jogo), CharacterDetail 0..4 (0 = Full), TextureBlur 0..15.

#include <string>

namespace CoreV2::CustomSettings
{
    // O struct se chama Data (e nao Settings) para nao colidir com o nome da variavel abaixo:
    // em C++ a variavel com o mesmo nome do tipo esconde o tipo.
    struct Data
    {
        // Resolucao esticada (a do monitor nao muda).
        bool bCustomResolution = false;
        int ResolutionWidth = 1440;
        int ResolutionHeight = 1080;

        // Video.
        bool bPerformanceMode = false;

        // View Distance & Detail.
        int RenderDistance = 100;   // %  (10..200)
        int TextureBlur = 0;        // 0..15
        int MeshDetail = 100;       // %  (10..1000)
        int CharacterDetail = 0;    // 0 Full .. 4 Potato
        int FoliageDensity = 100;   // %  (0..100)

        // Shadows & Lighting.
        int ShadowQuality = 0;      // 0 Game, 1 Off, 2..6 = 128<<(n-2) px
        bool bAmbientOcclusion = true;
        bool bVolumetricFog = true;
        bool bFog = true;
        bool bReflections = true;

        // Effects & Post Processing.
        int EffectsQuality = 0;     // 0 Game .. 4 Epic
        int ParticleRate = 100;     // %  (0..100)
        bool bBloom = true;
        bool bMotionBlur = true;
        bool bDepthOfField = true;
        bool bLensFlares = true;

        // Building (Simple Edit fica de fora).
        bool bDisablePreEdits = false;
        bool bResetOnRelease = false;

        // Preferred Item Slots.
        bool bPreferredSlots = false;
        int LoadoutSlot[5] = { 0, 0, 0, 0, 0 };
    };

    extern Data Settings;
    extern volatile long SettingsVersion;

    bool Load();
    bool Save();
    std::wstring FilePath();
}
