// Game-thread input to the player weapon visuals.
#pragma once

#include <array>

namespace RE { class PlayerCharacter; }

namespace Observer
{
    struct Signals
    {
        // OHCF uses false for right and true for left. Each held flag reflects
        // the current global. Each fired flag covers events since the last tick.
        std::array<bool, 2> held{};
        std::array<bool, 2> fired{};
        // A weapon change or loss of the player graphs resets both hands.
        bool invalidated{};
    };

    // A null player tells the receiver to drop all references to the old models.
    using Tick = void (*)(RE::PlayerCharacter*, const Signals&);

    bool Install(Tick tick);
}
