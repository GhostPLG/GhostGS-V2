#pragma once

// RVAs e offsets do exe 12.41 (++Fortnite+Release-12.41-CL-12905909) usados pela aba de
// configuracoes do cliente. Extraidos de kkaaaarll/ogfn-custom-settings (branch 12.41,
// src/SettingsTab.cpp).
//
// ATENCAO: sao especificos deste build. Se o exe mudar, nada disso vale.
//
// Nao ha RVA de GWorld aqui de proposito: o ponteiro de UWorld e obtido pelo LocalPlayer que o
// proprio hook do registry recebe (OnInitialize(Registry, LocalPlayer)), que e dado confiavel.
// (Um GWorldRva chutado fazia o comando de console usar um world invalido e derrubava o jogo.)

#include <cstdint>

namespace CoreV2::Settings1241
{
    // Slot da vtable de UObject para ProcessEvent (UE 4.25 / 12.41). O Core resolve
    // Natives::ProcessEventIndex por padrao; quando ele fica -1 (visto neste client) usamos este.
    inline constexpr int32_t ProcessEventIndex = 0x210 / 8;

    // --- registry de settings (UFortGameSettingRegistry) ---
    inline constexpr int OnInitializeIndex = 616 / 8;
    inline constexpr uint64_t OnInitializeRva = 0x4F70B80;
    inline constexpr uint64_t RegisterSettingRva = 0x4FB0560;
    inline constexpr uint64_t FindSettingByDevNameRva = 0x4F93490;

    // --- construcao de objeto / texto ---
    inline constexpr uint64_t GetTransientPackageRva = 0x2DC47B0;
    inline constexpr uint64_t StaticConstructObjectRva = 0x2E1B370;
    inline constexpr uint64_t MakeTextRva = 0x2B314D0;
    inline constexpr uint64_t AssignTextRva = 0x774120;

    // --- linhas de setting ---
    inline constexpr uint64_t InitializeRva = 0x4F30690;
    inline constexpr uint64_t AddSettingRva = 0x4F227F0;
    inline constexpr uint64_t SetGetterRva = 0x4F73EA0;
    inline constexpr uint64_t SetSetterRva = 0x4F73F40;
    inline constexpr uint64_t AddOptionRva = 0x4F22320;
    inline constexpr uint64_t SetBoolDefaultRva = 0x4F735B0;
    inline constexpr uint64_t SetDefaultStringRva = 0x4F736E0;

    // --- data source (controller proprio da linha) ---
    inline constexpr uint64_t StringArrayCtorRva = 0xAF75F0;
    inline constexpr uint64_t MakeDataSourceRva = 0x4D83170;
    inline constexpr uint64_t DataSourceVTableRva = 0x6C8F1D8;
    inline constexpr int DataSourceVTableSize = 6;
    inline constexpr uint64_t SetDisplayFormatRva = 0x4F73DA0;
    inline constexpr uint64_t SourceAsIntegerRva = 0x7C25470;

    // --- aba / shim ---
    inline constexpr int ShimFilterIndex = 0x9A;
    inline constexpr int ShimCheckIndex = 0x99;
    inline constexpr uint64_t ShimCheckRva = 0x4DB2160;
    inline constexpr uint64_t AddToFilterRva = 0x4F22870;

    // --- offsets de membro ---
    inline constexpr uint32_t SettingDevName = 0x68;
    inline constexpr uint32_t SettingDisplayName = 0x78;
    inline constexpr uint32_t SettingDescription = 0x90;
    inline constexpr uint32_t SettingHasDescription = 0xC8;
    inline constexpr uint32_t ScalarGetter = 0x110;
    inline constexpr uint32_t ScalarSetter = 0x120;
    inline constexpr uint32_t ScalarDefault = 0x130;
    inline constexpr uint32_t ScalarRange = 0x148;
    inline constexpr uint32_t ScalarStep = 0x168;
    inline constexpr uint32_t ShimRegistry = 0x318;
    inline constexpr uint32_t MenuTabList = 0x4A0;
    inline constexpr uint32_t MenuSwitcher = 0x4A8;
    inline constexpr uint32_t TabListPreregistered = 0x350;
    inline constexpr uint32_t TabInfoSize = 0xC8;
    inline constexpr uint32_t TabInfoLabel = 0x10;
    inline constexpr uint32_t TabInfoButtonType = 0xB0;
    inline constexpr uint32_t TabInfoCreatedContent = 0xC0;
    inline constexpr uint32_t LabelInfoSize = 0xA0;
    inline constexpr uint32_t LabelIcon = 0x18;
    inline constexpr uint32_t BrushSize = 0x88;
    inline constexpr uint32_t UserWidgetTree = 0x1A8;
    inline constexpr uint32_t TreeRoot = 0x28;
    inline constexpr uint32_t ActivatableIsActive = 0x288;
    inline constexpr uint32_t PanelSlots = 0x108;
    inline constexpr uint32_t SwitcherActiveIndex = 0x120;
    inline constexpr uint32_t SlotContent = 0x30;
}
