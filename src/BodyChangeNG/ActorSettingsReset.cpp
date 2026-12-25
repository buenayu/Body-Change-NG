#include "BodyChangeNG/ActorSettingsReset.h"

#include "BodyChangeNG/ActorRegistry.h"
#include "BodyChangeNG/NativeAddonSkinBackend.h"
#include "BodyChangeNG/NativeSkinBackend.h"
#include "BodyChangeNG/FrameTasks.h"
#include "BodyChangeNG/FaceSkinOverrides.h"
#include "BodyChangeNG/RuntimeCompatibility.h"
#include "BodyChangeNG/PlayerTint.h"
#include "BodyChangeNG/RaceMenuBodyMorph.h"
#include "BodyChangeNG/RaceMenuOverlay.h"
#include "BodyChangeNG/SkinApplication.h"

#include <unordered_set>
#include <vector>

namespace
{
    [[nodiscard]] bcn::actor_settings_reset::Result QueueActorReset(
        RE::Actor* actor, const bool includeTint, const bool ownedMorphsOnly = false,
        const bool resetSharedBase = false, const bool deferSelectionCommit = false,
        const bool forceFaceRebuild = false)
    {
        if (!actor || !actor->GetActorBase() || !bcn::frame_tasks::Active() ||
            !SKSE::GetTaskInterface() || bcn::runtime::ResolveGameBranch(REL::Module::get().version()) ==
                bcn::runtime::GameBranch::unsupported) return {};

        const auto beforeReset = bcn::ActorRegistry::Get().Snapshot(actor);
        const auto hadOverlayPreview = bcn::overlay::HasActivePreview(actor);
        // Keep the original selection and ownership evidence intact while
        // individual backend tasks are being admitted. QueueReset reads the
        // committed Default sentinel when its callback runs, so the registry
        // can be committed after every required enqueue has succeeded.
        bool accepted = bcn::racemenu::QueueClearBodyChangeMorphs(actor, ownedMorphsOnly);
        accepted = (bcn::skin_application::QueueClear(actor,
            bcn::skin_transaction::Mode::commit, resetSharedBase, forceFaceRebuild) ==
            bcn::skin_application::ApplyResult::queued) && accepted;

        if (const auto* base = actor->GetActorBase();
            base && base->GetSex() == RE::SEX::kFemale) {
            accepted = (bcn::skin_application::QueueClearFutanari(actor,
                bcn::skin_application::FutanariSelectionMode::restore) ==
                bcn::skin_application::ApplyResult::queued) && accepted;
        }

        // Do not require the optional Overlay interface for actors that have
        // no owned paint or active preview. Existing pending ownership is kept
        // in the snapshot and must accept a reset task.
        for (const auto area : bcn::overlay::kAreas) {
            const auto hasOwnedItems = beforeReset &&
                !beforeReset->overlay.areas[bcn::overlay::Index(area)].items.empty();
            if (!hasOwnedItems && !hadOverlayPreview) continue;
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
        // Do not discard the recovery record if any required queue rejected
        // its task. Already-admitted callbacks may run, but retained selections
        // make a later retry safe and keep verification fail-closed.
        if (accepted && !deferSelectionCommit) {
            bcn::ActorRegistry::Get().ResetSelectionsToDefaults(actor);
            bcn::overlay::DiscardPreviewsForReset(actor);
        }
        // Queue acceptance is only an admission result; Verify still checks
        // each backend's live state before cleanup can become ready.
        return { .actors = 1U, .accepted = accepted };
    }
}

namespace bcn::actor_settings_reset
{
    bool CanRunBodyMorphOnlyRemoval()
    {
        if (!frame_tasks::Active() || !SKSE::GetTaskInterface() || !racemenu::IsReady() ||
            runtime::ResolveGameBranch(REL::Module::get().version()) != runtime::GameBranch::unsupported) {
            return false;
        }
        // On an unsupported game branch, do not attempt to guess layouts for
        // skin, overlay, tint, face or addon restoration. The narrow fallback is
        // admitted only when those systems have no saved or live BCNG state.
        if (!face_skin::SnapshotBaselines().empty() || face_skin::HasUnverifiedRebuildWork() ||
            native_addon::HasAnyBaseline() ||
            native_addon::HasAnySelection() || !native_skin::PrivateTexturesRestored()) return false;
        const auto tint = player_tint::SnapshotPersistedState();
        if (tint.pack || !tint.layers.empty() || !tint.backups.empty()) return false;

        if (auto* player = RE::PlayerCharacter::GetSingleton();
            player && overlay::HasActivePreview(player)) return false;
        for (const auto& state : ActorRegistry::Get().SnapshotAll()) {
            const auto& skin = state.skin;
            if (skin.selection.manual || skin.selection.useDefault || !skin.selection.selectedId.empty() ||
                skin.application.applied || skin.application.appliedDefault ||
                !skin.application.appliedId.empty() || skin.application.signature != 0U) return false;
            if (state.futanari.manual || state.futanari.useDefault ||
                !state.futanari.selectedSkinId.empty()) return false;
            if (std::ranges::any_of(state.overlay.areas, [](const auto& area) {
                    return area.manual || area.useDefault || !area.items.empty();
                })) return false;

            auto* actor = RE::TESForm::LookupByID<RE::Actor>(state.actorFormID);
            if (!actor || overlay::HasActivePreview(actor) || native_skin::HasTrackedSelection(actor) ||
                native_addon::HasSelection(state.actorFormID, native_addon::Channel::maleGenitals) ||
                native_addon::HasSelection(state.actorFormID, native_addon::Channel::futanari)) return false;
        }
        return true;
    }

    Result QueueActor(RE::Actor* actor)
    {
        return QueueActorReset(actor, true);
    }

    bool QueueSavedSelections()
    {
        bool accepted = true;
        const auto states = ActorRegistry::Get().SnapshotAll();
        auto* player = RE::PlayerCharacter::GetSingleton();
        for (const auto& state : states) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(state.actorFormID);
            // Unloaded/deleted references are restored by the ordinary actor-load
            // path from the now-restored co-save selection.
            if (!actor || !actor->Is3DLoaded()) continue;

            if (state.body.selection.useDefault) {
                accepted = racemenu::QueueClearBodyChangeMorphs(actor, true) && accepted;
            } else if (!state.body.selection.selectedId.empty()) {
                accepted = racemenu::QueueApply(actor, state.body.selection.selectedId,
                    racemenu::ApplyMode::commit) == racemenu::ApplyResult::queued && accepted;
            }

            if (state.skin.selection.useDefault) {
                accepted = skin_application::QueueClear(actor) ==
                    skin_application::ApplyResult::queued && accepted;
            } else if (!state.skin.selection.selectedId.empty()) {
                accepted = skin_application::QueueApply(actor, state.skin.selection.selectedId,
                    skin_transaction::Mode::commit, state.skin.selection.manual ?
                        skin_transaction::Selection::direct : skin_transaction::Selection::automatic) ==
                    skin_application::ApplyResult::queued && accepted;
            }

            if (actor->GetActorBase() && actor->GetActorBase()->GetSex() == RE::SEX::kFemale) {
                if (state.futanari.useDefault) {
                    accepted = skin_application::QueueClearFutanari(actor,
                        skin_application::FutanariSelectionMode::restore) ==
                        skin_application::ApplyResult::queued && accepted;
                } else if (!state.futanari.selectedSkinId.empty()) {
                    accepted = skin_application::QueueApplyFutanari(actor, state.futanari.selectedSkinId,
                        skin_application::FutanariSelectionMode::restore) ==
                        skin_application::ApplyResult::queued && accepted;
                }
            }

            overlay::QueueReapplySaved(actor);
            skin_application::QueueReapplyCurrentMaleGenitals(actor, true);
            skin_application::QueueReapplyCurrentFutanari(actor, true);
        }

        if (player && player->Is3DLoaded()) {
            const auto tint = player_tint::SnapshotPersistedState();
            if (tint.pack || !tint.layers.empty() || !tint.backups.empty()) {
                const auto result = player_tint::QueueReapplyCurrent();
                if (result != player_tint::ApplyResult::queued &&
                    result != player_tint::ApplyResult::unavailable) accepted = false;
            }
        }
        return accepted;
    }

    Result QueueAll(const bool ownedMorphsOnly)
    {
        if (!frame_tasks::Active() || !SKSE::GetTaskInterface()) return {};
        if (runtime::ResolveGameBranch(REL::Module::get().version()) ==
            runtime::GameBranch::unsupported) {
            if (!CanRunBodyMorphOnlyRemoval()) return {};
            std::unordered_set<RE::FormID> bodyActors;
            const auto savedBodyStates = ActorRegistry::Get().SnapshotAll();
            for (const auto& state : savedBodyStates) {
                if (state.actorFormID != 0U) bodyActors.insert(state.actorFormID);
            }
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                bodyActors.insert(player->GetFormID());
            }
            Result bodyResult{ .accepted = true };
            for (const auto actorId : bodyActors) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorId);
                if (!actor) {
                    bodyResult.accepted = false;
                    continue;
                }
                const auto queued = racemenu::QueueClearBodyChangeMorphs(actor, ownedMorphsOnly);
                ++bodyResult.actors;
                bodyResult.accepted = queued && bodyResult.accepted;
            }
            const auto allMorphsQueued = racemenu::QueueClearAllBodyChangeMorphs(
                { bodyActors.begin(), bodyActors.end() }, ownedMorphsOnly);
            bodyResult.accepted = allMorphsQueued && bodyResult.accepted;
            return bodyResult;
        }
        std::unordered_set<RE::FormID> actorIds;
        const auto saved = ActorRegistry::Get().SnapshotAll();
        actorIds.reserve(saved.size() + 1U);
        for (const auto& state : saved) {
            if (state.actorFormID != 0U) actorIds.insert(state.actorFormID);
        }
        // Face and native addon ownership have independent saved/runtime
        // records, including legacy or partially migrated actor records. A
        // failed native rebuild may be the only remaining FaceGen recovery
        // state, with no skin baseline or ActorRegistry entry.
        for (const auto& face : face_skin::SnapshotBaselines()) actorIds.insert(face.actor);
        std::unordered_set<RE::FormID> unverifiedFaceRebuildActors;
        for (const auto actor : face_skin::ActorsWithUnverifiedRebuildWork()) {
            actorIds.insert(actor);
            unverifiedFaceRebuildActors.insert(actor);
        }
        for (const auto actor : native_skin::ActorsWithState()) actorIds.insert(actor);
        for (const auto actor : native_addon::ActorsWithState()) actorIds.insert(actor);
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            actorIds.insert(player->GetFormID());
        }

        Result result{ .accepted = true };
        std::vector<RE::Actor*> actorsToCommit;
        actorsToCommit.reserve(actorIds.size());
        for (const auto actorId : actorIds) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorId);
            if (!actor) {
                result.accepted = false;
                continue;
            }
            const auto queued = QueueActorReset(actor, true, ownedMorphsOnly, true, true,
                unverifiedFaceRebuildActors.contains(actorId));
            if (queued.accepted) actorsToCommit.push_back(actor);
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
        if (result.accepted) {
            // Batch commit: every actor task and the global RaceMenu morph
            // sweep must be admitted before any registry selection is reset.
            for (auto* actor : actorsToCommit) {
                bcn::ActorRegistry::Get().ResetSelectionsToDefaults(actor);
                bcn::overlay::DiscardPreviewsForReset(actor);
            }
        }
        return result;
    }
}
