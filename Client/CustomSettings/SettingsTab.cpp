#include "SettingsTab.h"
#include "Settings1241.h"
#include "SettingsEngine.h"
#include "CustomSettings.h"
#include "SettingsExtras.h"

#include <windows.h>
#include <cstdio>
#include <cmath>
#include <cwchar>
#include <cstring>

namespace CoreV2::SettingsTab
{
    using namespace CoreV2::Settings;

    namespace
    {
        using OnInitializeFn = void(__fastcall*)(UObj*, UObj*);
        using MenuEventFn = void(__fastcall*)(UObj*, UObj*, void*);
        using FilterFn = void(__fastcall*)(UObj*, void*);

        OnInitializeFn OriginalOnInitialize = nullptr;
        MenuEventFn OriginalMenuProcessEvent = nullptr;
        bool bBuilt = false;

        void ApplyResolution();
        void ApplyGraphics(bool bDefaults = false);
        void ApplyPerformance();
        void ApplyAll();

        constexpr const wchar_t* TopDevName = L"CoreV2Collection";
        constexpr const wchar_t* TopDisplay = L"CoreV2";
        constexpr const wchar_t* TabLabel = L"CoreV2";
        constexpr const wchar_t* TabDevName = L"CoreV2Tab";

        // Offsets do menu/abas (12.41), nao incluidos em Settings1241.h
        constexpr uint32_t TabListRegistered = 0x2B8;
        constexpr uint32_t RegisteredElementSize = 0x28;

        struct FTextBuf { uint8_t Bytes[0x20]{}; };
        struct FTArray { void* Data; int32_t Num; int32_t Max; };
        struct FStringRange { FStr* Begin; FStr* End; };
        struct FSharedRef { void* Object; uint8_t* Controller; };

        enum ESetting
        {
            CustomResolution = 0, ResolutionWidth, ResolutionHeight, PerformanceMode,
            GRenderDistance, GTextureBlur, GMeshDetail, GCharacterDetail, GShadows, GEffects, GFoliage, GParticles,
            GFog, GVolumetricFog, GAmbientOcclusion, GBloom, GMotionBlur, GDepthOfField, GLensFlares, GReflections,
            DisablePreEdits, ResetOnRelease,
            PreferredSlots, LoadoutSlot1, LoadoutSlot2, LoadoutSlot3, LoadoutSlot4, LoadoutSlot5,
            SettingCount
        };

        constexpr float MinResolutionHeight = 600.f, MaxResolutionHeight = 2160.f;
        constexpr float MinResolutionWidth = 640.f, MaxResolutionWidth = 3840.f;
        constexpr int MaxFormattedNumber = 4095;

        // classes
        UObj* CollectionClass = nullptr;
        UObj* BoolClass = nullptr;
        UObj* NumberClass = nullptr;
        UObj* ScalarClass = nullptr;
        UObj* ConsoleLibrary = nullptr;
        UObj* ConsoleFunction = nullptr;
        UObj* OptionsMenuClass = nullptr;
        UObj* ShimClass = nullptr;
        UObj* WidgetLibrary = nullptr;
        UObj* CreateWidgetFunc = nullptr;
        UObj* AddChildFunc = nullptr;
        UObj* HasChildFunc = nullptr;
        UObj* RegisterFortTabFunc = nullptr;

        void* DataSourceVTables[SettingCount][Settings1241::DataSourceVTableSize]{};

        // Contadores de diagnostico (para nao inundar o log com os getters)
        volatile long GetCount[SettingCount]{};

        // LocalPlayer recebido do hook do registry (dado confiavel). Serve de world context para o
        // comando de console. NAO lemos GWorld por RVA: o valor que eu tinha era um chute, o
        // ExecuteConsoleCommand recebia um world invalido e o jogo morria com access violation.
        UObj* volatile GameLocalPlayer = nullptr;

        // Versao das configuracoes ja aplicadas (para nao reenviar os comandos a cada tick).
        volatile long LastAppliedVersion = -1;

        // estado da aba
        volatile bool bAddingTab = false;
        bool bInMenuHook = false;
        bool bInFilterHook = false;
        FName TabName{};
        UObj* volatile OurContent = nullptr;
        volatile int32_t OurContentIndex = 0, OurContentSerial = 0;
        UObj* volatile OurMenu = nullptr;
        volatile int32_t OurMenuIndex = 0, OurMenuSerial = 0;
        UObj* HandledMenu = nullptr;
        int32_t HandledMenuSerial = 0;
        bool bGaveUp = false;
        UObj* LastLoggedMenu = nullptr;
        bool bLoggedNoWorld = false;

        // O shim e compartilhado por varias abas: em partida o menu pode emprestar uma classe
        // diferente da usada no lobby. Guardamos a vtable patcheada e o filtro original de
        // CADA classe, senao a pagina da CoreV2 cai no filtro original da outra aba.
        constexpr int MaxShimVTables = 16;
        void** PatchedShimVTables[MaxShimVTables]{};
        FilterFn OriginalFilters[MaxShimVTables]{};
        volatile long PatchedShimCount = 0;

        FilterFn OriginalFilterFor(void** VTable)
        {
            for (long i = 0; i < PatchedShimCount; i++)
                if (PatchedShimVTables[i] == VTable) return OriginalFilters[i];
            return PatchedShimCount ? OriginalFilters[0] : nullptr;
        }

        // Estados de filtro para os quais a colecao ja foi adicionada (evita adicionar de novo
        // quando o jogo refaz o filtro; e impede que uma reentrada vire laco).
        constexpr int MaxFilterStates = 32;
        void* SeenFilterStates[MaxFilterStates]{};
        int SeenFilterStateCount = 0;

        bool HasSeenFilterState(void* State)
        {
            for (int i = 0; i < SeenFilterStateCount; ++i)
                if (SeenFilterStates[i] == State) return true;
            return false;
        }

        void RememberFilterState(void* State)
        {
            if (SeenFilterStateCount >= MaxFilterStates) return;
            SeenFilterStates[SeenFilterStateCount++] = State;
        }

        bool GiveUp() { bGaveUp = true; return true; }

        // ------------------------------------------------------------------
        // Filtro de excecao de verdade (so na expressao do __except).
        // ------------------------------------------------------------------
        int LogCrash(EXCEPTION_POINTERS* E, const char* What)
        {
            auto Record = E->ExceptionRecord;
            auto Address = (uint64_t)Record->ExceptionAddress;
            HMODULE Module = nullptr;
            GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                (LPCSTR)Address, &Module);
            char Path[MAX_PATH] = "?";
            if (Module) GetModuleFileNameA(Module, Path, MAX_PATH);
            auto Slash = strrchr(Path, '\\');
            auto C = E->ContextRecord;
            Log(L"[Settings] FALHA em %hs: codigo 0x%08X em %hs+0x%llX (endereco 0x%llX)",
                What, Record->ExceptionCode,
                Slash ? Slash + 1 : Path,
                (unsigned long long)(Address - (uint64_t)Module),
                (unsigned long long)Address);
            Log(L"[Settings]   rcx=%llX rdx=%llX r8=%llX r9=%llX rax=%llX rbx=%llX",
                (unsigned long long)C->Rcx, (unsigned long long)C->Rdx, (unsigned long long)C->R8,
                (unsigned long long)C->R9, (unsigned long long)C->Rax, (unsigned long long)C->Rbx);
            return EXCEPTION_EXECUTE_HANDLER;
        }

        void Step(const wchar_t* Text) { Log(L"[Settings] passo: %ls", Text); }

        UObj* LocalPlayerObject() { return GameLocalPlayer; }

        bool IsAliveAt(UObj* Object, int32_t Index, int32_t Serial)
        {
            return Object && ObjectAt(Index) == Object && SerialAt(Index) == Serial;
        }

        float Snap(float Value, float Min, float Max, float Step_)
        {
            Value = Value < Min ? Min : Value > Max ? Max : Value;
            return Min + roundf((Value - Min) / Step_) * Step_;
        }

        bool* BoolFor(int Id)
        {
            auto& S = CoreV2::CustomSettings::Settings;
            switch (Id)
            {
            case CustomResolution: return &S.bCustomResolution;
            case PerformanceMode: return &S.bPerformanceMode;
            case DisablePreEdits: return &S.bDisablePreEdits;
            case ResetOnRelease: return &S.bResetOnRelease;
            case PreferredSlots: return &S.bPreferredSlots;
            case GFog: return &S.bFog;
            case GVolumetricFog: return &S.bVolumetricFog;
            case GAmbientOcclusion: return &S.bAmbientOcclusion;
            case GBloom: return &S.bBloom;
            case GMotionBlur: return &S.bMotionBlur;
            case GDepthOfField: return &S.bDepthOfField;
            case GLensFlares: return &S.bLensFlares;
            case GReflections: return &S.bReflections;
            default: return nullptr;
            }
        }

        bool IsBool(int Id) { return BoolFor(Id) != nullptr; }
        bool IsGraphics(int Id) { return Id >= GRenderDistance && Id <= GReflections; }

        void ValueString(int Id, wchar_t (&Out)[32])
        {
            auto& S = CoreV2::CustomSettings::Settings;
            if (IsBool(Id))
            {
                wcscpy_s(Out, *BoolFor(Id) ? L"true" : L"false");
                return;
            }
            float Value = 0;
            switch (Id)
            {
            case ResolutionHeight: Value = Snap((float)S.ResolutionHeight, MinResolutionHeight, MaxResolutionHeight, 10); break;
            case ResolutionWidth: Value = Snap((float)S.ResolutionWidth, MinResolutionWidth, MaxResolutionWidth, 10); break;
            case GRenderDistance: Value = Snap((float)S.RenderDistance, 10, 200, 5); break;
            case GTextureBlur: Value = Snap((float)S.TextureBlur, 0, 15, 1); break;
            case GMeshDetail: Value = Snap((float)S.MeshDetail, 10, 1000, 10); break;
            case GCharacterDetail: Value = Snap((float)S.CharacterDetail, 0, 4, 1); break;
            case GShadows: Value = Snap((float)S.ShadowQuality, 0, 6, 1); break;
            case GEffects: Value = Snap((float)S.EffectsQuality, 0, 4, 1); break;
            case GFoliage: Value = Snap((float)S.FoliageDensity, 0, 100, 5); break;
            case GParticles: Value = Snap((float)S.ParticleRate, 0, 100, 5); break;
            case LoadoutSlot1: case LoadoutSlot2: case LoadoutSlot3: case LoadoutSlot4: case LoadoutSlot5:
                Value = Snap((float)S.LoadoutSlot[Id - LoadoutSlot1], 0, 8, 1); break;
            default: break;
            }
            swprintf_s(Out, L"%f", (double)Value);
        }

        bool FindConsoleFunction()
        {
            if (!ConsoleFunction) ConsoleFunction = FindFunction(L"ExecuteConsoleCommand", L"KismetSystemLibrary");
            if (!ConsoleLibrary) ConsoleLibrary = FindObject(L"Default__KismetSystemLibrary");
            return ConsoleFunction && ConsoleLibrary;
        }

        void RunConsoleCommand(const wchar_t* Command)
        {
            if (!FindConsoleFunction())
            {
                Log(L"[Settings] console: sem funcao ExecuteConsoleCommand");
                return;
            }
            auto Context = LocalPlayerObject();
            if (!Context)
            {
                if (!bLoggedNoWorld)
                {
                    bLoggedNoWorld = true;
                    Log(L"[Settings] sem LocalPlayer para o contexto do comando de console");
                }
                return;
            }
            __try
            {
                struct { UObj* WorldContextObject; FStr Command; UObj* SpecificPlayer; } Params{};
                Params.WorldContextObject = Context;
                Params.Command = MakeString(Command);
                Params.SpecificPlayer = nullptr;
                ProcessEvent(ConsoleLibrary, ConsoleFunction, &Params);
                FreeString(Params.Command);
            }
            __except (LogCrash(GetExceptionInformation(), "rodando comando de console"))
            {
                return;
            }
        }

        void SetValueFromString(int Id, const wchar_t* Text)
        {
            auto& S = CoreV2::CustomSettings::Settings;
            wchar_t Before[32];
            ValueString(Id, Before);
            bool b = Text && (Text[0] == L't' || Text[0] == L'T');
            float Value = Text ? (float)_wtof(Text) : 0.f;
            if (auto Bool = BoolFor(Id)) *Bool = b;
            switch (Id)
            {
            case ResolutionHeight: S.ResolutionHeight = (int)Snap(Value, MinResolutionHeight, MaxResolutionHeight, 10); break;
            case ResolutionWidth: S.ResolutionWidth = (int)Snap(Value, MinResolutionWidth, MaxResolutionWidth, 10); break;
            case GRenderDistance: S.RenderDistance = (int)Snap(Value, 10, 200, 5); break;
            case GTextureBlur: S.TextureBlur = (int)Snap(Value, 0, 15, 1); break;
            case GMeshDetail: S.MeshDetail = (int)Snap(Value, 10, 1000, 10); break;
            case GCharacterDetail: S.CharacterDetail = (int)Snap(Value, 0, 4, 1); break;
            case GShadows: S.ShadowQuality = (int)Snap(Value, 0, 6, 1); break;
            case GEffects: S.EffectsQuality = (int)Snap(Value, 0, 4, 1); break;
            case GFoliage: S.FoliageDensity = (int)Snap(Value, 0, 100, 5); break;
            case GParticles: S.ParticleRate = (int)Snap(Value, 0, 100, 5); break;
            case LoadoutSlot1: case LoadoutSlot2: case LoadoutSlot3: case LoadoutSlot4: case LoadoutSlot5:
                S.LoadoutSlot[Id - LoadoutSlot1] = (int)Snap(Value, 0, 8, 1); break;
            default: break;
            }
            wchar_t After[32];
            ValueString(Id, After);
            Log(L"[Settings] set id=%d: %ls -> %ls", Id, Before, After);
            if (wcscmp(Before, After) == 0) return;
            InterlockedIncrement(&CoreV2::CustomSettings::SettingsVersion);
            CoreV2::CustomSettings::Save();
            ApplyAll();
        }

        bool __fastcall DataSourceResolve(void*, void*) { return true; }

        template <int Id>
        FStr* __fastcall DataSourceGet(void*, FStr* Out, void*)
        {
            __try
            {
                wchar_t Text[32];
                ValueString(Id, Text);
                if (InterlockedIncrement(&GetCount[Id]) <= 3)
                    Log(L"[Settings] get id=%d -> %ls", Id, Text);
                *Out = MakeString(Text);
            }
            __except (LogCrash(GetExceptionInformation(), "DataSourceGet"))
            {
                if (Out) *Out = MakeString(L"0");
            }
            return Out;
        }

        template <int Id>
        void __fastcall DataSourceSet(void*, void*, FStr* Value)
        {
            __try
            {
                SetValueFromString(Id, Value ? Value->Data : nullptr);
            }
            __except (LogCrash(GetExceptionInformation(), "DataSourceSet"))
            {
            }
        }

        template <int Id>
        void FillVTable()
        {
            auto Original = At<void**>(Settings1241::DataSourceVTableRva);
            for (int i = 0; i < Settings1241::DataSourceVTableSize; i++)
                DataSourceVTables[Id][i] = Original[i];
            DataSourceVTables[Id][2] = (void*)&DataSourceResolve;
            DataSourceVTables[Id][3] = (void*)&DataSourceGet<Id>;
            DataSourceVTables[Id][4] = (void*)&DataSourceSet<Id>;
        }

        void FillVTables()
        {
            FillVTable<CustomResolution>(); FillVTable<ResolutionWidth>(); FillVTable<ResolutionHeight>();
            FillVTable<PerformanceMode>();
            FillVTable<GRenderDistance>(); FillVTable<GTextureBlur>(); FillVTable<GMeshDetail>();
            FillVTable<GCharacterDetail>(); FillVTable<GShadows>(); FillVTable<GEffects>(); FillVTable<GFoliage>();
            FillVTable<GParticles>(); FillVTable<GFog>(); FillVTable<GVolumetricFog>(); FillVTable<GAmbientOcclusion>();
            FillVTable<GBloom>(); FillVTable<GMotionBlur>(); FillVTable<GDepthOfField>(); FillVTable<GLensFlares>();
            FillVTable<GReflections>(); FillVTable<DisablePreEdits>(); FillVTable<ResetOnRelease>();
            FillVTable<PreferredSlots>(); FillVTable<LoadoutSlot1>(); FillVTable<LoadoutSlot2>();
            FillVTable<LoadoutSlot3>(); FillVTable<LoadoutSlot4>(); FillVTable<LoadoutSlot5>();
        }

        FSharedRef MakeDataSource(int Id)
        {
            FStr Segment = MakeString(L"CoreV2");
            FStringRange Range{ &Segment, &Segment + 1 };
            FTArray Array{};
            At<void*(*)(FTArray*, FStringRange*)>(Settings1241::StringArrayCtorRva)(&Array, &Range);
            auto Controller = At<uint8_t*(*)(FTArray*)>(Settings1241::MakeDataSourceRva)(&Array);
            if (!Controller) return { nullptr, nullptr };

            auto Object = Controller + 16;
            if (!*(void**)(Object + 8))
            {
                *(void**)(Object + 8) = Object;
                *(void**)(Object + 16) = Controller;
                InterlockedIncrement((volatile long*)(Controller + 12));
            }
            *(void***)Object = DataSourceVTables[Id];
            return { Object, Controller };
        }

        bool EnsureClasses()
        {
            if (!CollectionClass) CollectionClass = FindClass(L"FortSettingCollection");
            if (!BoolClass) BoolClass = FindClass(L"FortSettingValueDiscreteDynamic_Bool");
            if (!NumberClass) NumberClass = FindClass(L"FortSettingValueDiscreteDynamic_Number");
            if (!ScalarClass) ScalarClass = FindClass(L"FortSettingValueScalarDynamic");
            if (!CollectionClass || !BoolClass || !NumberClass)
            {
                Log(L"[Settings] classes de settings nao encontradas (col=%p bool=%p num=%p)", CollectionClass, BoolClass, NumberClass);
                return false;
            }
            return true;
        }

        bool EnsureMenuClasses()
        {
            if (!OptionsMenuClass) OptionsMenuClass = FindClass(L"FortOptionsMenu");
            if (!ShimClass) ShimClass = FindClass(L"FortOptionsTab_NewSystemShim");
            if (!WidgetLibrary) WidgetLibrary = FindObject(L"Default__WidgetBlueprintLibrary");
            if (!CreateWidgetFunc) CreateWidgetFunc = FindFunction(L"Create", L"WidgetBlueprintLibrary");
            if (!AddChildFunc) AddChildFunc = FindFunction(L"AddChild", L"PanelWidget");
            if (!HasChildFunc) HasChildFunc = FindFunction(L"HasChild", L"PanelWidget");
            if (!RegisterFortTabFunc) RegisterFortTabFunc = FindFunction(L"RegisterFortTab", L"FortTabListWidgetBase");
            if (!OptionsMenuClass || !ShimClass || !WidgetLibrary || !CreateWidgetFunc || !AddChildFunc ||
                !HasChildFunc || !RegisterFortTabFunc)
            {
                Log(L"[Settings] classes do menu faltando (menu=%p shim=%p lib=%p create=%p add=%p has=%p tab=%p)",
                    OptionsMenuClass, ShimClass, WidgetLibrary, CreateWidgetFunc, AddChildFunc, HasChildFunc, RegisterFortTabFunc);
                return false;
            }
            return true;
        }

        UObj* ClassDefaultObjectOf(UObj* Class)
        {
            if (!Class) return nullptr;
            wchar_t Name[256];
            NameToString(Class->Name, Name, _countof(Name));
            wchar_t Full[300];
            swprintf_s(Full, L"Default__%s", Name);
            return FindObject(Full);
        }

        UObj* NewSetting(UObj* Class)
        {
            using StaticConstructObjectFn = UObj*(*)(UObj*, UObj*, FName, uint32_t, uint32_t, UObj*, bool, void*, bool);
            auto Outer = At<UObj*(*)()>(Settings1241::GetTransientPackageRva)();
            if (!Outer) return nullptr;
            auto Object = At<StaticConstructObjectFn>(Settings1241::StaticConstructObjectRva)(
                Class, Outer, FName{}, 0, 0, nullptr, false, nullptr, false);
            if (Object) KeepAlive(Object);
            return Object;
        }

        FTextBuf Text(const wchar_t* Value, const wchar_t* Key)
        {
            FTextBuf Out{};
            using MakeTextFn = void(*)(FTextBuf*, const wchar_t*, const wchar_t*, const wchar_t*);
            At<MakeTextFn>(Settings1241::MakeTextRva)(&Out, Value, L"CoreV2", Key);
            return Out;
        }

        void Name(UObj* Setting, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description)
        {
            auto Bytes = (uint8_t*)Setting;
            auto& Dev = *(FStr*)(Bytes + Settings1241::SettingDevName);
            if (Dev.Data) FreeString(Dev);
            Dev = MakeString(DevName);

            wchar_t Key[96];
            swprintf_s(Key, L"%s_Name", DevName);
            auto Display = Text(DisplayName, Key);
            At<void(*)(void*, FTextBuf*)>(Settings1241::AssignTextRva)(Bytes + Settings1241::SettingDisplayName, &Display);

            if (Description)
            {
                swprintf_s(Key, L"%s_Description", DevName);
                auto Desc = Text(Description, Key);
                At<void(*)(void*, FTextBuf*)>(Settings1241::AssignTextRva)(Bytes + Settings1241::SettingDescription, &Desc);
                *(uint8_t*)(Bytes + Settings1241::SettingHasDescription) = 1;
            }
        }

        void Bind(UObj* Setting, int Id)
        {
            auto Source = MakeDataSource(Id);
            if (!Source.Object) return;
            At<void(*)(UObj*, FSharedRef*)>(Settings1241::SetGetterRva)(Setting, &Source);
            At<void(*)(UObj*, FSharedRef*)>(Settings1241::SetSetterRva)(Setting, &Source);
        }

        UObj* NewCollection(const wchar_t* DevName, const wchar_t* DisplayName)
        {
            auto Collection = NewSetting(CollectionClass);
            if (Collection) Name(Collection, DevName, DisplayName, nullptr);
            return Collection;
        }

        void AddBool(UObj* Parent, int Id, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description, bool bDefault)
        {
            auto Setting = NewSetting(BoolClass);
            if (!Setting) return;
            Name(Setting, DevName, DisplayName, Description);
            Bind(Setting, Id);
            At<void(*)(UObj*, bool)>(Settings1241::SetBoolDefaultRva)(Setting, bDefault);
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Parent, Setting);
        }

        void AddNumber(UObj* Parent, int Id, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description,
            float Min, float Max, float Step_, float Default, const wchar_t* const* Labels = nullptr)
        {
            auto Setting = NewSetting(NumberClass);
            if (!Setting) return;
            Name(Setting, DevName, DisplayName, Description);
            Bind(Setting, Id);
            int Count = (int)roundf((Max - Min) / Step_) + 1;
            for (int Index = 0; Index < Count; Index++)
            {
                float Value = Min + Index * Step_;
                wchar_t Label[32], Key[96], ValueText[32];
                if (Labels) wcscpy_s(Label, Labels[Index]);
                else swprintf_s(Label, L"%g", Value);
                swprintf_s(Key, L"%s_Option%d", DevName, Index);
                swprintf_s(ValueText, L"%f", (double)Value);
                auto OptionValue = MakeString(ValueText);
                auto OptionText = Text(_wcsdup(Label), _wcsdup(Key));
                At<void(*)(UObj*, FStr*, FTextBuf*)>(Settings1241::AddOptionRva)(Setting, &OptionValue, &OptionText);
            }
            wchar_t DefaultText[32];
            swprintf_s(DefaultText, L"%f", (double)Default);
            auto DefaultValue = MakeString(DefaultText);
            At<void(*)(UObj*, FStr*)>(Settings1241::SetDefaultStringRva)(Setting, &DefaultValue);
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Parent, Setting);
        }

        FTextBuf NumberTexts[MaxFormattedNumber + 1]{};
        bool bNumberTextsReady = false;

        FTextBuf* NumberText(int Value)
        {
            auto& Cached = NumberTexts[Value];
            if (!Cached.Bytes[0])
            {
                wchar_t Label[8], Key[32];
                swprintf_s(Label, L"%d", Value);
                swprintf_s(Key, L"CoreV2Number%d", Value);
                Cached = Text(_wcsdup(Label), _wcsdup(Key));
            }
            return &Cached;
        }

        void MakeNumberTexts()
        {
            if (bNumberTextsReady) return;
            bNumberTextsReady = true;
            for (int i = 0; i <= 200; i++) NumberText(i);
        }

        FTextBuf* __fastcall FormatWholeNumber(FTextBuf* Out, void*, double* Source, double*)
        {
            int Value = (int)lround(Source ? *Source : 0.0);
            Value = Value < 0 ? 0 : Value > MaxFormattedNumber ? MaxFormattedNumber : Value;
            *Out = *NumberText(Value);
            return Out;
        }

        UObj* AddScalar(UObj* Parent, int Id, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description,
            double Min, double Max, double Step_, double Default, int Format = 0)
        {
            if (!ScalarClass) return nullptr;
            MakeNumberTexts();
            auto Setting = NewSetting(ScalarClass);
            if (!Setting) return nullptr;
            auto S = (uint8_t*)Setting;
            Name(Setting, DevName, DisplayName, Description);
            auto Source = MakeDataSource(Id);
            if (!Source.Object) return nullptr;
            for (uint32_t Offset : { Settings1241::ScalarGetter, Settings1241::ScalarSetter })
            {
                *(void**)(S + Offset) = Source.Object;
                *(void**)(S + Offset + 8) = Source.Controller;
                InterlockedIncrement((volatile long*)(Source.Controller + 8));
            }
            *(double*)(S + Settings1241::ScalarDefault) = Default;
            *(S + Settings1241::ScalarDefault + 8) = 1;
            *(S + Settings1241::ScalarRange) = 1;
            *(double*)(S + Settings1241::ScalarRange + 8) = Min;
            *(S + Settings1241::ScalarRange + 0x10) = 1;
            *(double*)(S + Settings1241::ScalarRange + 0x18) = Max;
            *(double*)(S + Settings1241::ScalarStep) = Step_;
            alignas(16) uint8_t FormatData[0x40];
            memcpy(FormatData, At<void*>(Settings1241::SourceAsIntegerRva), sizeof(FormatData));
            if (Format != 1) *(void**)FormatData = (void*)&FormatWholeNumber;
            At<void(*)(UObj*, void*)>(Settings1241::SetDisplayFormatRva)(Setting, FormatData);
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Parent, Setting);
            return Setting;
        }

        int LastScreenPercentage = -1;

        void ApplyResolution()
        {
            auto& S = CoreV2::CustomSettings::Settings;
            int ScreenHeight = GetSystemMetrics(SM_CYSCREEN);
            if (ScreenHeight < 200) ScreenHeight = 1080;
            int Percent = 100;
            if (S.bCustomResolution)
            {
                Percent = (int)lroundf(100.f * (float)S.ResolutionHeight / (float)ScreenHeight);
                Percent = Percent < 10 ? 10 : Percent > 100 ? 100 : Percent;
            }
            else if (LastScreenPercentage < 0) return;
            if (Percent == LastScreenPercentage) return;
            LastScreenPercentage = Percent;
            wchar_t Command[48];
            swprintf_s(Command, L"r.ScreenPercentage %d", Percent);
            RunConsoleCommand(Command);
        }

        struct FGraphicsCommand { wchar_t Text[64]; int Group; };
        enum EQualityGroup { QViewDistance, QShadow, QPostProcess, QFoliage, QEffects, QTexture, QualityGroupCount };

        int GraphicsCommands(FGraphicsCommand (&Out)[24], bool (&Touched)[QualityGroupCount], bool bDefaults)
        {
            auto& S = CoreV2::CustomSettings::Settings;
            int Count = 0;
            auto Add = [&](int Group, const wchar_t* Format, double Value)
            {
                swprintf_s(Out[Count].Text, Format, Value);
                Out[Count].Group = Group;
                Count++;
                if (Group >= 0) Touched[Group] = true;
            };
            if (S.RenderDistance != 100) Add(QViewDistance, L"r.ViewDistanceScale %g", S.RenderDistance / 100.0);
            if (S.TextureBlur != 0) Add(-1, L"r.MipMapLODBias %g", S.TextureBlur);
            else if (bDefaults) Add(-1, L"r.MipMapLODBias %g", 0);
            if (S.MeshDetail != 100) Add(-1, L"r.StaticMeshLODDistanceScale %g", S.MeshDetail / 100.0);
            else if (bDefaults) Add(-1, L"r.StaticMeshLODDistanceScale %g", 1);
            if (S.CharacterDetail != 0) Add(-1, L"r.SkeletalMeshLODBias %g", S.CharacterDetail);
            else if (bDefaults) Add(-1, L"r.SkeletalMeshLODBias %g", 0);
            if (S.ShadowQuality == 1) Add(QShadow, L"r.ShadowQuality %g", 0);
            else if (S.ShadowQuality >= 2) Add(QShadow, L"r.Shadow.MaxResolution %g", 128 << (S.ShadowQuality - 2));
            else if (bDefaults) Add(QShadow, L"r.ShadowQuality %g", 3);
            if (S.EffectsQuality >= 1) Add(QEffects, L"sg.EffectsQuality %g", S.EffectsQuality - 1);
            else if (bDefaults) Add(QEffects, L"sg.EffectsQuality %g", 3);
            if (S.FoliageDensity != 100)
            {
                Add(QFoliage, L"foliage.DensityScale %g", S.FoliageDensity / 100.0);
                Add(QFoliage, L"grass.densityscale %g", S.FoliageDensity / 100.0);
            }
            else if (bDefaults)
            {
                Add(QFoliage, L"foliage.DensityScale %g", 1);
                Add(QFoliage, L"grass.densityscale %g", 1);
            }
            if (S.ParticleRate != 100) Add(-1, L"r.EmitterSpawnRateScale %g", S.ParticleRate / 100.0);
            else if (bDefaults) Add(-1, L"r.EmitterSpawnRateScale %g", 1);
            if (!S.bFog) Add(-1, L"r.Fog %g", 0);
            else if (bDefaults) Add(-1, L"r.Fog %g", 1);
            if (!S.bVolumetricFog) Add(QShadow, L"r.VolumetricFog %g", 0);
            else if (bDefaults) Add(QShadow, L"r.VolumetricFog %g", 1);
            if (!S.bAmbientOcclusion) Add(QPostProcess, L"r.AmbientOcclusionLevels %g", 0);
            else if (bDefaults) Add(QPostProcess, L"r.AmbientOcclusionLevels %g", 3);
            if (!S.bBloom) Add(QPostProcess, L"r.BloomQuality %g", 0);
            else if (bDefaults) Add(QPostProcess, L"r.BloomQuality %g", 5);
            if (!S.bMotionBlur) Add(QPostProcess, L"r.MotionBlurQuality %g", 0);
            else if (bDefaults) Add(QPostProcess, L"r.MotionBlurQuality %g", 4);
            if (!S.bDepthOfField) Add(QPostProcess, L"r.DepthOfFieldQuality %g", 0);
            else if (bDefaults) Add(QPostProcess, L"r.DepthOfFieldQuality %g", 2);
            if (!S.bLensFlares) Add(QPostProcess, L"r.LensFlareQuality %g", 0);
            else if (bDefaults) Add(QPostProcess, L"r.LensFlareQuality %g", 2);
            if (!S.bReflections) Add(QPostProcess, L"r.SSR.Quality %g", 0);
            else if (bDefaults) Add(QPostProcess, L"r.SSR.Quality %g", 3);
            return Count;
        }

        void ApplyGraphics(bool bDefaults)
        {
            if (!FindConsoleFunction()) return;
            FGraphicsCommand Commands[24];
            bool Touched[QualityGroupCount]{};
            int Count = GraphicsCommands(Commands, Touched, bDefaults);
            for (int i = 0; i < Count; i++) RunConsoleCommand(Commands[i].Text);
            if (Count) Log(L"[Settings] graphics: %d console settings", Count);
        }

        // Performance Mode: reduz tudo ao minimo via comandos de console. Ao desligar, reaplica
        // os valores escolhidos nas outras linhas (ApplyGraphics(true) + ApplyResolution).
        void ApplyPerformance()
        {
            auto& S = CoreV2::CustomSettings::Settings;
            if (!FindConsoleFunction()) return;
            if (!S.bPerformanceMode)
            {
                ApplyGraphics(true);
                LastScreenPercentage = -1;
                ApplyResolution();
                Log(L"[Settings] performance mode off");
                return;
            }
            static const wchar_t* Commands[] = {
                L"sg.ResolutionQuality 100",
                L"sg.ViewDistanceQuality 0",
                L"sg.AntiAliasingQuality 0",
                L"sg.ShadowQuality 0",
                L"sg.PostProcessQuality 0",
                L"sg.TextureQuality 0",
                L"sg.EffectsQuality 0",
                L"sg.FoliageQuality 0",
                L"sg.ShadingQuality 0",
                L"r.ShadowQuality 0",
                L"r.Shadow.MaxResolution 64",
                L"r.Shadow.CSM.MaxCascades 1",
                L"r.SSR.Quality 0",
                L"r.AmbientOcclusionLevels 0",
                L"r.PostProcessAAQuality 0",
                L"r.DepthOfFieldQuality 0",
                L"r.BloomQuality 0",
                L"r.LensFlareQuality 0",
                L"r.MotionBlurQuality 0",
                L"r.ViewDistanceScale 0.4",
                L"foliage.DensityScale 0",
                L"grass.densityscale 0",
                L"r.EmitterSpawnRateScale 0.25",
                L"r.MipMapLODBias 8",
                L"r.Streaming.PoolSize 500",
                L"r.Streaming.LimitPoolSizeToVRAM 1",
                L"r.DetailMode 0",
                L"r.ScreenPercentage 65",
            };
            for (const wchar_t* Command : Commands) RunConsoleCommand(Command);
            LastScreenPercentage = 65;
            Log(L"[Settings] performance mode on (%d console settings)", (int)(sizeof(Commands) / sizeof(Commands[0])));
        }

        // Aplica o conjunto de configuracoes quando ele mudou desde a ultima vez (ao abrir a aba,
        // ao mudar uma opcao ou ao entrar no jogo).
        void ApplyAll()
        {
            long Version = CoreV2::CustomSettings::SettingsVersion;
            if (Version == LastAppliedVersion) return;
            LastAppliedVersion = Version;
            Log(L"[Settings] aplicando configuracoes (versao %d)", (int)Version);
            auto& S = CoreV2::CustomSettings::Settings;
            if (S.bPerformanceMode)
            {
                ApplyPerformance();
            }
            else
            {
                ApplyResolution();
                ApplyGraphics(false);
            }
        }

        UObj* FindSettingByDevName(UObj* Registry, const wchar_t* DevName)
        {
            auto Dev = MakeString(DevName);
            auto Found = At<UObj*(*)(UObj*, FStr*)>(Settings1241::FindSettingByDevNameRva)(Registry, &Dev);
            FreeString(Dev);
            return Found;
        }

        void BuildCollection(UObj* Registry, UObj* LocalPlayer)
        {
            if (LocalPlayer) GameLocalPlayer = LocalPlayer;
            if (!EnsureClasses()) return;
            if (FindSettingByDevName(Registry, TopDevName)) { bBuilt = true; return; }
            FillVTables();

            auto Top = NewCollection(TopDevName, TopDisplay);
            if (!Top) return;
            At<void(*)(UObj*, UObj*)>(Settings1241::InitializeRva)(Top, LocalPlayer);

            auto Screen = NewCollection(L"CoreV2ResolutionCollection", L"Resolution");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Screen);
            AddBool(Screen, CustomResolution, L"CoreV2CustomResolution", L"Custom Resolution",
                L"Renders the game at the resolution below and stretches it to fill your screen. Your monitor's resolution is not changed.", false);
            AddScalar(Screen, ResolutionWidth, L"CoreV2ResolutionWidth", L"Width",
                L"Horizontal resolution used by Custom Resolution. Values lower than your screen's width stretch the image wider.", 640, 3840, 10, 1440);
            AddScalar(Screen, ResolutionHeight, L"CoreV2ResolutionHeight", L"Height",
                L"Vertical resolution used by Custom Resolution. Lower values may improve performance.", 600, 2160, 10, 1080);
            AddBool(Screen, PerformanceMode, L"CoreV2PerformanceMode", L"Performance Mode",
                L"Forces the lowest graphics settings to maximise frame rate. Turn off to go back to your chosen values.", false);

            auto Detail = NewCollection(L"CoreV2GraphicsDetail", L"View Distance & Detail");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Detail);
            if (!AddScalar(Detail, GRenderDistance, L"CoreV2RenderDistance", L"Render Distance",
                L"Adjusts the distance at which objects are visible. Lower values may improve performance.", 10, 200, 5, 100, 1))
                AddNumber(Detail, GRenderDistance, L"CoreV2RenderDistance", L"Render Distance", nullptr, 10, 200, 10, 100);
            if (!AddScalar(Detail, GMeshDetail, L"CoreV2MeshDetail", L"Mesh Simplify Distance",
                L"Adjusts how soon structures, trees and props switch to lower detail models. Higher values may improve performance.", 10, 1000, 10, 100, 1))
                AddNumber(Detail, GMeshDetail, L"CoreV2MeshDetail", L"Mesh Simplify Distance", nullptr, 10, 1000, 90, 100);
            static const wchar_t* CharacterLevels[] = { L"Full", L"Lower", L"Low", L"Lowest", L"Potato" };
            AddNumber(Detail, GCharacterDetail, L"CoreV2CharacterDetail", L"Character Detail",
                L"Adjusts the detail of player and character models. Lower detail may improve performance.", 0, 4, 1, 0, CharacterLevels);
            if (!AddScalar(Detail, GTextureBlur, L"CoreV2TextureBlur", L"Texture Blur (Potato)",
                L"Lowers the resolution of textures across the island. Higher values use less video memory and may improve performance.", 0, 15, 1, 0))
                AddNumber(Detail, GTextureBlur, L"CoreV2TextureBlur", L"Texture Blur (Potato)", nullptr, 0, 15, 1, 0);
            if (!AddScalar(Detail, GFoliage, L"CoreV2Foliage", L"Grass and Foliage",
                L"Adjusts how much grass and foliage is shown. Lower values may improve performance.", 0, 100, 5, 100, 1))
                AddNumber(Detail, GFoliage, L"CoreV2Foliage", L"Grass and Foliage", nullptr, 0, 100, 25, 100);

            auto Lighting = NewCollection(L"CoreV2GraphicsLighting", L"Shadows & Lighting");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Lighting);
            static const wchar_t* ShadowLevels[] = { L"Game", L"Off", L"128 px", L"256 px", L"512 px", L"1024 px", L"2048 px" };
            AddNumber(Lighting, GShadows, L"CoreV2Shadows", L"Shadows",
                L"Adjusts the quality of shadows. Game uses your Graphics Quality setting. Lower values may improve performance.", 0, 6, 1, 0, ShadowLevels);
            AddBool(Lighting, GAmbientOcclusion, L"CoreV2AmbientOcclusion", L"Ambient Occlusion", L"Toggles soft shadows where objects meet. Turning this off may improve performance.", true);
            AddBool(Lighting, GVolumetricFog, L"CoreV2VolumetricFog", L"Volumetric Fog", L"Toggles light shafts through fog. Turning this off may improve performance.", true);
            AddBool(Lighting, GFog, L"CoreV2Fog", L"Fog", L"Toggles the fog over the island. Turning this off may improve performance.", true);
            AddBool(Lighting, GReflections, L"CoreV2Reflections", L"Reflections", L"Toggles reflections on water and glass. Turning this off may improve performance.", true);

            auto Effects = NewCollection(L"CoreV2GraphicsEffects", L"Effects & Post Processing");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Effects);
            static const wchar_t* EffectLevels[] = { L"Game", L"Low", L"Medium", L"High", L"Epic" };
            AddNumber(Effects, GEffects, L"CoreV2Effects", L"Effects Quality",
                L"Adjusts the quality of visual effects such as explosions and the storm. Game uses your Graphics Quality setting. Lower values may improve performance.", 0, 4, 1, 0, EffectLevels);
            if (!AddScalar(Effects, GParticles, L"CoreV2Particles", L"Particle Amount",
                L"Adjusts how many particles effects create. Lower values may improve performance.", 0, 100, 5, 100, 1))
                AddNumber(Effects, GParticles, L"CoreV2Particles", L"Particle Amount", nullptr, 0, 100, 25, 100);
            AddBool(Effects, GBloom, L"CoreV2Bloom", L"Bloom", L"Toggles the glow around bright lights.", true);
            AddBool(Effects, GMotionBlur, L"CoreV2MotionBlur", L"Motion Blur", L"Toggles motion blur.", true);
            AddBool(Effects, GDepthOfField, L"CoreV2DepthOfField", L"Depth of Field", L"Toggles blurring of distant backgrounds.", true);
            AddBool(Effects, GLensFlares, L"CoreV2LensFlares", L"Lens Flares", L"Toggles lens flares from bright light sources.", true);

            auto Building = NewCollection(L"CoreV2BuildingCollection", L"Building");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Building);
            AddBool(Building, DisablePreEdits, L"CoreV2DisablePreEdits", L"Disable Pre-Edits",
                L"Prevents editing the building preview while in Building Mode.", false);
            AddBool(Building, ResetOnRelease, L"CoreV2ResetOnRelease", L"Reset on Release",
                L"When enabled, building edits are reset when the Reset Building Edit key is released.", false);

            auto Loadout = NewCollection(L"CoreV2LoadoutCollection", L"Preferred Item Slots");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Loadout);
            AddBool(Loadout, PreferredSlots, L"CoreV2PreferredSlots", L"Preferred Item Slots",
                L"When enabled, picked up weapons go to the slot chosen for their type.", false);
            static const wchar_t* SlotTypes[] = { L"Unassigned", L"Assault Rifle", L"Shotgun", L"SMG", L"Pistol",
                L"Sniper/Bow", L"Launcher", L"Utility", L"Consumable Item" };
            AddNumber(Loadout, LoadoutSlot1, L"CoreV2LoadoutSlot1", L"Slot 1", L"Weapon type that goes to slot 1.", 0, 8, 1, 0, SlotTypes);
            AddNumber(Loadout, LoadoutSlot2, L"CoreV2LoadoutSlot2", L"Slot 2", L"Weapon type that goes to slot 2.", 0, 8, 1, 0, SlotTypes);
            AddNumber(Loadout, LoadoutSlot3, L"CoreV2LoadoutSlot3", L"Slot 3", L"Weapon type that goes to slot 3.", 0, 8, 1, 0, SlotTypes);
            AddNumber(Loadout, LoadoutSlot4, L"CoreV2LoadoutSlot4", L"Slot 4", L"Weapon type that goes to slot 4.", 0, 8, 1, 0, SlotTypes);
            AddNumber(Loadout, LoadoutSlot5, L"CoreV2LoadoutSlot5", L"Slot 5", L"Weapon type that goes to slot 5.", 0, 8, 1, 0, SlotTypes);

            At<void(*)(UObj*, UObj*)>(Settings1241::RegisterSettingRva)(Registry, Top);
            bBuilt = true;
            Log(L"[Settings] colecao CoreV2 registrada no registry");
        }

        // ------------------------------------------------------------------
        // A aba
        // ------------------------------------------------------------------
        bool IsShimInstance(UObj* Object)
        {
            return Object && Object->VTable &&
                Object->VTable[Settings1241::ShimCheckIndex] == At<void*>(Settings1241::ShimCheckRva);
        }

        bool IsOptionsMenu(UObj* Object)
        {
            if (!Object) return false;
            if (OptionsMenuClass && Object->Class == OptionsMenuClass) return true;
            return Object->Class && NameIs(Object->Class->Name, L"OptionsMenu_C");
        }

        bool IsOurWidget(UObj* Tab)
        {
            return bAddingTab || (Tab == OurContent && IsAliveAt(Tab, OurContentIndex, OurContentSerial));
        }

        // A pagina da aba CoreV2: NAO chama o filtro original (ele preencheria a pagina com a
        // colecao da aba de Video). Adiciona so a colecao CoreV2 ao filtro. Reentrada e o mesmo
        // estado de filtro sao ignorados.
        void __fastcall FilterHook(UObj* Tab, void* FilterState)
        {
            auto TabVTable = Tab ? Tab->VTable : nullptr;
            if (!IsOurWidget(Tab))
            {
                if (auto Original = OriginalFilterFor(TabVTable)) Original(Tab, FilterState);
                return;
            }
            if (bInFilterHook) return;
            bInFilterHook = true;
            Log(L"[Settings] FilterHook: aba CoreV2 abrindo (tab=%p state=%p)", (void*)Tab, FilterState);
            __try
            {
                auto Registry = *(UObj**)((uint8_t*)Tab + Settings1241::ShimRegistry);
                auto Collection = Registry ? FindSettingByDevName(Registry, TopDevName) : nullptr;
                if (!Collection && Registry)
                {
                    Step(L"FilterHook: buscando a colecao de novo");
                    BuildCollection(Registry, LocalPlayerObject());
                    Collection = FindSettingByDevName(Registry, TopDevName);
                }
                if (!Collection)
                {
                    Log(L"[Settings] a aba CoreV2 abriu mas a colecao nao esta no registry (registry %p)", Registry);
                }
                else if (HasSeenFilterState(FilterState))
                {
                    Log(L"[Settings] FilterHook: estado %p ja tinha a colecao, nada a fazer", FilterState);
                }
                else
                {
                    Log(L"[Settings] FilterHook: adicionando a colecao (%p) ao filtro", (void*)Collection);
                    At<void(*)(void*, UObj*)>(Settings1241::AddToFilterRva)(FilterState, Collection);
                    RememberFilterState(FilterState);
                    Log(L"[Settings] FilterHook: colecao adicionada ao filtro");
                }
                ApplyAll();
            }
            __except (LogCrash(GetExceptionInformation(), "mostrar a aba CoreV2"))
            {
            }
            bInFilterHook = false;
        }

        bool PatchShim(UObj* TabClass)
        {
            auto Default = ClassDefaultObjectOf(TabClass);
            if (!Default) return false;
            void** VTable = Default->VTable;
            if (!VTable) return false;
            for (long i = 0; i < PatchedShimCount; i++)
                if (PatchedShimVTables[i] == VTable) return true;
            if (PatchedShimCount >= MaxShimVTables) return false;
            if (VTable[Settings1241::ShimCheckIndex] != At<void*>(Settings1241::ShimCheckRva))
            {
                Log(L"[Settings] a vtable da aba emprestada nao e a esperada, sem aba CoreV2");
                return false;
            }
            FilterFn Original = (FilterFn)VTable[Settings1241::ShimFilterIndex];
            DWORD OldProtect;
            VirtualProtect(&VTable[Settings1241::ShimFilterIndex], sizeof(void*), PAGE_READWRITE, &OldProtect);
            VTable[Settings1241::ShimFilterIndex] = (void*)&FilterHook;
            VirtualProtect(&VTable[Settings1241::ShimFilterIndex], sizeof(void*), PAGE_EXECUTE_READ, &OldProtect);
            PatchedShimVTables[PatchedShimCount] = VTable;
            OriginalFilters[PatchedShimCount] = Original;
            InterlockedIncrement(&PatchedShimCount);
            Log(L"[Settings] shim da aba patchado (%d classes)", (int)PatchedShimCount);
            return true;
        }

        template <typename F>
        void ForEachRegisteredTab(UObj* TabList, F&& Visit)
        {
            auto Map = (uint8_t*)TabList + TabListRegistered;
            auto& Elements = *(FTArray*)Map;
            auto Secondary = *(uint32_t**)(Map + 0x20);
            auto Bits = Secondary ? Secondary : (uint32_t*)(Map + 0x10);
            int32_t NumBits = *(int32_t*)(Map + 0x28);
            for (int32_t i = 0; i < Elements.Num && i < NumBits; i++)
            {
                if (!(Bits[i / 32] & (1u << (i % 32))))
                    continue;
                auto Element = (uint8_t*)Elements.Data + i * RegisteredElementSize;
                Visit(*(FName*)Element, *(UObj**)(Element + 0x10), *(UObj**)(Element + 0x18));
            }
        }

        bool AddTab(UObj* Menu)
        {
            // Ja registramos a aba nesta instancia de menu? Nao faz de novo a cada evento.
            if (Menu == OurMenu && IsAliveAt(Menu, OurMenuIndex, OurMenuSerial)) return true;

            if (!EnsureMenuClasses()) return false;
            auto TabList = *(UObj**)((uint8_t*)Menu + Settings1241::MenuTabList);
            auto Switcher = *(UObj**)((uint8_t*)Menu + Settings1241::MenuSwitcher);
            if (!TabList || !Switcher)
            {
                if (Menu != LastLoggedMenu)
                    Log(L"[Settings] menu %p sem tab list (%p) ou switcher (%p) ainda", Menu, TabList, Switcher);
                LastLoggedMenu = Menu;
                return false;
            }
            auto& Infos = *(FTArray*)((uint8_t*)TabList + Settings1241::TabListPreregistered);
            UObj* ContentClass = nullptr;
            UObj* ButtonType = nullptr;
            const uint8_t* BorrowedLabel = nullptr;
            for (int32_t i = 0; Infos.Data && i < Infos.Num && !ContentClass; i++)
            {
                auto Info = (uint8_t*)Infos.Data + i * Settings1241::TabInfoSize;
                auto Content = *(UObj**)(Info + Settings1241::TabInfoCreatedContent);
                if (Content && IsShimInstance(Content) && *(UObj**)(Info + Settings1241::TabInfoButtonType))
                {
                    ContentClass = Content->Class;
                    ButtonType = *(UObj**)(Info + Settings1241::TabInfoButtonType);
                    BorrowedLabel = Info + Settings1241::TabInfoLabel;
                }
            }
            int32_t Registered = 0;
            bool bOurs = false;
            UObj* ExistingContent = nullptr;
            ForEachRegisteredTab(TabList, [&](FName Key, UObj* Button, UObj* Content)
            {
                Registered++;
                bool bMatch = Key.Index == TabName.Index && Key.Number == TabName.Number;
                bOurs |= bMatch;
                if (bMatch && Content) ExistingContent = Content;
                if (!ContentClass && Button && Content && IsShimInstance(Content))
                {
                    ContentClass = Content->Class;
                    ButtonType = Button->Class;
                }
            });
            if (bOurs)
            {
                // O menu ja trouxe a aba: guarda o widget atual para o filtro saber que e a nossa.
                if (ExistingContent && ExistingContent != OurContent)
                {
                    OurContentIndex = ExistingContent->InternalIndex;
                    OurContentSerial = SerialAt(ExistingContent->InternalIndex);
                    OurContent = ExistingContent;
                }
                OurMenuIndex = Menu->InternalIndex;
                OurMenuSerial = SerialAt(Menu->InternalIndex);
                OurMenu = Menu;
                return true;
            }
            if (Menu != LastLoggedMenu)
            {
                Log(L"[Settings] menu %p: %d abas preregistradas, %d registradas, classe da aba para emprestar: %ls",
                    Menu, Infos.Num, Registered, ContentClass ? L"sim" : L"ainda nao");
                LastLoggedMenu = Menu;
            }
            if (Registered == 0 || !ContentClass) return false;
            if (!PatchShim(ContentClass)) return GiveUp();

            auto Player = LocalPlayerObject();
            auto OwningPlayer = Player ? *(UObj**)((uint8_t*)Player + 0x30) : nullptr;

            UObj* Content = nullptr;
            if (OurMenu == Menu && IsAliveAt(Menu, OurMenuIndex, OurMenuSerial) && OurContent &&
                IsAliveAt(OurContent, OurContentIndex, OurContentSerial))
                Content = OurContent;
            else
            {
                struct { UObj* WorldContextObject; UObj* WidgetType; UObj* OwningPlayer; UObj* ReturnValue; } Create{};
                Create.WorldContextObject = Menu;
                Create.WidgetType = ContentClass;
                Create.OwningPlayer = OwningPlayer;
                bAddingTab = true;
                ProcessEvent(WidgetLibrary, CreateWidgetFunc, &Create);
                bAddingTab = false;
                Content = Create.ReturnValue;
                if (!Content)
                {
                    Log(L"[Settings] nao consegui criar a pagina da aba CoreV2");
                    return GiveUp();
                }
                OurContentIndex = Content->InternalIndex;
                OurContentSerial = SerialAt(Content->InternalIndex);
                OurContent = Content;
            }
            struct { UObj* Content; bool ReturnValue; } Has{ Content, false };
            ProcessEvent(Switcher, HasChildFunc, &Has);
            if (!Has.ReturnValue)
            {
                struct { UObj* Content; UObj* ReturnValue; } Add{ Content, nullptr };
                ProcessEvent(Switcher, AddChildFunc, &Add);
            }

            struct FRegisterParams
            {
                FName TabNameID;
                UObj* TabButtonType;
                uint8_t LabelInfo[Settings1241::LabelInfoSize];
                UObj* ContentWidget;
                bool ReturnValue;
                uint8_t Pad[7];
            };
            static_assert(offsetof(FRegisterParams, LabelInfo) == 0x10 &&
                offsetof(FRegisterParams, ContentWidget) == 0xB0 && sizeof(FRegisterParams) == 0xC0);

            FRegisterParams Params{};
            Params.TabNameID = TabName;
            Params.TabButtonType = ButtonType;
            if (BorrowedLabel) memcpy(Params.LabelInfo, BorrowedLabel, Settings1241::LabelInfoSize);
            *(FTextBuf*)Params.LabelInfo = Text(TabLabel, L"CoreV2Tab_Name");
            Params.ContentWidget = Content;
            ProcessEvent(TabList, RegisterFortTabFunc, &Params);
            OurMenuIndex = Menu->InternalIndex;
            OurMenuSerial = SerialAt(Menu->InternalIndex);
            OurMenu = Menu;
            Log(L"[Settings] aba CoreV2 adicionada (registrada: %d)", Params.ReturnValue ? 1 : 0);
            return true;
        }

        bool SafeAddTab(UObj* Menu)
        {
            __try { return AddTab(Menu); }
            __except (LogCrash(GetExceptionInformation(), "adicionar a aba CoreV2"))
            {
                bAddingTab = false;
                return GiveUp();
            }
        }

        void __fastcall MenuProcessEventHook(UObj* Object, UObj* Function, void* Params)
        {
            if (OriginalMenuProcessEvent) OriginalMenuProcessEvent(Object, Function, Params);
            if (bAddingTab || bInMenuHook || !IsOptionsMenu(Object)) return;
            bInMenuHook = true;
            if (!(Object == HandledMenu && SerialAt(Object->InternalIndex) == HandledMenuSerial))
            {
                if (TabName.Index == 0) TabName = MakeName(TabDevName);
                bGaveUp = false;
                SafeAddTab(Object);
                if (bGaveUp)
                {
                    HandledMenu = Object;
                    HandledMenuSerial = SerialAt(Object->InternalIndex);
                }
            }
            bInMenuHook = false;
        }

        // Hook do ProcessEvent do FortPlayerControllerAthena: usado so para rodar os extras
        // (Disable Pre-Edits / Reset on Release / Preferred Item Slots) no game thread.
        using ControllerEventFn = void(__fastcall*)(UObj*, UObj*, void*);
        ControllerEventFn OriginalControllerProcessEvent = nullptr;
        bool bInControllerHook = false;
        ULONGLONG NextExtrasTick = 0;

        void __fastcall ControllerProcessEventHook(UObj* Object, UObj* Function, void* Params)
        {
            if (OriginalControllerProcessEvent) OriginalControllerProcessEvent(Object, Function, Params);
            if (bInControllerHook) return;
            bInControllerHook = true;
            __try
            {
                ULONGLONG Now = GetTickCount64();
                if (Now >= NextExtrasTick)
                {
                    NextExtrasTick = Now + 8;
                    SettingsExtras::Tick(Object, LocalPlayerObject());
                }
            }
            __except (LogCrash(GetExceptionInformation(), "rodando os extras do jogador"))
            {
            }
            bInControllerHook = false;
        }

        void __fastcall OnInitializeHook(UObj* Registry, UObj* LocalPlayer)
        {
            if (OriginalOnInitialize) OriginalOnInitialize(Registry, LocalPlayer);
            if (LocalPlayer) GameLocalPlayer = LocalPlayer;
            __try
            {
                BuildCollection(Registry, LocalPlayer);
            }
            __except (LogCrash(GetExceptionInformation(), "montar a colecao CoreV2"))
            {
            }
        }

        bool PatchSlot(UObj* ClassObject, int Index, void* Expected, void* Hook, void** Original, const char* What)
        {
            if (!ClassObject || !ClassObject->VTable)
            {
                Log(L"[Settings] %hs: sem vtable", What);
                return false;
            }
            void** VTable = ClassObject->VTable;
            if (Expected && VTable[Index] != Expected)
            {
                Log(L"[Settings] %hs: vtable nao e a esperada (slot %d = %p, esperado %p)",
                    What, Index, (void*)VTable[Index], Expected);
                return false;
            }
            *Original = VTable[Index];
            DWORD OldProtect;
            VirtualProtect(&VTable[Index], sizeof(void*), PAGE_READWRITE, &OldProtect);
            VTable[Index] = Hook;
            VirtualProtect(&VTable[Index], sizeof(void*), PAGE_EXECUTE_READ, &OldProtect);
            return true;
        }
    }

    bool Start()
    {
        if (OriginalOnInitialize) return true;

        auto RegistryClass = FindClass(L"FortGameSettingRegistry");
        if (!RegistryClass)
        {
            Log(L"[Settings] classe FortGameSettingRegistry nao encontrada");
            return false;
        }
        auto Default = FindObject(L"Default__FortGameSettingRegistry");
        if (!Default)
        {
            Log(L"[Settings] CDO do FortGameSettingRegistry nao encontrado");
            return false;
        }
        if (!PatchSlot(Default, Settings1241::OnInitializeIndex, At<void*>(Settings1241::OnInitializeRva),
                reinterpret_cast<void*>(&OnInitializeHook), reinterpret_cast<void**>(&OriginalOnInitialize),
                "settings registry"))
            return false;
        Log(L"[Settings] hook do registry instalado (slot %d)", Settings1241::OnInitializeIndex);

        if (EnsureMenuClasses())
        {
            auto MenuDefault = ClassDefaultObjectOf(OptionsMenuClass);
            if (MenuDefault && Natives::ProcessEventIndex >= 0 &&
                PatchSlot(MenuDefault, Natives::ProcessEventIndex, nullptr,
                    reinterpret_cast<void*>(&MenuProcessEventHook),
                    reinterpret_cast<void**>(&OriginalMenuProcessEvent), "options menu"))
            {
                Log(L"[Settings] hook do menu instalado (slot %d)", Natives::ProcessEventIndex);
            }
            else
            {
                Log(L"[Settings] nao consegui hookar o OptionsMenu (cdo=%p index=%d)", MenuDefault, Natives::ProcessEventIndex);
            }
        }

        if (auto ControllerClass = FindClass(L"FortPlayerControllerAthena"))
        {
            auto ControllerDefault = ClassDefaultObjectOf(ControllerClass);
            if (ControllerDefault && Natives::ProcessEventIndex >= 0 &&
                PatchSlot(ControllerDefault, Natives::ProcessEventIndex, nullptr,
                    reinterpret_cast<void*>(&ControllerProcessEventHook),
                    reinterpret_cast<void**>(&OriginalControllerProcessEvent), "player controller"))
            {
                Log(L"[Settings] hook do FortPlayerControllerAthena instalado (slot %d)", Natives::ProcessEventIndex);
            }
            else
            {
                Log(L"[Settings] nao consegui hookar o FortPlayerControllerAthena (cdo=%p)", ControllerDefault);
            }
        }
        else
        {
            Log(L"[Settings] classe FortPlayerControllerAthena nao encontrada");
        }
        return true;
    }

    bool IsBuilt() { return bBuilt; }
}
