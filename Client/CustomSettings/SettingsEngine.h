#pragma once

// Camada minima de engine usada pela aba de configuracoes do cliente.
//
// Substitui o Engine1241/Tellurium do mod original (kkaaaarll/ogfn-custom-settings) por um
// conjunto pequeno de helpers, com os RVAs do build 12.41 (CL-12905909) em Settings1241.h.
// Os tipos abaixo (FStr, FName, UObj) espelham os do UE 4.25 nesta build.

#include <cstdint>
// Necessario para quem usa SettingsEngine.h querer ProcessEventIndex (SettingsTab.cpp).
#include "../../Core/Public/Natives.h"
#include "Settings1241.h"

namespace CoreV2::Settings
{
    struct FStr
    {
        wchar_t* Data = nullptr;
        int32_t Num = 0;
        int32_t Max = 0;
    };

    struct FName
    {
        int32_t Index = 0;
        int32_t Number = 0;
    };

    struct UObj
    {
        void** VTable = nullptr;   // 0x00
        int32_t ObjectFlags = 0;   // 0x08
        int32_t InternalIndex = 0; // 0x0C
        UObj* Class = nullptr;     // 0x10
        FName Name{};              // 0x18
        UObj* Outer = nullptr;     // 0x20
    };

    uintptr_t BaseAddress();

    template <typename T>
    inline T At(uint64_t Rva) { return reinterpret_cast<T>(BaseAddress() + Rva); }

    int32_t ObjectCount();
    UObj* ObjectAt(int32_t Index);
    int32_t SerialAt(int32_t Index);
    void KeepAlive(UObj* Object);

    bool NameIs(FName Name, const wchar_t* Text);
    void NameToString(FName Name, wchar_t* Out, size_t Count);

    bool IsA(UObj* Object, UObj* Class);
    UObj* FindObject(const wchar_t* Name);
    UObj* FindClass(const wchar_t* Name);
    UObj* FindFunction(const wchar_t* Name, const wchar_t* OuterName);

    void ProcessEvent(UObj* Object, UObj* Function, void* Params);

    FStr MakeString(const wchar_t* Text);
    void FreeString(FStr& String);
    FName MakeName(const wchar_t* Text);

    void Log(const wchar_t* Format, ...);

    namespace Detail
    {
        // O Core resolve Natives::ProcessEventIndex por padrao, mas neste client ele ficou -1
        // (o Finder nao achou o padrao). Sem indice nao da para hookar o ProcessEvent do
        // UFortOptionsMenu nem chamar UFunction. Aqui cai no slot fixo do 12.41 (UE 4.25: 0x210/8 = 66).
        struct FProcessEventIndexBootstrap
        {
            FProcessEventIndexBootstrap()
            {
                if (Natives::ProcessEventIndex < 0)
                {
                    Natives::ProcessEventIndex = Settings1241::ProcessEventIndex;
                    Log(L"[Settings] ProcessEventIndex do Core estava -1; usando o slot fixo %d",
                        Settings1241::ProcessEventIndex);
                }
            }
        };
        inline FProcessEventIndexBootstrap gProcessEventIndexBootstrap{};
    }
}
