#pragma once

#include "BodyChangeNG/ActorState.h"
#include "BodyChangeNG/FaceSkinPolicy.h"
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
    [[nodiscard]] constexpr bool RecoveryJournalComplete(
        bool intentSeen, bool intentValid, bool completionMarker,
        bool actorRecordSeen, bool actorsDecoded, bool faceRecordDecoded,
        bool tintRecordDecoded) noexcept
    {
        return intentSeen && intentValid && completionMarker && actorRecordSeen &&
            actorsDecoded && faceRecordDecoded && tintRecordDecoded;
    }

    struct RecoveryJournal final
    {
        std::vector<ActorState> actors;
        std::vector<face_skin::Baseline> faceBaselines;
        player_tint::PersistedState tint;
    };

    [[nodiscard]] std::optional<RecoveryJournal> SnapshotRecoveryJournal();
    void CaptureRecoveryJournal();
    void RestoreRecoveryJournal(RecoveryJournal journal);
    void MarkRecoveryJournalInvalid();
    [[nodiscard]] bool RecoveryJournalInvalid();
    void ClearRecoveryJournal();

    [[nodiscard]] bool Begin();
    [[nodiscard]] Status Snapshot();
    // A failed/incomplete removal restores the pre-removal actor and tint choices.
    [[nodiscard]] bool Resume();
}
