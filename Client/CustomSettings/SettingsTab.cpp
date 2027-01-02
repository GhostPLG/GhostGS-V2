#include "SettingsTab.h"
#include "Settings1241.h"
#include "SettingsEngine.h"
#include "CustomSettings.h"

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

        OnInitializeFn OriginalOnInitialize = nullptr;
        bool bBuilt = false;

        void ApplyResolution();
        void ApplyGraphics();

        constexpr const wchar_t* TopDevName = L"CoreV2Collection";
        constexpr const wchar_t* TopDisplay = L"CoreV2";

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

        UObj* CollectionClass = nullptr;
        UObj* BoolClass = nullptr;
        UObj* NumberClass = nullptr;
        UObj* ScalarClass = nullptr;
        UObj* ConsoleLibrary = nullptr;
        UObj* ConsoleFunction = nullptr;

        void* DataSourceVTables[SettingCount][Settings1241::DataSourceVTableSize]{};

        // Filtro de excecao de verdade: so aqui (na expressao do __except) GetExceptionInformation
        // vale. Antes eu lia GetExceptionCode dentro do bloco do __except, o que devolvia lixo.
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

        void Step(const wchar_t* Text)
        {
            Log(L"[Settings] passo: %ls", Text);
        }

        UObj* WorldObject()
        {
            auto Slot = At<UObj**>(Settings1241::GWorldRva);
            return Slot ? *Slot : nullptr;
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
            if (wcscmp(Before, After) == 0) return;
            InterlockedIncrement(&CoreV2::CustomSettings::SettingsVersion);
            CoreV2::CustomSettings::Save();
            if (Id == CustomResolution || Id == ResolutionHeight || Id == ResolutionWidth || Id == PerformanceMode)
                ApplyResolution();
            if (IsGraphics(Id))
                ApplyGraphics();
        }

        bool __fastcall DataSourceResolve(void*, void*) { return true; }

        template <int Id>
        FStr* __fastcall DataSourceGet(void*, FStr* Out, void*)
        {
            wchar_t Text[32];
            ValueString(Id, Text);
            *Out = MakeString(Text);
            return Out;
        }

        template <int Id>
        void __fastcall DataSourceSet(void*, void*, FStr* Value)
        {
            SetValueFromString(Id, Value ? Value->Data : nullptr);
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
            Step(L"EnsureClasses");
            if (!CollectionClass) CollectionClass = FindClass(L"FortSettingCollection");
            if (!BoolClass) BoolClass = FindClass(L"FortSettingValueDiscreteDynamic_Bool");
            if (!NumberClass) NumberClass = FindClass(L"FortSettingValueDiscreteDynamic_Number");
            if (!ScalarClass) ScalarClass = FindClass(L"FortSettingValueScalarDynamic");
            if (!CollectionClass || !BoolClass || !NumberClass)
            {
                Log(L"[Settings] classes de settings nao encontradas (col=%p bool=%p num=%p)", CollectionClass, BoolClass, NumberClass);
                return false;
            }
            Log(L"[Settings] classes encontradas: col=%p bool=%p num=%p scalar=%p", CollectionClass, BoolClass, NumberClass, ScalarClass);
            return true;
        }

        UObj* NewSetting(UObj* Class)
        {
            using StaticConstructObjectFn = UObj*(*)(UObj*, UObj*, FName, uint32_t, uint32_t, UObj*, bool, void*, bool);
            Step(L"NewSetting: GetTransientPackage");
            auto Outer = At<UObj*(*)()>(Settings1241::GetTransientPackageRva)();
            if (!Outer) return nullptr;
            Step(L"NewSetting: StaticConstructObject");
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
            Step(L"Name: DevName");
            auto Bytes = (uint8_t*)Setting;
            auto& Dev = *(FStr*)(Bytes + Settings1241::SettingDevName);
            if (Dev.Data) FreeString(Dev);
            Dev = MakeString(DevName);

            Step(L"Name: DisplayName");
            wchar_t Key[96];
            swprintf_s(Key, L"%s_Name", DevName);
            auto Display = Text(DisplayName, Key);
            At<void(*)(void*, FTextBuf*)>(Settings1241::AssignTextRva)(Bytes + Settings1241::SettingDisplayName, &Display);

            if (Description)
            {
                Step(L"Name: Description");
                swprintf_s(Key, L"%s_Description", DevName);
                auto Desc = Text(Description, Key);
                At<void(*)(void*, FTextBuf*)>(Settings1241::AssignTextRva)(Bytes + Settings1241::SettingDescription, &Desc);
                *(uint8_t*)(Bytes + Settings1241::SettingHasDescription) = 1;
            }
        }

        void Bind(UObj* Setting, int Id)
        {
            Step(L"Bind: MakeDataSource");
            auto Source = MakeDataSource(Id);
            if (!Source.Object) return;
            Step(L"Bind: SetGetter/SetSetter");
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
            Log(L"[Settings] + bool %ls", DevName);
            auto Setting = NewSetting(BoolClass);
            if (!Setting) return;
            Name(Setting, DevName, DisplayName, Description);
            Bind(Setting, Id);
            Step(L"AddBool: SetBoolDefault");
            At<void(*)(UObj*, bool)>(Settings1241::SetBoolDefaultRva)(Setting, bDefault);
            Step(L"AddBool: AddSetting");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Parent, Setting);
        }

        void AddNumber(UObj* Parent, int Id, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description,
            float Min, float Max, float Step_, float Default, const wchar_t* const* Labels = nullptr)
        {
            Log(L"[Settings] + number %ls", DevName);
            auto Setting = NewSetting(NumberClass);
            if (!Setting) return;
            Name(Setting, DevName, DisplayName, Description);
            Bind(Setting, Id);
            Step(L"AddNumber: AddOption");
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
            Step(L"AddNumber: SetDefaultString");
            wchar_t DefaultText[32];
            swprintf_s(DefaultText, L"%f", (double)Default);
            auto DefaultValue = MakeString(DefaultText);
            At<void(*)(UObj*, FStr*)>(Settings1241::SetDefaultStringRva)(Setting, &DefaultValue);
            Step(L"AddNumber: AddSetting");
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
            Log(L"[Settings] + slider %ls", DevName);
            MakeNumberTexts();
            auto Setting = NewSetting(ScalarClass);
            if (!Setting) return nullptr;
            auto S = (uint8_t*)Setting;
            Name(Setting, DevName, DisplayName, Description);
            Step(L"AddScalar: MakeDataSource");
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
            Step(L"AddScalar: SetDisplayFormat");
            alignas(16) uint8_t FormatData[0x40];
            memcpy(FormatData, At<void*>(Settings1241::SourceAsIntegerRva), sizeof(FormatData));
            if (Format != 1) *(void**)FormatData = (void*)&FormatWholeNumber;
            At<void(*)(UObj*, void*)>(Settings1241::SetDisplayFormatRva)(Setting, FormatData);
            Step(L"AddScalar: AddSetting");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Parent, Setting);
            return Setting;
        }

        bool FindConsoleFunction()
        {
            if (!ConsoleFunction) ConsoleFunction = FindFunction(L"ExecuteConsoleCommand", L"KismetSystemLibrary");
            if (!ConsoleLibrary) ConsoleLibrary = FindObject(L"Default__KismetSystemLibrary");
            return ConsoleFunction && ConsoleLibrary;
        }

        void RunConsoleCommand(const wchar_t* Command)
        {
            if (!FindConsoleFunction()) return;
            struct { UObj* WorldContextObject; FStr Command; UObj* SpecificPlayer; } Params{};
            Params.WorldContextObject = WorldObject();
            Params.Command = MakeString(Command);
            Params.SpecificPlayer = nullptr;
            ProcessEvent(ConsoleLibrary, ConsoleFunction, &Params);
            FreeString(Params.Command);
            Log(L"[Settings] %ls", Command);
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
            if (S.EffectsQuality >= 1) Add(QEffects, L"sg.EffectsQuality %g", S.EffectsQuality - 1);
            if (S.FoliageDensity != 100)
            {
                Add(QFoliage, L"foliage.DensityScale %g", S.FoliageDensity / 100.0);
                Add(QFoliage, L"grass.densityscale %g", S.FoliageDensity / 100.0);
            }
            if (S.ParticleRate != 100) Add(-1, L"r.EmitterSpawnRateScale %g", S.ParticleRate / 100.0);
            else if (bDefaults) Add(-1, L"r.EmitterSpawnRateScale %g", 1);
            if (!S.bFog) Add(-1, L"r.Fog %g", 0);
            else if (bDefaults) Add(-1, L"r.Fog %g", 1);
            if (!S.bVolumetricFog) Add(QShadow, L"r.VolumetricFog %g", 0);
            if (!S.bAmbientOcclusion) Add(QPostProcess, L"r.AmbientOcclusionLevels %g", 0);
            if (!S.bBloom) Add(QPostProcess, L"r.BloomQuality %g", 0);
            if (!S.bMotionBlur) Add(QPostProcess, L"r.MotionBlurQuality %g", 0);
            if (!S.bDepthOfField) Add(QPostProcess, L"r.DepthOfFieldQuality %g", 0);
            if (!S.bLensFlares) Add(QPostProcess, L"r.LensFlareQuality %g", 0);
            if (!S.bReflections) Add(QPostProcess, L"r.SSR.Quality %g", 0);
            return Count;
        }

        void ApplyGraphics()
        {
            if (!FindConsoleFunction()) return;
            FGraphicsCommand Commands[24];
            bool Touched[QualityGroupCount]{};
            int Count = GraphicsCommands(Commands, Touched, false);
            for (int i = 0; i < Count; i++) RunConsoleCommand(Commands[i].Text);
            if (Count) Log(L"[Settings] graphics: %d console settings", Count);
        }

        UObj* FindSettingByDevName(UObj* Registry, const wchar_t* DevName)
        {
            Step(L"FindSettingByDevName");
            auto Dev = MakeString(DevName);
            auto Found = At<UObj*(*)(UObj*, FStr*)>(Settings1241::FindSettingByDevNameRva)(Registry, &Dev);
            FreeString(Dev);
            return Found;
        }

        void BuildCollection(UObj* Registry, UObj* LocalPlayer)
        {
            Step(L"BuildCollection: inicio");
            if (!EnsureClasses()) return;
            Step(L"BuildCollection: procurando a colecao no registry");
            if (FindSettingByDevName(Registry, TopDevName)) { bBuilt = true; return; }

            Step(L"BuildCollection: FillVTables");
            FillVTables();

            Step(L"BuildCollection: colecao top");
            auto Top = NewCollection(TopDevName, TopDisplay);
            if (!Top) return;

            Step(L"BuildCollection: Initialize(top)");
            At<void(*)(UObj*, UObj*)>(Settings1241::InitializeRva)(Top, LocalPlayer);

            Step(L"BuildCollection: Resolution");
            auto Screen = NewCollection(L"CoreV2ResolutionCollection", L"Resolution");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Screen);
            AddBool(Screen, CustomResolution, L"CoreV2CustomResolution", L"Custom Resolution",
                L"Renders the game at the resolution below and stretches it to fill your screen. Your monitor's resolution is not changed.", false);
            if (!AddScalar(Screen, ResolutionWidth, L"CoreV2ResolutionWidth", L"Width",
                L"Horizontal resolution used by Custom Resolution. Values lower than your screen's width stretch the image wider.", 640, 3840, 10, 1440))
                Log(L"[Settings] no slider for the resolution width");
            if (!AddScalar(Screen, ResolutionHeight, L"CoreV2ResolutionHeight", L"Height",
                L"Vertical resolution used by Custom Resolution. Lower values may improve performance.", 600, 2160, 10, 1080))
                Log(L"[Settings] no slider for the resolution height");

            Step(L"BuildCollection: View Distance & Detail");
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

            Step(L"BuildCollection: Shadows & Lighting");
            auto Lighting = NewCollection(L"CoreV2GraphicsLighting", L"Shadows & Lighting");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Lighting);
            static const wchar_t* ShadowLevels[] = { L"Game", L"Off", L"128 px", L"256 px", L"512 px", L"1024 px", L"2048 px" };
            AddNumber(Lighting, GShadows, L"CoreV2Shadows", L"Shadows",
                L"Adjusts the quality of shadows. Game uses your Graphics Quality setting. Lower values may improve performance.", 0, 6, 1, 0, ShadowLevels);
            AddBool(Lighting, GAmbientOcclusion, L"CoreV2AmbientOcclusion", L"Ambient Occlusion", L"Toggles soft shadows where objects meet. Turning this off may improve performance.", true);
            AddBool(Lighting, GVolumetricFog, L"CoreV2VolumetricFog", L"Volumetric Fog", L"Toggles light shafts through fog. Turning this off may improve performance.", true);
            AddBool(Lighting, GFog, L"CoreV2Fog", L"Fog", L"Toggles the fog over the island. Turning this off may improve performance.", true);
            AddBool(Lighting, GReflections, L"CoreV2Reflections", L"Reflections", L"Toggles reflections on water and glass. Turning this off may improve performance.", true);

            Step(L"BuildCollection: Effects & Post Processing");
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

            Step(L"BuildCollection: Building");
            auto Building = NewCollection(L"CoreV2BuildingCollection", L"Building");
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Top, Building);
            AddBool(Building, DisablePreEdits, L"CoreV2DisablePreEdits", L"Disable Pre-Edits",
                L"Prevents editing the building preview while in Building Mode.", false);
            AddBool(Building, ResetOnRelease, L"CoreV2ResetOnRelease", L"Reset on Release",
                L"When enabled, building edits are reset when the Reset Building Edit key is released.", false);

            Step(L"BuildCollection: RegisterSetting");
            At<void(*)(UObj*, UObj*)>(Settings1241::RegisterSettingRva)(Registry, Top);
            bBuilt = true;
            Log(L"[Settings] colecao CoreV2 registrada no registry");
        }

        void __fastcall OnInitializeHook(UObj* Registry, UObj* LocalPlayer)
        {
            if (OriginalOnInitialize) OriginalOnInitialize(Registry, LocalPlayer);
            __try
            {
                BuildCollection(Registry, LocalPlayer);
            }
            __except (LogCrash(GetExceptionInformation(), "montar a colecao CoreV2"))
            {
            }
        }

        bool PatchVTable(UObj* ClassObject, int Index, void* Hook, void** Original, const char* What)
        {
            if (!ClassObject || !ClassObject->VTable)
            {
                Log(L"[Settings] %hs: sem vtable", What);
                return false;
            }
            void** VTable = ClassObject->VTable;
            if (VTable[Index] != At<void*>(Settings1241::OnInitializeRva))
            {
                Log(L"[Settings] %hs: vtable nao e a esperada (slot %d = %p, esperado %p)",
                    What, Index, VTable[Index], At<void*>(Settings1241::OnInitializeRva));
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

        if (!PatchVTable(Default, Settings1241::OnInitializeIndex,
                reinterpret_cast<void*>(&OnInitializeHook),
                reinterpret_cast<void**>(&OriginalOnInitialize),
                "settings registry"))
            return false;

        Log(L"[Settings] hook do registry instalado (slot %d)", Settings1241::OnInitializeIndex);
        return true;
    }

    bool IsBuilt() { return bBuilt; }
}
