#pragma once

// Valores do mod de settings do cliente (aba nova nas Configuracoes).
//
// Porte de kkaaaarll/ogfn-custom-settings (12.41) para o Client do GhostGS-V2, sem FOV, crosshair e
// Simple Edit. Este arquivo nao depende de engine: so valores e o client.ini.
//
// Gravado em %LOCALAPPDATA%\CoreV2\client.ini, uma chave por linha. O caller (a aba) marca
// SettingsVersion++ quando muda algo e chama Save() com atraso (o mod salva um instante depois do
// ultimo ajuste, para arrastar um slider nao escrever o arquivo a cada passo).

#include <string>

namespace CoreV2::CustomSettings
{
    struct Settings
    {
        int SettingsVersion = 0;

        // Resolucao esticada (a do monitor nao muda).
        bool bStretchedResolution = false;
        int ResolutionX = 1440;
        int ResolutionY = 1080;

        // Graficos: distancia e detalhe.
        bool bViewDistance = false;
        float ViewDistanceScale = 1.0f;
        float MeshSimplify = 1.0f;
        bool bCharacterDetail = false;
        float TextureBlur = 0.0f;
        float GrassDensity = 1.0f;

        // Sombras e luz.
        float ShadowResolution = 1.0f;
        bool bAmbientOcclusion = false;
        bool bVolumetricFog = false;
        bool bFog = false;
        bool bReflections = false;

        // Efeitos e pos-processamento.
        int EffectsQuality = 3;
        float ParticleAmount = 1.0f;
        bool bBloom = false;
        bool bMotionBlur = false;
        bool bDepthOfField = false;
        bool bLensFlares = false;

        // Construcao (Simple Edit fica de fora).
        bool bDisablePreEdits = false;
        bool bResetOnRelease = false;

        // Video.
        bool bPerformanceGraphicsQuality = false;
        int FrameRateLimit = 60;

        // Preferred Item Slots: 5 slots, 0 = nenhum.
        int PreferredSlots[5] = { 0, 0, 0, 0, 0 };
    };

    extern Settings Settings;

    bool Load();
    bool Save();
    std::wstring FilePath();
}
