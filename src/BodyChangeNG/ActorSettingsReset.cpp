#include "BodyChangeNG/ActorSettingsReset.h"

#include "BodyChangeNG/ActorRegistry.h"
#include "BodyChangeNG/FrameTasks.h"
#include "BodyChangeNG/FaceSkinOverrides.h"
#include "BodyChangeNG/RuntimeCompatibility.h"
#include "BodyChangeNG/PlayerTint.h"
#include "BodyChangeNG/RaceMenuBodyMorph.h"
#include "BodyChangeNG/RaceMenuOverlay.h"
#include "BodyChangeNG/SkinApplication.h"

#include <unordered_set>

namespace
{
    [[nodiscard]] bcn::actor_settings_reset::Result QueueActorReset(
        RE::Actor* actor, const bool includeTint, const bool ownedMorphsOnly = false,
        const bool resetSharedBase = false)
    {
        if (!actor || !actor->GetActorBase() || !bcn::frame_tasks::Active() ||
            !SKSE::GetTaskInterface() || bcn::runtime::ResolveGameBranch(REL::Module::get().version()) ==
                bcn::runtime::GameBranch::unsupported) return {};

        bcn::ActorRegistry::Get().ResetSelectionsToDefaults(actor);
        bcn::overlay::DiscardPreviewsForReset(actor);
        bool accepted = bcn::racemenu::QueueClearBodyChangeMorphs(actor, ownedMorphsOnly);
        accepted = (bcn::skin_application::QueueClear(actor,
            bcn::skin_transaction::Mode::commit, resetSharedBase) ==
            bcn::skin_application::ApplyResult::queued) && accepted;

        if (const auto* base = actor->GetActorBase();
            base && base->GetSex() == RE::SEX::kFemale) {
            accepted = (bcn::skin_application::QueueClearFutanari(actor,
                bcn::skin_application::FutanariSelectionMode::restore) ==
                bcn::skin_application::ApplyResult::queued) && accepted;
        }

        // Every area must accept its reset task. The verifier separately checks
        // whether the deferred native overlay removals actually completed.
        for (const auto area : bcn::overlay::kAreas) {
            accepted = (bcn::overlay::QueueReset(actor, area) ==
                bcn::overlay::ApplyResult::queued) && accepted;
        }
        if (includeTint && actor->IsPlayerRef()) {
            const auto tint = bcn::player_tint::SnapshotPersistedState();
            if (tint.pack || !tint.layers.empty() || !tint.backups.empty()) {
                accepted = (bcn::player_tint::QueueRestoreAll(true) ==
                    bcn::player_tint::ApplyResult::queued) && accepted;
            }
        }
        // Queue acceptance is only an admission result; Verify still checks
        // each backend's live state before cleanup can become ready.
        return { .actors = 1U, .accepted = accepted };
    }
}

namespace bcn::actor_settings_reset
{
    Result QueueActor(RE::Actor* actor)
    {
        return QueueActorReset(actor, true);
    }

    Result QueueAll(const bool ownedMorphsOnly)
    {
        if (!frame_tasks::Active() || !SKSE::GetTaskInterface() ||
            runtime::ResolveGameBranch(REL::Module::get().version()) ==
                runtime::GameBranch::unsupported) return {};
        std::unordered_set<RE::FormID> actorIds;
        const auto saved = ActorRegistry::Get().SnapshotAll();
        actorIds.reserve(saved.size() + 1U);
        for (const auto& state : saved) {
            if (state.actorFormID != 0U) actorIds.insert(state.actorFormID);
        }
        // Face ownership has an independent co-save record, including older saves.
        for (const auto& face : face_skin::SnapshotBaselines()) actorIds.insert(face.actor);
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            actorIds.insert(player->GetFormID());
        }

        Result result{ .accepted = true };
        for (const auto actorId : actorIds) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorId);
            if (!actor) {
                result.accepted = false;
                continue;
            }
            const auto queued = QueueActorReset(actor, true, ownedMorphsOnly, true);
            result.actors += queued.actors;
            // A batch is accepted only when every actor's required reset work
            // was admitted. One successful actor must not mask another failure.
            result.accepted = queued.accepted && result.accepted;
        }

        // RaceMenu may still contain an owned morph key from an older save
        // schema even when that actor no longer has an ASTR registry record.
        const auto allMorphsQueued = racemenu::QueueClearAllBodyChangeMorphs(
            { actorIds.begin(), actorIds.end() }, ownedMorphsOnly);
        result.accepted = allMorphsQueued && result.accepted;
        return result;
    }
}
