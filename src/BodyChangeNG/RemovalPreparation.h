#pragma once

#include "BodyChangeNG/ActorState.h"
#include "BodyChangeNG/PlayerTint.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace bcn::removal
{
    enum class Phase { idle, queued, running, ready, incomplete, failed };
    struct Status {
        Phase phase{};
        std::size_t pendingActors{};
        bool nativeSkinPending{}, nativeAddonPending{}, morphsPending{}, tintPending{}, facePending{}, rebuildUnverified{};
        std::uint64_t epoch{};
    };
    [[nodiscard]] constexpr bool CleanupComplete(const Status& status)
    {
        return status.phase == Phase::running && !status.pendingActors &&
            !status.nativeSkinPending && !status.nativeAddonPending && !status.morphsPending &&
            !status.tintPending && !status.facePending && !status.rebuildUnverified;
    }
    [[nodiscard]] bool Begin();
    [[nodiscard]] Status Snapshot();
    // Resuming does not restore erased selections. Rules are never deleted.
    [[nodiscard]] bool Resume();
}
