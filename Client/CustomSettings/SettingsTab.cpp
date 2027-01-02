#include "SettingsTab.h"
#include "Settings1241.h"
#include "SettingsEngine.h"

#include <windows.h>
#include <cstdio>
#include <cwchar>

namespace CoreV2::SettingsTab
{
    using namespace CoreV2::Settings;

    namespace
    {
        using OnInitializeFn = void(__fastcall*)(UObj*, UObj*);

        OnInitializeFn OriginalOnInitialize = nullptr;
        UObj* RegistryClass = nullptr;
        UObj* CollectionClass = nullptr;
        bool bBuilt = false;

        // Nomes (DevName) da colecao e da subcolecao de teste.
        constexpr const wchar_t* TopDevName = L"CoreV2Collection";
        constexpr const wchar_t* TopDisplay = L"CoreV2";
        constexpr const wchar_t* TestDevName = L"CoreV2GraphicsDetail";
        constexpr const wchar_t* TestDisplay = L"View Distance & Detail";

        bool EnsureClasses()
        {
            if (!CollectionClass) CollectionClass = FindClass(L"FortSettingCollection");
            if (!CollectionClass)
            {
                Log(L"[Settings] classe FortSettingCollection nao encontrada");
                return false;
            }
            return true;
        }

        // Cria um objeto UObject novo (mesmo caminho do StaticConstructObject do mod).
        UObj* NewSetting(UObj* Class)
        {
            using StaticConstructObjectFn =
                UObj*(*)(UObj*, UObj*, FName, uint32_t, uint32_t, UObj*, bool, void*, bool);
            auto Outer = At<UObj*(*)()>(Settings1241::GetTransientPackageRva)();
            if (!Outer)
            {
                Log(L"[Settings] GetTransientPackage devolveu nulo");
                return nullptr;
            }
            auto Object = At<StaticConstructObjectFn>(Settings1241::StaticConstructObjectRva)(
                Class, Outer, FName{}, 0, 0, nullptr, false, nullptr, false);
            if (Object) KeepAlive(Object);
            return Object;
        }

        // FText: o mod usa MakeText + AssignText por RVA. O tamanho do FText nesta build e 0x18
        // (buffer folgado de 0x20 para o caso de 4.25 ter crescido).
        struct FTextBuf { uint8_t Bytes[0x20]{}; };

        FTextBuf MakeText(const wchar_t* Text, const wchar_t* Key)
        {
            FTextBuf Out{};
            using MakeTextFn = void(*)(FTextBuf*, const wchar_t*, const wchar_t*);
            At<MakeTextFn>(Settings1241::MakeTextRva)(&Out, Text, Key);
            return Out;
        }

        void AssignText(void* Destination, FTextBuf* Value)
        {
            using AssignTextFn = void(*)(void*, FTextBuf*);
            At<AssignTextFn>(Settings1241::AssignTextRva)(Destination, Value);
        }

        // Nomeia o setting: DevName (FString), DisplayName e Description (FText).
        void SetSettingName(UObj* Setting, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description)
        {
            auto* Bytes = reinterpret_cast<uint8_t*>(Setting);

            auto& Dev = *reinterpret_cast<FStr*>(Bytes + Settings1241::SettingDevName);
            if (Dev.Data) FreeString(Dev);
            Dev = MakeString(DevName);

            wchar_t Key[96];
            swprintf_s(Key, L"%s_Name", DevName);
            auto Display = MakeText(DisplayName, Key);
            AssignText(Bytes + Settings1241::SettingDisplayName, &Display);

            if (Description)
            {
                swprintf_s(Key, L"%s_Description", DevName);
                auto Desc = MakeText(Description, Key);
                AssignText(Bytes + Settings1241::SettingDescription, &Desc);
                *reinterpret_cast<uint8_t*>(Bytes + Settings1241::SettingHasDescription) = 1;
            }
        }

        UObj* NewCollection(const wchar_t* DevName, const wchar_t* DisplayName)
        {
            if (!EnsureClasses()) return nullptr;
            auto Collection = NewSetting(CollectionClass);
            if (!Collection)
            {
                Log(L"[Settings] nao consegui criar a colecao %s", DevName);
                return nullptr;
            }
            SetSettingName(Collection, DevName, DisplayName, nullptr);
            return Collection;
        }

        UObj* FindSettingByDevName(UObj* Registry, const wchar_t* DevName)
        {
            auto Dev = MakeString(DevName);
            auto Found = At<UObj*(*)(UObj*, FStr*)>(Settings1241::FindSettingByDevNameRva)(Registry, &Dev);
            FreeString(Dev);
            return Found;
        }

        void AddSetting(UObj* Parent, UObj* Child)
        {
            At<void(*)(UObj*, UObj*)>(Settings1241::AddSettingRva)(Parent, Child);
        }

        void RegisterSetting(UObj* Registry, UObj* Setting)
        {
            At<void(*)(UObj*, UObj*)>(Settings1241::RegisterSettingRva)(Registry, Setting);
        }

        void Initialize(UObj* Setting, UObj* LocalPlayer)
        {
            At<void(*)(UObj*, UObj*)>(Settings1241::InitializeRva)(Setting, LocalPlayer);
        }

        void BuildCollection(UObj* Registry, UObj* LocalPlayer)
        {
            if (!Registry) return;
            if (FindSettingByDevName(Registry, TopDevName))
            {
                bBuilt = true;
                return;
            }

            Log(L"[Settings] criando a colecao CoreV2 (registry %p)", Registry);
            auto Top = NewCollection(TopDevName, TopDisplay);
            if (!Top) return;

            Initialize(Top, LocalPlayer);

            // Subcolecao de teste (passo 1: so a estrutura; as linhas entram no passo 2).
            if (auto Detail = NewCollection(TestDevName, TestDisplay))
            {
                Initialize(Detail, LocalPlayer);
                AddSetting(Top, Detail);
                Log(L"[Settings] subcolecao %s criada", TestDevName);
            }

            RegisterSetting(Registry, Top);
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
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                Log(L"[Settings] excecao ao montar a colecao CoreV2 (codigo 0x%08X)", GetExceptionCode());
            }
        }

        bool PatchVTable(UObj* ClassObject, int Index, void* Hook, void** Original, const char* What)
        {
            if (!ClassObject || !ClassObject->VTable)
            {
                Log(L"[Settings] %S: sem vtable", What);
                return false;
            }
            void** VTable = ClassObject->VTable;
            if (VTable[Index] != At<void*>(Settings1241::OnInitializeRva))
            {
                Log(L"[Settings] %S: vtable nao e a esperada (slot %d = %p, esperado %p)",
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

        RegistryClass = FindClass(L"FortGameSettingRegistry");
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
        {
            return false;
        }

        Log(L"[Settings] hook do registry instalado (slot %d)", Settings1241::OnInitializeIndex);
        return true;
    }

    bool IsBuilt() { return bBuilt; }
}
