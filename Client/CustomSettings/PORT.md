# Porte do ogfn-custom-settings (12.41) para o Client do GhostGS-V2

Origem: `kkaaaarll/ogfn-custom-settings`, branch `12.41`, `src/SettingsTab.cpp` (~145 KB).

## O que o mod faz

Reaproveita as classes nativas de settings do 12.41 (nao cria widget novo):

1. hooka o slot `OnInitialize` da vtable de `UFortGameSettingRegistry`;
2. cria `FortSettingCollection` via `StaticConstructObject`, com subcolecoes (Camera, Resolution,
   View Distance & Detail, Shadows & Lighting, Effects & Post Processing, Building, Crosshair);
3. adiciona linhas com `FortSettingValueDiscreteDynamic_Bool` / `_Number` /
   `FortSettingValueScalarDynamic`, cada uma com um data source proprio (vtable de 6 slots:
   Resolve/Get/Set nos slots 2/3/4);
4. hooka o `ProcessEvent` de `UFortOptionsMenu` e re-adiciona a aba a cada abertura
   (`RegisterFortTab` em `FortTabListWidgetBase`, content widget via `CreateWidget`, icone do
   `TabIcon.h`);
5. filtra a colecao na pagina patchando a vtable de `FortOptionsTab_NewSystemShim` (slots
   0x99/0x9A);
6. aplica os valores por `ExecuteConsoleCommand` (`KismetSystemLibrary`) — cvars abaixo.

## Tabela Tellurium -> Core (GhostGS-V2)

| Mod (Tellurium) | GhostGS-V2 |
| --- | --- |
| `At<T>(rva)` | `Natives` / ponteiro direto (as RVAs ficam em `Settings1241.h`) |
| `ProcessEvent` | `Natives::ProcessEventIndex` + `Reflection::FParams` |
| `FindClass/FindObject/FindFunction` | `Reflection::FTypeInfo` / `FFunctionInfo` (`DefineUnrealClass`, `DefineUFunction`) |
| `StaticConstructObject` | `Natives::StaticConstructObject_Internal` |
| `FStr` / `MakeString` | `FString` do Core (`FName_ToString`, `FName_Construct`) |
| `FText` / `MakeText` | `MakeTextRva` / `AssignTextRva` (continuam por RVA) |
| `Tellurium::Unreal::FMemory::Free` | equivalente do Core |
| `KeepAlive` / `SerialAt` | `Natives::GUObjectArray` / `FUObjectArray_*` |
| `Log` | `Log::Info` |

## Cvars usadas

`r.ScreenPercentage`, `t.MaxFPS`, `sg.ViewDistanceQuality`, `r.ViewDistanceScale`,
`r.MipMapLODBias`, `r.StaticMeshLODDistanceScale`, `r.Shadow.MaxResolution`, `sg.EffectsQuality`,
`foliage.DensityScale`, `grass.densityscale`, `r.EmitterSpawnRateScale`, `r.Fog`,
`r.VolumetricFog`, `r.AmbientOcclusionLevels`, `r.BloomQuality`, `r.MotionBlurQuality`,
`r.DepthOfFieldQuality`, `r.LensFlareQuality`, `r.SSR.Quality`, `r.Streaming.PoolSize`.

## Corte para o GhostGS-V2

Fora do port (decisao do usuario): FOV, crosshair e Simple Edit.
Ficam: graficos, resolucao esticada, sombras, efeitos, video/FPS, Disable Pre-Edits,
Reset on Release, Preferred Slots.

## Pendencia

Os ~20 RVAs de `Settings1241.h` sao fixos do build 12.41 (CL-12905909). Alternativa mais segura:
converter para o `Finder` do Core (resolve por padrao/string). Decidir antes de portar o
`SettingsTab.cpp` inteiro.
