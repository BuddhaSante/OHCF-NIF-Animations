// Drive the player's mounted crossbow animations. Stock OHCF handles
// projectile launch and ammo consumption independently of visual playback.
#include "Observer.h"
#include "SelectedBolt.h"

#include <array>
#include <chrono>
#include <string_view>
#include <spdlog/sinks/basic_file_sink.h>

namespace
{
    using Clock = std::chrono::steady_clock;
    using Graph = RE::BSTSmartPointer<RE::WeaponAnimationGraphManagerHolder>;

    // Two copies of the same weapon share a FormID. Track the mounted
    // objects too, so a replacement model can receive its own charge.
    struct Target
    {
        RE::NiPointer<RE::NiAVObject> model;
        RE::NiPointer<RE::NiAVObject> bolt;
        Graph holder;
        RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;

        bool operator==(const Target&) const = default;
        explicit operator bool() const { return model && holder && manager; }
    };

    // Each hand has a third-person [false] and a first-person [true] model.
    using Views = std::array<Target, 2>;

    struct Hand
    {
        RE::FormID weapon{};
        Views charged;
        std::array<SelectedBolt::Instance, 2> bolts;
        Clock::time_point deadline{ Clock::time_point::max() };
        bool previousHold{};
        bool active{};
    };

    // Tick clears mounted references during normal world and equipment changes.
    // Let process teardown reclaim the storage after the engine is gone.
    std::array<Hand, 2>& hands = *new std::array<Hand, 2>{};

    bool OnHand(const RE::NiAVObject* object, const RE::NiAVObject* root, bool left)
    {
        // Walk back to this view's root. Reject ambiguous ancestry so an
        // identical crossbow in the other hand cannot receive this event.
        bool foundLeft = false;
        bool foundRight = false;
        for (std::size_t depth = 0; object && object != root && depth < 64; ++depth, object = object->parent) {
            const std::string_view name{ object->name.c_str() };
            foundLeft |= name == "AnimObjectL" || name == "SHIELD" || name == "Shield" || name == "NPC L Hand [LHnd]";
            foundRight |= name == "AnimObjectR" || name == "WEAPON" || name == "Weapon" || name == "NPC R Hand [RHnd]";
        }
        return object == root && (left ? foundLeft && !foundRight : foundRight && !foundLeft);
    }

    Target Resolve(RE::PlayerCharacter& player, const RE::TESForm* weapon, bool left, bool first)
    {
        const auto root = player.Get3D(first);
        const auto& biped = player.GetBiped(first);
        if (!root || !biped || !weapon) return {};

        Target selected;
        for (const auto& part : biped->objects) {
            if (part.item != weapon || !part.partClone || !part.weaponManager) continue;
            const auto model = part.partClone.get();
            // The mounted Weapon wrapper need not retain the NIF root's extra data.
            if (!OnHand(model, root, left)) continue;
            const auto bolt = model->GetObjectByName("OHCF_AuthoredBolt");
            if (!bolt) continue;
            Target target{ part.partClone, RE::NiPointer<RE::NiAVObject>{ bolt }, part.weaponManager, {} };
            if (!target.holder->GetAnimationGraphManager(target.manager) || !target.manager) continue;
            if (selected && selected != target) return {};
            selected = std::move(target);
        }
        return selected;
    }

    bool Dispatch(const Target& target, const char* event, bool left, bool first)
    {
        const bool sent = target.holder->NotifyAnimationGraph(event);
        SKSE::log::debug("{} {} {} model {} accepted {}", event, left ? "left" : "right",
            first ? "FP" : "TP", static_cast<const void*>(target.model.get()), sent);
        return sent;
    }

    void Finish(Hand& hand, const Views& mounted, const char* event, bool left)
    {
        // Only finish a charge on the exact model and graph that accepted it.
        // A weapon swap can replace either one while a fire event is pending.
        for (const bool first : { false, true }) {
            if (mounted[first] && hand.charged[first] == mounted[first]) {
                Dispatch(mounted[first], event, left, first);
            }
        }
        hand.charged = {};
        hand.active = false;
    }

    bool Interrupted(RE::PlayerCharacter& player)
    {
        const auto state = player.AsActorState();
        bool jumping = false;
        player.GetGraphVariableBool("bInJumpState", jumping);
        const auto ui = RE::UI::GetSingleton();
        return player.IsDead() || !state->IsWeaponDrawn() || state->IsSprinting() ||
            state->IsSwimming() || player.IsInKillMove() || jumping || (ui && ui->GameIsPaused()) ||
            player.AsActorValueOwner()->GetActorValue(RE::ActorValue::kParalysis) != 0.0F;
    }

    void Tick(RE::PlayerCharacter* player, const Observer::Signals& signals)
    {
        if (!player) {
            for (auto& hand : hands) {
                for (auto& bolt : hand.bolts) SelectedBolt::Clear(bolt);
            }
            hands = {};
            return;
        }
        const bool blocked = signals.invalidated || Interrupted(*player);
        // Both hands display the player's current ammo. Refresh while held
        // so firing the last bolt can change the art on the other rail.
        const auto ammo = !blocked && (signals.held[0] || signals.held[1]) ? player->GetCurrentAmmo() : nullptr;
        const auto now = Clock::now();
        std::array<const RE::TESForm*, 2> equipped{};
        std::array<Views, 2> mounted;
        for (const bool left : { false, true }) {
            equipped[left] = player->GetEquippedObject(left);
        }
        if (hands[0].active || hands[1].active || signals.held[0] || signals.held[1]) {
            for (const bool left : { false, true }) {
                mounted[left][false] = Resolve(*player, equipped[left], left, false);
                if (player->Get3D(true) != player->Get3D(false)) {
                    mounted[left][true] = Resolve(*player, equipped[left], left, true);
                }
            }
            // A manager shared across hands cannot animate them independently.
            // Skip both targets in that case. Within one hand, send only once
            // if both camera views lead to the same manager.
            for (auto& rightTarget : mounted[false]) {
                for (auto& leftTarget : mounted[true]) {
                    if (leftTarget && rightTarget && leftTarget.manager == rightTarget.manager) {
                        leftTarget = {};
                        rightTarget = {};
                    }
                }
            }
            for (auto& views : mounted) {
                if (views[0] && views[1] && views[0].manager == views[1].manager) views[1] = {};
            }
        }

        for (const bool left : { false, true }) {
            auto& hand = hands[left];
            const bool held = signals.held[left];
            const auto id = equipped[left] ? equipped[left]->GetFormID() : 0;
            if (blocked || hand.weapon != id) {
                Finish(hand, mounted[left], "OHCF_Reset", left);
                for (auto& bolt : hand.bolts) SelectedBolt::Clear(bolt);
                // Require a fresh hold after an interruption. A flag that stayed
                // high through a swap belongs to the previous charge.
                hand = Hand{ .weapon = id, .previousHold = held };
                continue;
            }

            if (held && !hand.previousHold) {
                hand.active = true;
                hand.deadline = Clock::time_point::max();
            } else if (!held && hand.previousHold) {
                // OHCF can clear the hold before Skyrim sends the fire event.
                // Keep the rail loaded while waiting. If the event never
                // arrives, reset after one second without playing a shot.
                hand.deadline = now + std::chrono::seconds(1);
            }
            hand.previousHold = held;
            if (!hand.active) continue;

            if (signals.fired[left]) {
                Finish(hand, mounted[left], "OHCF_Discharge", left);
            } else if (now >= hand.deadline) {
                Finish(hand, mounted[left], "OHCF_Reset", left);
            } else if (held) {
                for (const bool first : { false, true }) {
                    const auto& target = mounted[left][first];
                    // Both bolt visuals inherit the authored group's charge and discharge.
                    SelectedBolt::Refresh(hand.bolts[first], target.bolt.get(), ammo);
                    // A view can appear mid-charge. Remember only accepted
                    // dispatches so a failed attempt can retry on the next tick.
                    if (hand.charged[first] != target) {
                        hand.charged[first] = target && Dispatch(target, "OHCF_Charge", left, first) ? target : Target{};
                    }
                }
            }
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
    auto directory = SKSE::log::log_directory();
    if (directory) {
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>((*directory / "OHCFNIFAnimations.log").string(), true);
        spdlog::set_default_logger(std::make_shared<spdlog::logger>("OHCFNIFAnimations", std::move(sink)));
    }
    SKSE::Init(skse);
#ifdef OHCF_TRACE_DISPATCH
    spdlog::set_level(spdlog::level::debug);
    spdlog::flush_on(spdlog::level::debug);
#endif
    return Observer::Install(Tick);
}
