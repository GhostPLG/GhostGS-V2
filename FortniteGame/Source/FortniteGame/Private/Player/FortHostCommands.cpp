#include "pch.h"
#include "Player/FortHostCommands.h"
#include "Player/FortCheatManager.h"
#include "Player/FortPlayerController.h"
#include "Athena/FortPlayerControllerAthena.h"
#include "Athena/FortPlayerStateAthena.h"
#include "Athena/FortPlayerPawnAthena.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameThread.h"
#include "Hooks.h"
#include "Log.h"
#include "Templates/Casts.h"

#include <cwchar>
#include <format>
#include <string>

static constexpr DWORD MaxCommandBytes = 1024;

static TArray<AFortPlayerController*> PlayersInMatch()
{
    TArray<AFortPlayerController*> Players;
    UWorld* World = GWorld;
    AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
    if (!GameState)
    {
        return Players;
    }
    const TArray<APlayerState*>& PlayerArray = GameState->PlayerArray;
    for (APlayerState* PlayerState : PlayerArray)
    {
        UObject* Owner = PlayerState ? reinterpret_cast<UObject*>(PlayerState->GetOwner()) : nullptr;
        if (AFortPlayerController* Player = Owner ? Cast<AFortPlayerController>(Owner) : nullptr)
        {
            Players.Add(Player);
        }
    }
    return Players;
}

// ---------------------------------------------------------------------------------------
// spawnbot for builds without Epic's player bots (before 11.00, e.g. 7.40)
//
// Core's own spawnbot answers "spawnbot needs a build with Epic's player bots (11.00+)"
// there. This is Erbium's approach: a bot is a player made by hand (pawn + controller +
// player state), possessed, and put in the match like a joining player would be.
// ---------------------------------------------------------------------------------------

static int32_t SpawnBotCount(const std::wstring& Line, size_t NameAt, size_t NameLength)
{
    int32_t Count = 1;
    std::wstring Rest = Line.substr(NameAt + NameLength);
    const size_t First = Rest.find_first_not_of(L" \t");
    if (First == std::wstring::npos)
    {
        return Count;
    }
    Rest.erase(0, First);
    wchar_t* End = nullptr;
    const long Value = std::wcstol(Rest.c_str(), &End, 10);
    if (End != Rest.c_str() && Value > 0)
    {
        Count = static_cast<int32_t>(Value);
    }
    return Count > 50 ? 50 : Count;
}

static int32_t CountFromFString(const FString& Arguments)
{
    int32_t Count = 1;
    const wchar_t* Text = *Arguments;
    if (Text)
    {
        wchar_t* End = nullptr;
        const long Value = std::wcstol(Text, &End, 10);
        if (End != Text && Value > 0)
        {
            Count = static_cast<int32_t>(Value);
        }
    }
    return Count > 50 ? 50 : Count;
}

static int32_t SpawnManualBots(AFortPlayerController* Caller, int32_t Count)
{
    if (!Caller)
    {
        return 0;
    }
    APawn* CallerPawn = Caller->Pawn;
    UWorld* World = CallerPawn ? CallerPawn->GetWorld() : nullptr;
    AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
    if (!World || !GameMode || !CallerPawn)
    {
        Log::Warning(L"spawnbot: no pawn, game mode or world to spawn bots in");
        return 0;
    }

    UClass* const ControllerClass = GameMode->PlayerControllerClass;
    UClass* const PawnClass = GameMode->GetDefaultPawnClassForController(Caller);
    if (!ControllerClass || !PawnClass)
    {
        Log::Warning(L"spawnbot: the game mode has no player controller or default pawn class");
        return 0;
    }

    int32_t Spawned = 0;
    for (int32_t Index = 0; Index < Count; ++Index)
    {
        const FTransform Transform = CallerPawn->GetTransform();

        AFortPlayerPawnAthena* Pawn = Cast<AFortPlayerPawnAthena>(
            World->SpawnActor(PawnClass, &Transform));
        AFortPlayerControllerAthena* Controller =
            static_cast<AFortPlayerControllerAthena*>(World->SpawnActor(ControllerClass, &Transform));
        if (!Pawn || !Controller)
        {
            Log::Warning(L"spawnbot: the pawn or controller couldn't be spawned");
            continue;
        }

        Controller->Possess(Pawn);
        Controller->MyFortPawn = Pawn;

        AFortPlayerStateAthena* PlayerState = Cast<AFortPlayerStateAthena>(
            World->SpawnActor(AFortPlayerStateAthena::StaticClass(), &Transform));
        if (!PlayerState)
        {
            Log::Warning(L"spawnbot: the player state couldn't be spawned");
            continue;
        }

        PlayerState->SetOwner(Controller);
        Controller->PlayerState = PlayerState;
        Pawn->PlayerState = PlayerState;

        Pawn->SetMaxHealth(100.f);

        ++Spawned;
    }

    Log::Info(L"spawnbot: {} bot(s) spawned around the player", Spawned);
    return Spawned;
}

// ---------------------------------------------------------------------------------------
// The console: UFortCheatManager::SpawnBot is the Core command that answers "needs 11.00+".
// The detour replaces it, so "cheat spawnbot [count]" in the game's console spawns the bots
// with the manual code above.
// ---------------------------------------------------------------------------------------

static void (*SpawnBotOriginal)(UFortCheatManager*, const FString&) = nullptr;

static void SpawnBotHook(UFortCheatManager* Self, const FString& Arguments)
{
    AFortPlayerController* PlayerController = Self ? Self->GetPlayerController() : nullptr;
    if (!PlayerController)
    {
        Log::Warning(L"spawnbot: the cheat manager has no player controller");
        return;
    }

    const int32_t Count = CountFromFString(Arguments);
    const int32_t Spawned = SpawnManualBots(PlayerController, Count);
    Log::Info(L"Host command: spawnbot asked for {}, spawned {}", Count, Spawned);
}

static void InstallSpawnBotHook()
{
    // A member function pointer of a non-virtual method holds its code address, its first word (MSVC).
    void (UFortCheatManager::*Member)(const FString&) = &UFortCheatManager::SpawnBot;
    void* Target = *reinterpret_cast<void**>(&Member);

    Hooks::Detour(L"UFortCheatManager::SpawnBot", Target,
        reinterpret_cast<void*>(&SpawnBotHook),
        reinterpret_cast<void**>(&SpawnBotOriginal));
}

static bool TryHostSpawnBot(const std::wstring& Line, AFortPlayerController* Caller)
{
    static const std::wstring Names[] = { L"spawnbot", L"bot" };
    for (const std::wstring& Name : Names)
    {
        if (Line.compare(0, Name.size(), Name) != 0)
        {
            continue;
        }
        if (Line.size() > Name.size() && Line[Name.size()] != L' ' && Line[Name.size()] != L'\t')
        {
            continue;
        }
        const int32_t Count = SpawnBotCount(Line, 0, Name.size());
        const int32_t Spawned = SpawnManualBots(Caller, Count);
        Log::Info(L"Host command: spawnbot asked for {}, spawned {}", Count, Spawned);
        return true;
    }
    return false;
}

static void Run(const std::wstring& Line)
{
    Log::Info(L"Host command: {}", Line);

    const TArray<AFortPlayerController*> Players = PlayersInMatch();
    if (Players.Num() == 0)
    {
        Log::Info(L"Host command: nobody is in this server's match, and a command runs on a player");
        return;
    }
    if (Line == L"players")
    {
        for (AFortPlayerController* Player : Players)
        {
            Log::Info(L"Host command: {}", static_cast<APlayerState*>(Player->PlayerState)->GetPlayerName().ToStdString());
        }
        return;
    }

    // spawnbot / bot: on builds without Epic's player bots the cheat answers "needs 11.00+",
    // so the host makes the bots itself (Erbium's way).
    if (TryHostSpawnBot(Line, Players[0]))
    {
        return;
    }

    // As "cheat <command>" from a player, without asking whether that player may cheat: the host decides. It runs on the
    // first player in the match, on "/Name/", or on everyone with "/all/". The answers go to the server's log.
    const FString Command(Line.c_str());
    FString Rest;
    FString Target;
    const bool bEveryone = UFortCheatManager::SplitCheatTarget(Command, Rest, Target) && Target.Equals(TEXT("all"), ESearchCase::IgnoreCase);
    APlayerController::bMessagesToLog = true;
    if (bEveryone)
    {
        for (AFortPlayerController* Player : Players)
        {
            Player->RunServerCheat(Rest);
        }
    }
    else
    {
        Players[0]->RunServerCheat(Command);
    }
    APlayerController::bMessagesToLog = false;
}

static void Take(const char* Bytes, DWORD Size)
{
    const int Length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Bytes, static_cast<int>(Size), nullptr, 0);
    if (Length <= 0)
    {
        return;
    }
    std::wstring Line(Length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, Bytes, static_cast<int>(Size), Line.data(), Length);
    for (wchar_t& Char : Line)
    {
        if (Char < L' ')
        {
            Char = L' ';
        }
    }
    const auto Trim = [&Line]
    {
        const size_t First = Line.find_first_not_of(L' ');
        Line = First == std::wstring::npos ? std::wstring() : Line.substr(First, Line.find_last_not_of(L' ') - First + 1);
    };
    Trim();
    // In the game a command starts with "cheat"; here it may.
    if (_wcsnicmp(Line.c_str(), L"cheat ", 6) == 0)
    {
        Line.erase(0, 6);
        Trim();
    }
    if (!Line.empty())
    {
        GameThread::Enqueue([Line] { Run(Line); });
    }
}

static DWORD WINAPI Serve(void*)
{
    const std::wstring Name = std::format(L"\\\\.\\pipe\\CoreV2.Server.{}", GetCurrentProcessId());
    // No security attributes: the default lets the account, administrators and SYSTEM write, and everyone else at most read,
    // which an inbound pipe gives nobody.
    const HANDLE Pipe = CreateNamedPipeW(Name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, MaxCommandBytes, 0, nullptr);
    if (Pipe == INVALID_HANDLE_VALUE)
    {
        Log::Warning(L"Host commands: the pipe can't be opened ({}), so this server takes none", GetLastError());
        return 0;
    }
    Log::Info(L"Host commands: ready");

    for (;;)
    {
        // ERROR_NO_DATA: whoever connected wrote and closed already; what was written is still there.
        const DWORD Error = ConnectNamedPipe(Pipe, nullptr) ? ERROR_SUCCESS : GetLastError();
        if (Error != ERROR_SUCCESS && Error != ERROR_PIPE_CONNECTED && Error != ERROR_NO_DATA)
        {
            Log::Warning(L"Host commands: stopped ({})", Error);
            CloseHandle(Pipe);
            return 0;
        }
        char Bytes[MaxCommandBytes];
        DWORD Size = 0;
        if (ReadFile(Pipe, Bytes, MaxCommandBytes, &Size, nullptr) && Size > 0)
        {
            Take(Bytes, Size);
        }
        DisconnectNamedPipe(Pipe);
    }
}

void FortHostCommands::Listen()
{
    InstallSpawnBotHook();
    if (const HANDLE Thread = CreateThread(nullptr, 0, &Serve, nullptr, 0, nullptr))
    {
        CloseHandle(Thread);
    }
}
