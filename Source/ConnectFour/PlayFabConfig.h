#pragma once

#include "CoreMinimal.h"

namespace ConnectFourPlayFab
{
    /**
     * Returns the per-device anonymous PlayFab CustomId. Order of precedence:
     *   1. -PlayFabCustomId=<id> on the command line (lets you run two clients
     *      side-by-side on one PC for online testing).
     *   2. The string previously persisted to Saved/PlayFab/PlayerCustomId.txt
     *      (so the same install always logs in as the same anonymous player).
     *   3. A freshly generated GUID-based id, persisted for next launch.
     *
     * Always returns a string of length >= 10, which is what
     * Client/LoginWithCustomID requires.
     */
    FString GetOrCreateCustomId();
}
