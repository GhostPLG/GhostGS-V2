#pragma once

// Porte de src/BuildTweaks.cpp e src/PreferredSlots.cpp do mod original:
//   - Disable Pre-Edits    (bloqueia a pre-edicao na peca em maos)
//   - Reset on Release     (confirma a edicao quando a tecla e solta)
//   - Preferred Item Slots (reordena a quickbar pelos tipos escolhidos)
//
// O Tick() precisa rodar no game thread. Ele e chamado pelo tick por frame do
// SettingsTab (GameThread::Enqueue), com o controller vindo do LocalPlayer.
//
// IMPORTANTE: os offsets lidos aqui (0x1168, 0x1438, 0x1498, 0x1700) sao do
// FortPlayerControllerAthena. No lobby o LocalPlayer aponta para um
// FortPlayerControllerFrontEnd, cujos campos nesses offsets sao outra coisa: ler
// isso la (e hookar a vtable dele) corrompia o objeto e derrubava o jogo. Por isso
// o Tick so roda quando o controller e o do Athena.

#include "SettingsEngine.h"
#include "Settings1241.h"
#include "CustomSettings.h"

#include <windows.h>
#include <cwchar>
#include <cwctype>
#include <cstring>
#include <Xinput.h>

#pragma comment(lib, "xinput.lib")

namespace CoreV2::SettingsExtras
{
    using namespace CoreV2::Settings;

    namespace
    {
        // ============================ BuildTweaks ============================
        constexpr uint32_t ControllerBuildPreview = 0x1168;
        constexpr uint32_t ControllerEditingBuilding = 0x1438;
        constexpr int BlockEditIndex = 0x1A50 / 8;
        constexpr int IsEditingIndex = 0x1958 / 8;
        constexpr uint64_t ConfirmEditRva = 0x22F4500;

        struct FSlotHooks
        {
            void** VTables[16]{};
            void* Originals[16]{};
            volatile long Count = 0;

            void* Original(void** VTable)
            {
                for (long i = 0; i < Count; i++)
                    if (VTables[i] == VTable) return Originals[i];
                return Count ? Originals[0] : nullptr;
            }

            bool Hook(void** VTable, int Index, void* Hook)
            {
                if (!VTable || VTable[Index] == Hook || Count >= 16) return false;
                VTables[Count] = VTable;
                Originals[Count] = VTable[Index];
                InterlockedIncrement(&Count);
                DWORD OldProtect;
                VirtualProtect(&VTable[Index], sizeof(void*), PAGE_READWRITE, &OldProtect);
                VTable[Index] = Hook;
                VirtualProtect(&VTable[Index], sizeof(void*), OldProtect, &OldProtect);
                return true;
            }
        };

        FSlotHooks BlockEditHooks;

        using BlockEditFn = bool(__fastcall*)(UObj*, UObj*);

        bool __fastcall BlockEditHook(UObj* Controller, UObj* Building)
        {
            if (!Controller) return false;
            auto& S = CoreV2::CustomSettings::Settings;
            bool bPreEdit = false;
            __try
            {
                UObj* Preview = *(UObj**)((uint8_t*)Controller + ControllerBuildPreview);
                bPreEdit = S.bDisablePreEdits && Building && Building == Preview;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
            if (bPreEdit)
            {
                static bool bLogged = false;
                if (!bLogged)
                {
                    bLogged = true;
                    Log(L"[Edit] blocked a pre-edit (Disable Pre-Edits)");
                }
                return true;
            }
            auto Original = (BlockEditFn)BlockEditHooks.Original(Controller->VTable);
            if (!Original) return false;
            return Original(Controller, Building);
        }

        constexpr int PadFirst = 256, PadKeys = 18, KeyCount = PadFirst + PadKeys;
        ULONGLONG KeyPressedAt[KeyCount]{};
        bool KeyDown[KeyCount]{};
        UObj* EditingBuilding = nullptr;
        ULONGLONG EditingSince = 0;
        ULONGLONG EditEndedAt = 0;
        volatile int PendingResetKey = 0;
        UObj* PendingResetBuilding = nullptr;
        uint32_t PadDown = 0;
        uint32_t PadConnected = 0xF;
        ULONGLONG NextPadScan = 0;

        void ReadPads()
        {
            ULONGLONG Now = GetTickCount64();
            bool bScan = Now >= NextPadScan;
            if (bScan) NextPadScan = Now + 2000;
            uint32_t Down = 0;
            for (DWORD i = 0; i < XUSER_MAX_COUNT; i++)
            {
                if (!bScan && !(PadConnected & (1u << i))) continue;
                XINPUT_STATE State{};
                if (XInputGetState(i, &State) != ERROR_SUCCESS)
                {
                    PadConnected &= ~(1u << i);
                    continue;
                }
                PadConnected |= 1u << i;
                Down |= State.Gamepad.wButtons;
                if (State.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) Down |= 1u << 16;
                if (State.Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) Down |= 1u << 17;
            }
            PadDown = Down;
        }

        bool IsDown(int Key)
        {
            if (Key >= PadFirst)
                return (PadDown >> (Key - PadFirst)) & 1;
            return (GetAsyncKeyState(Key) & 0x8000) != 0;
        }

        void InstallController(UObj* Controller)
        {
            if (Controller && Controller->VTable &&
                BlockEditHooks.Hook(Controller->VTable, BlockEditIndex, (void*)&BlockEditHook))
                Log(L"[Edit] watching edit starts (Disable Pre-Edits)");
        }

        // O reset da build e detectado so por polling: a tecla segurada por mais de 150 ms
        // durante a edicao vira a tecla de reset, e ao soltar confirmamos a edicao. Antes
        // havia um hook na vtable da peca (indice 0xC20/8) chamando o original com assinatura
        // suposta; quando o indice nao era o esperado a chamada corrompia estado e o jogo
        // morria (EXCEPTION_ACCESS_VIOLATION lendo 0xffffffff).
        void ControllerTick(uint8_t* Controller)
        {
            auto Building = *(UObj**)(Controller + ControllerEditingBuilding);
            static int LoggedSetting = -1;
            if (LoggedSetting != (int)CoreV2::CustomSettings::Settings.bResetOnRelease)
            {
                LoggedSetting = (int)CoreV2::CustomSettings::Settings.bResetOnRelease;
                Log(L"[Edit] Reset on Release is %ls", LoggedSetting ? L"on" : L"off");
            }
            bool bEditOpened = false;
            if (Building != EditingBuilding)
            {
                bEditOpened = Building && !EditingBuilding;
                if (!Building) EditEndedAt = GetTickCount64();
                EditingBuilding = Building;
                EditingSince = GetTickCount64();
                static bool bLoggedWatch = false;
                if (Building && !bLoggedWatch)
                {
                    bLoggedWatch = true;
                    Log(L"[Edit] watching the reset key while editing (Reset on Release)");
                }
            }
            if (!Building)
            {
                PendingResetKey = 0;
                for (auto& Down : KeyDown) Down = false;
                return;
            }
            ULONGLONG Now = GetTickCount64();
            if (CoreV2::CustomSettings::Settings.bResetOnRelease)
            {
                ReadPads();
                int HeldKey = -1;
                ULONGLONG HeldAt = 0;
                for (int i = 1; i < KeyCount; i++)
                {
                    bool bDown = IsDown(i);
                    if (bDown && !KeyDown[i])
                        KeyPressedAt[i] = bEditOpened ? 0 : Now;
                    KeyDown[i] = bDown;
                    if (!bDown) continue;
                    // KeyPressedAt 0 = a tecla ja estava segurando quando a edicao abriu: conta
                    // como segurada desde o inicio (antes o zero era descartado e o reset nunca
                    // disparava nesse caso).
                    bool bHeld = KeyPressedAt[i] == 0 || Now - KeyPressedAt[i] >= 150;
                    if (!bHeld) continue;
                    if (HeldKey < 0 || KeyPressedAt[i] < HeldAt)
                    {
                        HeldAt = KeyPressedAt[i];
                        HeldKey = i;
                    }
                }
                if (HeldKey > 0 && PendingResetKey == 0)
                {
                    PendingResetKey = HeldKey;
                    PendingResetBuilding = Building;
                    static int Logged = 0;
                    if (Logged < 3)
                    {
                        Logged++;
                        Log(L"[Edit] reset key held (0x%X), confirming when it is let go (Reset on Release)", HeldKey);
                    }
                }
            }
            int Key = PendingResetKey;
            if (Key && !IsDown(Key))
            {
                PendingResetKey = 0;
                __try
                {
                    auto IsEditing = (bool(__fastcall*)(UObj*))((UObj*)Controller)->VTable[IsEditingIndex];
                    bool bConfirm = PendingResetBuilding == Building && IsEditing((UObj*)Controller);
                    static int Logged = 0;
                    if (Logged < 3)
                    {
                        Logged++;
                        Log(L"[Edit] reset key let go: %ls", bConfirm ? L"confirming the edit" : L"edit already over, nothing to confirm");
                    }
                    if (bConfirm)
                        At<void(__fastcall*)(UObj*)>(ConfirmEditRva)((UObj*)Controller);
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                    Log(L"[Edit] falhou ao confirmar a edicao (Reset on Release) - desligando o reset por esta sessao");
                    CoreV2::CustomSettings::Settings.bResetOnRelease = false;
                }
            }
        }

        // =========================== PreferredSlots ===========================
        constexpr uint32_t LocalPlayerController = 0x30;
        constexpr uint32_t ControllerQuickBars = 0x1498;
        constexpr uint32_t QuickBarsPrimary = 0x220;
        constexpr uint32_t QuickBarFocusedSlot = 0x0;
        constexpr uint32_t QuickBarSlots = 0x10;
        constexpr uint32_t SlotSize = 0x28;
        constexpr uint32_t SlotFlags = 0x10;
        constexpr uint8_t SlotDirty = 0x02;
        constexpr uint32_t ControllerWorldInventory = 0x1700;
        constexpr uint32_t InventoryEntries = 0x228 + 0x108;
        constexpr uint32_t EntrySize = 0x150;
        constexpr uint32_t EntryDefinition = 0x18;
        constexpr uint32_t EntryGuid = 0x50;
        constexpr uint32_t ItemRarity = 0x50;
        constexpr uint32_t WeaponAmmoData = 0x950;
        constexpr int FirstSlot = 1, LastSlot = 5;

        enum EType { Unassigned, AssaultRifle, Shotgun, SMG, Pistol, SniperBow, Launcher, Utility, Consumable, TypeCount };
        const char* TypeNames[TypeCount] = { "Unassigned", "Assault Rifle", "Shotgun", "SMG", "Pistol", "Sniper/Bow", "Launcher", "Utility", "Consumable Item" };

        struct FGuid
        {
            uint32_t A, B, C, D;
            bool operator==(const FGuid& O) const { return A == O.A && B == O.B && C == O.C && D == O.D; }
            bool IsZero() const { return !(A | B | C | D); }
        };
        struct FArray { uint8_t* Data; int32_t Num, Max; };

        UObj* WeaponDefinitionClass = nullptr;
        UObj* AthenaControllerClass = nullptr;
        UObj* ForceUpdateFunc = nullptr;
        FGuid Known[LastSlot + 1]{};
        UObj* KnownController = nullptr;
        bool bLoggedNoQuickBar = false;
        bool bLoggedSlotArray = false;
        bool bLoggedNotAthena = false;
        bool bLoggedControllerClass = false;
        bool bLoggedNoRefresh = false;

        bool Contains(const wchar_t* Text, const wchar_t* Word) { return wcsstr(Text, Word) != nullptr; }

        template <size_t N>
        bool ContainsAny(const wchar_t* Text, const wchar_t* const (&Words)[N])
        {
            for (auto Word : Words)
                if (Contains(Text, Word)) return true;
            return false;
        }

        void LowerName(UObj* Object, wchar_t* Out, size_t Count)
        {
            NameToString(Object->Name, Out, Count);
            for (wchar_t* C = Out; *C; C++)
                *C = (wchar_t)towlower(*C);
        }

        // O controller do jogador e uma classe Blueprint (Athena_PlayerController_C), entao a
        // comparacao exata de classe nao serve: aceitamos pelo nome da classe.
        bool IsAthenaController(UObj* Controller)
        {
            if (!Controller) return false;
            if (!AthenaControllerClass) AthenaControllerClass = FindClass(L"FortPlayerControllerAthena");
            if (AthenaControllerClass && IsA(Controller, AthenaControllerClass)) return true;
            wchar_t Name[256] = L"";
            if (Controller->Class) NameToString(Controller->Class->Name, Name, _countof(Name));
            return Contains(Name, L"Athena_PlayerController") || Contains(Name, L"PlayerControllerAthena");
        }

        EType TypeOf(UObj* Definition)
        {
            if (!Definition) return Unassigned;
            wchar_t Name[160];
            LowerName(Definition, Name, 160);
            static const wchar_t* const Ignored[] = { L"harvest", L"pickaxe", L"buildingitem", L"editingtool", L"trap" };
            if (ContainsAny(Name, Ignored)) return Unassigned;
            static const wchar_t* const UtilityWords[] = { L"fishingrod", L"harpoon", L"launchpad", L"grappl", L"portafort", L"rift",
                L"bush", L"decoy", L"zipline", L"glider", L"flare", L"jumppad", L"bouncer", L"shockwave", L"grenade", L"c4", L"dynamite",
                L"sticky", L"clinger", L"bomb", L"throwable", L"gadget" };
            static const wchar_t* const ConsumableWords[] = { L"medkit", L"bandage", L"shield", L"purplestuff", L"slurp", L"chillbronco",
                L"flopper", L"fish", L"chug", L"heal", L"apple", L"banana", L"mushroom", L"consumable" };
            if (ContainsAny(Name, ConsumableWords) && !Contains(Name, L"fishingrod")) return Consumable;
            static const wchar_t* const LauncherWords[] = { L"launcher", L"rocket", L"rpg", L"missile" };
            if (ContainsAny(Name, LauncherWords) && !Contains(Name, L"launchpad")) return Launcher;
            if (ContainsAny(Name, UtilityWords)) return Utility;
            static const wchar_t* const SmgWords[] = { L"smg", L"pdw", L"autoheavy", L"scavenger", L"suppressedsmg", L"rapidfire" };
            static const wchar_t* const PistolWords[] = { L"pistol", L"revolver", L"handcannon", L"sixshooter", L"deagle" };
            static const wchar_t* const SniperWords[] = { L"sniper", L"hunting", L"bow", L"crossbow" };
            if (!WeaponDefinitionClass) WeaponDefinitionClass = FindClass(L"FortWeaponItemDefinition");
            if (WeaponDefinitionClass && IsA(Definition, WeaponDefinitionClass))
            {
                wchar_t Ammo[192];
                NameToString(*(FName*)((uint8_t*)Definition + WeaponAmmoData + 0x10), Ammo, 192);
                for (wchar_t* C = Ammo; *C; C++) *C = (wchar_t)towlower(*C);
                if (Contains(Ammo, L"shells")) return Shotgun;
                if (ContainsAny(Name, SmgWords)) return SMG;
                if (ContainsAny(Name, PistolWords)) return Pistol;
                if (Contains(Ammo, L"rocket") || Contains(Ammo, L"explosive")) return Launcher;
                if (Contains(Ammo, L"medium")) return AssaultRifle;
                if (Contains(Ammo, L"light")) return SMG;
                if (Contains(Ammo, L"heavy") || Contains(Ammo, L"arrow")) return SniperBow;
            }
            if (Contains(Name, L"shotgun")) return Shotgun;
            if (ContainsAny(Name, SmgWords)) return SMG;
            if (ContainsAny(Name, PistolWords)) return Pistol;
            if (ContainsAny(Name, SniperWords)) return SniperBow;
            if (Contains(Name, L"assault") || Contains(Name, L"_ar_") || Contains(Name, L"minigun") || Contains(Name, L"lmg")) return AssaultRifle;
            return Unassigned;
        }

        int Rarity(UObj* Definition) { return Definition ? *((uint8_t*)Definition + ItemRarity) : 0; }

        bool SameItemKind(UObj* A, UObj* B)
        {
            if (!A || !B) return false;
            wchar_t NameA[160], NameB[160];
            LowerName(A, NameA, 160);
            LowerName(B, NameB, 160);
            auto CutA = wcsstr(NameA, L"_athena"), CutB = wcsstr(NameB, L"_athena");
            if (!CutA || !CutB) return false;
            *CutA = *CutB = 0;
            return wcscmp(NameA, NameB) == 0;
        }

        UObj* DefinitionOf(uint8_t* Controller, const FGuid& Guid)
        {
            auto Inventory = *(uint8_t**)(Controller + ControllerWorldInventory);
            if (!Inventory) return nullptr;
            auto Entries = (FArray*)(Inventory + InventoryEntries);
            if (!Entries->Data || Entries->Num <= 0 || Entries->Num > 256) return nullptr;
            for (int32_t i = 0; i < Entries->Num; i++)
            {
                auto Entry = Entries->Data + (size_t)i * EntrySize;
                if (*(FGuid*)(Entry + EntryGuid) == Guid)
                    return *(UObj**)(Entry + EntryDefinition);
            }
            return nullptr;
        }

        FGuid FirstItem(uint8_t* Slot)
        {
            auto Items = (FArray*)Slot;
            return Items->Data && Items->Num > 0 ? *(FGuid*)Items->Data : FGuid{};
        }

        int SlotType(int Slot)
        {
            int Type = CoreV2::CustomSettings::Settings.LoadoutSlot[Slot - 1];
            return Type > Unassigned && Type < TypeCount ? Type : Unassigned;
        }

        // O HUD guarda o icone por slot e so redesenha o slot cujo flag mudou. Depois de
        // trocar os itens, marcamos todos os slots como sujos: senao o slot de origem
        // continua mostrando o icone do item que foi para o slot configurado.
        void Swap(uint8_t* Bar, uint8_t* Slots, int From, int To)
        {
            auto A = Slots + (size_t)From * SlotSize, B = Slots + (size_t)To * SlotSize;
            uint8_t Items[16];
            memcpy(Items, A, 16);
            memcpy(A, B, 16);
            memcpy(B, Items, 16);
            uint8_t FlagsA = A[SlotFlags], FlagsB = B[SlotFlags];
            A[SlotFlags] = (uint8_t)((FlagsA & ~0x08) | (FlagsB & 0x08) | SlotDirty);
            B[SlotFlags] = (uint8_t)((FlagsB & ~0x08) | (FlagsA & 0x08) | SlotDirty);
            auto& Focused = *(int32_t*)(Bar + QuickBarFocusedSlot);
            if (Focused == From) Focused = To;
            else if (Focused == To) Focused = From;
            for (int i = FirstSlot; i <= LastSlot; i++)
                Slots[(size_t)i * SlotSize + SlotFlags] |= SlotDirty;
        }

        void Refresh(UObj* Controller)
        {
            if (!ForceUpdateFunc)
                ForceUpdateFunc = FindFunction(L"ClientForceUpdateQuickbar", L"FortPlayerController");
            if (!ForceUpdateFunc)
            {
                if (!bLoggedNoRefresh)
                {
                    bLoggedNoRefresh = true;
                    Log(L"[Slots] ClientForceUpdateQuickbar nao encontrada; a barra pode ficar desenhada errada");
                }
                return;
            }
            struct { uint8_t QuickBar; uint8_t Pad[15]; } Params{};
            ProcessEvent(Controller, ForceUpdateFunc, &Params);
        }

        int TargetSlot(uint8_t* Controller, const FGuid (&Now)[LastSlot + 1], int From, UObj* Definition, int Type, bool& bRaritySwap)
        {
            bRaritySwap = false;
            if (Type == Unassigned) return -1;
            int RarityTarget = -1;
            for (int Slot = FirstSlot; Slot <= LastSlot; Slot++)
            {
                if (SlotType(Slot) != Type) continue;
                if (Slot == From) return -1;
                if (Now[Slot].IsZero()) return Slot;
                auto Occupant = DefinitionOf(Controller, Now[Slot]);
                if (TypeOf(Occupant) != Type) return Slot;
                if (RarityTarget < 0 && Rarity(Definition) > Rarity(Occupant) && SameItemKind(Definition, Occupant))
                    RarityTarget = Slot;
            }
            bRaritySwap = RarityTarget >= 0;
            return RarityTarget;
        }

        void UpdateSlots(uint8_t* Controller)
        {
            auto QuickBars = *(uint8_t**)(Controller + ControllerQuickBars);
            if (!QuickBars)
            {
                if (!bLoggedNoQuickBar)
                {
                    bLoggedNoQuickBar = true;
                    Log(L"[Slots] sem quickbar no controller ainda (controller %p)", (void*)Controller);
                }
                return;
            }
            auto Bar = QuickBars + QuickBarsPrimary;
            auto SlotArray = (FArray*)(Bar + QuickBarSlots);
            if (!SlotArray->Data || SlotArray->Num <= LastSlot || SlotArray->Num > 16)
            {
                if (!bLoggedSlotArray)
                {
                    bLoggedSlotArray = true;
                    Log(L"[Slots] quickbar estranha: data=%p num=%d max=%d (bar=%p)",
                        (void*)SlotArray->Data, SlotArray->Num, SlotArray->Max, (void*)Bar);
                }
                return;
            }
            bool bFirstLook = (UObj*)Controller != KnownController;
            KnownController = (UObj*)Controller;
            FGuid Now[LastSlot + 1]{};
            for (int i = FirstSlot; i <= LastSlot; i++)
                Now[i] = FirstItem(SlotArray->Data + (size_t)i * SlotSize);
            bool bWasFull = true;
            for (int i = FirstSlot; i <= LastSlot; i++)
                bWasFull = bWasFull && !Known[i].IsZero();
            if (!bFirstLook && !bWasFull && CoreV2::CustomSettings::Settings.bPreferredSlots)
            {
                bool bMoved = false;
                for (int i = FirstSlot; i <= LastSlot; i++)
                {
                    if (Now[i].IsZero()) continue;
                    bool bNew = true;
                    for (int k = FirstSlot; k <= LastSlot && bNew; k++)
                        bNew = !(Known[k] == Now[i]);
                    if (!bNew) continue;
                    auto Definition = DefinitionOf(Controller, Now[i]);
                    int Type = TypeOf(Definition);
                    bool bRaritySwap = false;
                    int Target = TargetSlot(Controller, Now, i, Definition, Type, bRaritySwap);
                    if (Target < FirstSlot || Target > LastSlot) continue;
                    Swap(Bar, SlotArray->Data, i, Target);
                    FGuid Moved = Now[i];
                    Now[i] = Now[Target];
                    Now[Target] = Moved;
                    bMoved = true;
                    wchar_t Name[128] = L"";
                    if (Definition) NameToString(Definition->Name, Name, 128);
                    Log(L"[Slots] %ls (%hs) went to slot %d, moved to loadout slot %d%hs", Name, TypeNames[Type], i, Target,
                        bRaritySwap ? " (higher rarity swap)" : "");
                }
                if (bMoved) Refresh((UObj*)Controller);
            }
            memcpy(Known, Now, sizeof(Known));
        }
    }

    // Chamado no game thread a cada frame (tick do SettingsTab), com o controller do LocalPlayer.
    inline void Tick(UObj* Controller, UObj* LocalPlayer)
    {
        if (!Controller) return;
        auto& S = CoreV2::CustomSettings::Settings;
        if (!bLoggedControllerClass)
        {
            bLoggedControllerClass = true;
            wchar_t Name[256] = L"";
            if (Controller->Class) NameToString(Controller->Class->Name, Name, _countof(Name));
            Log(L"[Settings] extras: controller %p (classe=%ls)", (void*)Controller, Name);
        }
        if (!S.bDisablePreEdits && !S.bResetOnRelease && !S.bPreferredSlots) return;
        __try
        {
            // No lobby o LocalPlayer aponta para um FortPlayerControllerFrontEnd. Os offsets
            // abaixo sao do FortPlayerControllerAthena; le-los no FrontEnd (e hookar a vtable
            // dele) corrompia o objeto e derrubava o jogo ao abrir a aba.
            if (!IsAthenaController(Controller))
            {
                if (!bLoggedNotAthena)
                {
                    bLoggedNotAthena = true;
                    wchar_t Name[256] = L"";
                    if (Controller->Class) NameToString(Controller->Class->Name, Name, _countof(Name));
                    Log(L"[Slots] controller %p nao e o controller Athena (classe=%ls); extras parados", (void*)Controller, Name);
                }
                EditingBuilding = nullptr;
                PendingResetKey = 0;
                PendingResetBuilding = nullptr;
                return;
            }
            if (S.bDisablePreEdits || S.bResetOnRelease)
            {
                InstallController(Controller);
                ControllerTick((uint8_t*)Controller);
            }
            if (S.bPreferredSlots)
                UpdateSlots((uint8_t*)Controller);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            PendingResetKey = 0;
        }
        (void)LocalPlayer;
    }
}
