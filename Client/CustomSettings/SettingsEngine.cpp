#include "SettingsEngine.h"
#include "Settings1241.h"

// ProcessEventIndex / FName_Construct vem do Natives.h do Core (resolvidos por versao pelo Finder).
#include "../../Core/Public/Natives.h"
// FMemory: as strings que entregamos a engine (FStr/FString) TEM de vir do alocador dela; se
// vierem do malloc do CRT, a engine corrompe o heap ao liberar.
#include "HAL/UnrealMemory.h"

#include <windows.h>
#include <shlobj.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

namespace CoreV2::Settings
{
    namespace
    {
        // RVAs do 12.41 (os mesmos do mod original, ver Settings1241.h).
        constexpr uint64_t GObjectsRva = 0x8067DF0;
        constexpr uint64_t AppendStringRva = 0x2C1DEA0;
        constexpr int32_t ObjectStride = 24;
        constexpr int32_t ChunkShift = 0x10000;

        FILE* LogFile = nullptr;

        //
        // Nomes: NAO alocamos nem liberamos memoria da UE.
        //
        // O FName::ToString do engine aloca com o alocador dele; chamar free() (CRT) nesse bloco
        // corrompe o heap (era o que derrubava o jogo na varredura do GObjects). Aqui o nome e
        // resolvido uma vez por texto (o ponteiro do literal e estavel) para um FName, e a
        // comparacao e so de Index/Number.
        struct FNameCacheEntry
        {
            const wchar_t* Text = nullptr;
            FName Name{};
            bool bValid = false;
        };
        constexpr int NameCacheSize = 256;
        FNameCacheEntry NameCache[NameCacheSize];
        int NameCacheCount = 0;
        bool bWarnedNoConstruct = false;

        const FName* CachedName(const wchar_t* Text)
        {
            if (!Text) return nullptr;
            for (int i = 0; i < NameCacheCount; ++i)
            {
                if (NameCache[i].Text == Text) return &NameCache[i].Name;
            }
            if (NameCacheCount >= NameCacheSize) return nullptr;

            if (!Natives::FName_Construct)
            {
                if (!bWarnedNoConstruct)
                {
                    bWarnedNoConstruct = true;
                    Log(L"[Settings] Natives::FName_Construct ausente, nao consigo comparar nomes");
                }
                return nullptr;
            }

            FName Built{};
            Natives::FName_Construct(reinterpret_cast<::FName*>(&Built), Text, 1 /* FNAME_Add */);

            auto& Entry = NameCache[NameCacheCount++];
            Entry.Text = Text;
            Entry.Name = Built;
            Entry.bValid = true;
            return &Entry.Name;
        }

        void EnsureLog()
        {
            if (LogFile) return;
            wchar_t dir[MAX_PATH];
            if (SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, dir) != S_OK) return;
            wcscat_s(dir, L"\\CoreV2");
            CreateDirectoryW(dir, nullptr);
            wchar_t file[MAX_PATH];
            swprintf_s(file, L"%s\\client-settings.log", dir);
            _wfopen_s(&LogFile, file, L"ab");
        }
    }

    uintptr_t BaseAddress()
    {
        return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    }

    int32_t ObjectCount()
    {
        return *reinterpret_cast<int32_t*>(BaseAddress() + GObjectsRva + 0x14);
    }

    static uint8_t* ItemAt(int32_t Index)
    {
        auto Chunks = *reinterpret_cast<uint8_t***>(BaseAddress() + GObjectsRva);
        auto Chunk = Chunks ? Chunks[Index >> 16] : nullptr;
        if (!Chunk) return nullptr;
        return Chunk + (Index & (ChunkShift - 1)) * ObjectStride;
    }

    UObj* ObjectAt(int32_t Index)
    {
        auto Item = ItemAt(Index);
        return Item ? *reinterpret_cast<UObj**>(Item) : nullptr;
    }

    int32_t SerialAt(int32_t Index)
    {
        auto Item = ItemAt(Index);
        return Item ? *reinterpret_cast<int32_t*>(Item + 0x10) : 0;
    }

    void KeepAlive(UObj* Object)
    {
        if (!Object) return;
        auto Item = ItemAt(Object->InternalIndex);
        if (Item) InterlockedOr(reinterpret_cast<volatile long*>(Item + 8), 1 << 30);
    }

    void NameToString(FName Name, wchar_t* Out, size_t Count)
    {
        // So para log: o FName::ToString do engine aloca com o alocador dele; NAO liberamos
        // (o custo e uma string curta por linha de log, rara).
        FStr Text{};
        At<void(__fastcall*)(FName*, FStr*)>(AppendStringRva)(&Name, &Text);
        wcsncpy_s(Out, Count, Text.Data ? Text.Data : L"", _TRUNCATE);
    }

    bool NameIs(FName Name, const wchar_t* Text)
    {
        const FName* Target = CachedName(Text);
        if (!Target) return false;
        return Name.Index == Target->Index && Name.Number == Target->Number;
    }

    bool IsA(UObj* Object, UObj* Class)
    {
        return Object && Class && Object->Class == Class;
    }

    UObj* FindObject(const wchar_t* Name)
    {
        if (!CachedName(Name)) return nullptr;
        const int32_t Num = ObjectCount();
        for (int32_t i = 0; i < Num; ++i)
        {
            auto Object = ObjectAt(i);
            if (Object && NameIs(Object->Name, Name)) return Object;
        }
        return nullptr;
    }

    UObj* FindClass(const wchar_t* Name)
    {
        UObj* ClassClass = FindObject(L"Class");
        if (!ClassClass) return nullptr;
        if (!CachedName(Name)) return nullptr;
        const int32_t Num = ObjectCount();
        for (int32_t i = 0; i < Num; ++i)
        {
            auto Object = ObjectAt(i);
            if (Object && Object->Class == ClassClass && NameIs(Object->Name, Name)) return Object;
        }
        return nullptr;
    }

    UObj* FindFunction(const wchar_t* Name, const wchar_t* OuterName)
    {
        UObj* FunctionClass = FindObject(L"Function");
        if (!FunctionClass) return nullptr;
        if (!CachedName(Name)) return nullptr;
        const int32_t Num = ObjectCount();
        for (int32_t i = 0; i < Num; ++i)
        {
            auto Object = ObjectAt(i);
            if (!Object || Object->Class != FunctionClass) continue;
            if (!NameIs(Object->Name, Name)) continue;
            if (!OuterName || (Object->Outer && NameIs(Object->Outer->Name, OuterName))) return Object;
        }
        return nullptr;
    }

    void ProcessEvent(UObj* Object, UObj* Function, void* Params)
    {
        if (!Object || !Function) return;
        const int32_t Index = Natives::ProcessEventIndex;
        if (Index < 0)
        {
            Log(L"[Settings] ProcessEventIndex ausente no Natives, nao consigo chamar UFunction");
            return;
        }
        using Fn = void(*)(UObj*, UObj*, void*);
        auto Call = reinterpret_cast<Fn>(Object->VTable[Index]);
        Call(Object, Function, Params);
    }

    FStr MakeString(const wchar_t* Text)
    {
        FStr Out{};
        const size_t Length = wcslen(Text) + 1;
        // Alocador da engine: as strings que o data source devolve sao liberadas por ela.
        Out.Data = static_cast<wchar_t*>(FMemory::Malloc(Length * sizeof(wchar_t), alignof(wchar_t)));
        if (Out.Data)
        {
            memcpy(Out.Data, Text, Length * sizeof(wchar_t));
            Out.Num = Out.Max = static_cast<int32_t>(Length);
        }
        return Out;
    }

    void FreeString(FStr& String)
    {
        if (String.Data) FMemory::Free(String.Data);
        String.Data = nullptr;
        String.Num = String.Max = 0;
    }

    FName MakeName(const wchar_t* Text)
    {
        const FName* Cached = CachedName(Text);
        return Cached ? *Cached : FName{};
    }

    void Log(const wchar_t* Format, ...)
    {
        wchar_t Line[1024];
        SYSTEMTIME Time;
        GetLocalTime(&Time);
        int Length = swprintf_s(Line, L"[%02d:%02d:%02d] ", Time.wHour, Time.wMinute, Time.wSecond);
        if (Length > 0)
        {
            va_list Args;
            va_start(Args, Format);
            vswprintf_s(Line + Length, _countof(Line) - Length, Format, Args);
            va_end(Args);
        }
        OutputDebugStringW(Line);
        OutputDebugStringW(L"\n");
        EnsureLog();
        if (LogFile)
        {
            fwprintf(LogFile, L"%ls\n", Line);
            fflush(LogFile);
        }
    }
}
