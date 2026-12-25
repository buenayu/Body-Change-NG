#pragma once

#include <cstddef>

namespace RE
{
    class Actor;
}

namespace bcn::actor_settings_reset
{
    struct Result final
    {
        std::size_t actors{};
        bool accepted{};
    };

    [[nodiscard]] bool CanRunBodyMorphOnlyRemoval();
    [[nodiscard]] Result QueueActor(RE::Actor* a_actor);
    [[nodiscard]] Result QueueAll(bool a_ownedMorphsOnly = false);
    // Reapplies the saved actor selections after an interrupted removal is resumed.
    [[nodiscard]] bool QueueSavedSelections();
}
