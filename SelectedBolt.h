// Manage the visible bolt inside one crossbow's animated group.
#pragma once

namespace SelectedBolt
{
    // Keep one instance per hand and perspective. The group hides both
    // bolt options on discharge, so a shot can leave the clone attached.
    struct Instance
    {
        RE::NiPointer<RE::NiAVObject> group, clone, fallback;
        RE::NiPointer<RE::NiNode> socket;
        RE::FormID ammo{};
        bool fallbackWasCulled{};
    };

    // Refresh replaces the binding when the mounted group or ammo changes.
    // Clear detaches our copy and restores the original bolt's visibility.
    void Refresh(Instance& instance, RE::NiAVObject* group, const RE::TESAmmo* ammo);
    void Clear(Instance& instance);
}
