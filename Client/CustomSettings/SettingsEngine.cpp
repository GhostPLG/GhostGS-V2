#include "SettingsEngine.h"
#include "Settings1241.h"

// ProcessEventIndex vem do Natives.h do Core (resolvido por versao pelo Finder).
// Se o include abaixo falhar no seu projeto, adicione Core/Public aos include dirs do Client
// ou troque por #include "Natives.h".
#include "../../Core/Public/Natives.h"

#include <windows.h>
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
kwargs        constexpr int32_t ChunkShift = 0x10000;

        UObj* StringToNameDefault = nullptr;
        UObj* StringToNameFunc = nullptr;
        bool bNameLookupsTried = false;

        FILE* LogFile = nullptr;
        const wchar_t* LogPath = L"";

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
            LogPath = file;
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
        FStr Text{};
        At<void(__fastcall*)(FName*, FStr*)>(AppendStringRva)(&Name, &Text);
        wcsncpy_s(Out, Count, Text.Data ? Text.Data : L"", _TRUNCATE);
        if (Text.Data) free(Text.Data);
    }

    bool NameIs(FName Name, const wchar_t* Text)
    {
        wchar_t Buffer[256];
        NameToString(Name, Buffer, _countof(Buffer));
        return wcscmp(Buffer, Text) == 0;
    }

    bool IsA(UObj* Object, UObj* Class)
    {
        if (!Object || !Class) return false;
        for (UObj* Struct = Object->Class; Struct; Struct = Struct->Outer)
        {
            if (Struct == Class) return true;
            // sobe pela superclasse do UStruct
            Struct = Struct->Class ? Struct : Struct;
        }
        return false;
    }

    UObj* FindObject(const wchar_t* Name)
    {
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
        Out.Data = static_cast<wchar_t*>(malloc(Length * sizeof(wchar_t)));
        if (Out.Data)
        {
            memcpy(Out.Data, Text, Length * sizeof(wchar_t));
            Out.Num = Out.Max = static_cast<int32_t>(Length);
        }
        return Out;
    }

    void FreeString(FStr& String)
    {
        if (String.Data) free(String.Data);
        String.Data = nullptr;
        String.Num = String.Max = 0;
    }

    FName MakeName(const wchar_t* Text)
    {
        if (!bNameLookupsTried)
        {
            bNameLookupsTried = true;
            StringToNameDefault = FindObject(L"Default__KismetStringLibrary");
            StringToNameFunc = FindFunction(L"Conv_StringToName", L"KismetStringLibrary");
        }
        if (!StringToNameDefault || !StringToNameFunc) return FName{};

        struct { FStr InString; FName ReturnValue; } Params{};
        Params.InString = MakeString(Text);
        ProcessEvent(StringToNameDefault, StringToNameFunc, &Params);
        FreeString(Params.InString);
        return Params.ReturnValue;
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
