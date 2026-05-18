#include "PlayFabConfig.h"

#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogConnectFourPlayFabConfig, Log, All);

namespace ConnectFourPlayFab
{
    static const TCHAR* CustomIdFileRel = TEXT("PlayFab/PlayerCustomId.txt");

    // Returns true if this process is the first ConnectFour.exe instance on the machine.
    // Uses a named mutex; the OS releases it automatically when the process exits.
    // We intentionally leak the handle (static) so it lives for the whole process.
    static bool IsPrimaryInstance()
    {
#if PLATFORM_WINDOWS
        static bool bChecked = false;
        static bool bIsPrimary = true;
        if (!bChecked)
        {
            bChecked = true;
            HANDLE Mutex = ::CreateMutexW(nullptr, 1 /*bInitialOwner*/, L"Local\\ConnectFour_PrimaryInstance_Mutex");
            if (Mutex == nullptr)
            {
                // Can't tell — assume primary so behavior degrades gracefully.
                bIsPrimary = true;
            }
            else
            {
                bIsPrimary = (::GetLastError() != ERROR_ALREADY_EXISTS);
                // Deliberately do NOT close the handle — we want to hold the mutex
                // for the lifetime of this process so other instances see ALREADY_EXISTS.
            }
        }
        return bIsPrimary;
#else
        return true;
#endif
    }

    FString GetOrCreateCustomId()
    {
        FString Override;
        if (FParse::Value(FCommandLine::Get(), TEXT("PlayFabCustomId="), Override))
        {
            Override = Override.TrimStartAndEnd();
            // PlayFab Client/LoginWithCustomID requires a non-empty CustomId
            // (max 100 chars); 4 chars is plenty for testing aliases like
            // "clientA" / "clientB".
            if (Override.Len() >= 4)
            {
                return Override;
            }
        }

        // If another ConnectFour.exe is already running on this machine, generate a
        // fresh transient identity for this run so two manually-launched instances
        // on the same PC don't collide on the persisted SaveGame GUID.
        // (Real installs on different PCs each get their own persisted identity normally.)
        if (!IsPrimaryInstance())
        {
            const FString Transient = FString::Printf(
                TEXT("connectfour-tmp-%s"),
                *FGuid::NewGuid().ToString(EGuidFormats::Digits));
            UE_LOG(LogConnectFourPlayFabConfig, Warning,
                TEXT("Detected another ConnectFour instance running — using transient identity '%s' (not persisted) ")
                TEXT("so this client gets a unique PlayFab account. To force a specific id, pass -PlayFabCustomId=<name>."),
                *Transient);
            return Transient;
        }

        const FString FilePath = FPaths::Combine(FPaths::ProjectSavedDir(), CustomIdFileRel);

        FString Existing;
        if (FFileHelper::LoadFileToString(Existing, *FilePath))
        {
            Existing = Existing.TrimStartAndEnd();
            if (Existing.Len() >= 10)
            {
                return Existing;
            }
        }

        const FString Created = FString::Printf(
            TEXT("connectfour-%s"),
            *FGuid::NewGuid().ToString(EGuidFormats::Digits));

        IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), /*Tree*/ true);
        FFileHelper::SaveStringToFile(Created, *FilePath);
        return Created;
    }
}
