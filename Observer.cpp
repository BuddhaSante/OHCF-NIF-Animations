// Observe the player's OHCF hold flags and Skyrim animation events.
// Pass one snapshot to the visual update on the game thread.
#include "Observer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

namespace Observer
{
    namespace
    {
        using Graph = RE::BShkbAnimationGraph;
        using Event = RE::BSAnimationGraphEvent;
        using Notify = RE::BSEventNotifyControl;
        using Graphs = std::array<RE::BSTSmartPointer<Graph>, 4>;

        constexpr auto framework = "OneHand_Crossbow_Framework.esp";
        constexpr unsigned rightFire = 1;
        constexpr unsigned leftFire = 2;
        constexpr unsigned invalidated = 4;

        std::array<RE::TESGlobal*, 2> holdDown{};
        // Release these on world transitions while Skyrim's graph manager is
        // alive. DLL detach runs after engine shutdown and cannot release them.
        Graphs& graphs = *new Graphs{};
        Tick runTick{};
        std::atomic<RE::TESObjectREFR*> playerRef{ nullptr };
        // Multiple player graphs can report the same event. Keep one bit per
        // hand until GameTick consumes it, even if both hands fire together.
        std::atomic<unsigned> signals{ 0 };
        std::atomic_bool worldReady{ false };
        std::atomic_bool taskQueued{ false };

        struct AnimationSink final : RE::BSTEventSink<Event>
        {
            Notify ProcessEvent(const Event* event, RE::BSTEventSource<Event>*) override
            {
                if (event && event->holder && event->holder == playerRef.load()) {
                    if (event->tag == "MRh_SpellFire_Event") signals.fetch_or(rightFire);
                    if (event->tag == "MLh_SpellFire_Event") signals.fetch_or(leftFire);
                    if (event->tag == "weaponSheathe") signals.fetch_or(invalidated);
                }
                return Notify::kContinue;
            }
        } animationSink;

        struct EquipSink final : RE::BSTEventSink<RE::TESEquipEvent>
        {
            Notify ProcessEvent(const RE::TESEquipEvent* event,
                                RE::BSTEventSource<RE::TESEquipEvent>*) override
            {
                if (event && event->actor && event->actor.get() == playerRef.load()) {
                    const auto form = RE::TESForm::LookupByID(event->baseObject);
                    if (form && form->Is(RE::FormType::Weapon)) signals.fetch_or(invalidated);
                }
                return Notify::kContinue;
            }
        } equipSink;

        void BindGraphs(Graphs next)
        {
            // Skyrim can replace the player's graphs. Unsubscribe from the old
            // set before dropping its references or listening to the new set.
            if (next == graphs) return;
            for (const auto& graph : graphs) {
                if (graph) graph->RemoveEventSink<Event>(&animationSink);
            }
            graphs = std::move(next);
            for (const auto& graph : graphs) {
                if (graph) graph->AddEventSink<Event>(&animationSink);
            }
        }

        bool SampleGraphs(RE::PlayerCharacter& player)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!player.GetAnimationGraphManager(manager) || !manager) return false;
            Graphs next;
            std::size_t count = 0;
            for (const auto& graph : manager->graphs) {
                if (!graph || std::find(next.begin(), next.end(), graph) != next.end()) continue;
                if (count == next.size()) return false;
                next[count++] = graph;
            }
            BindGraphs(std::move(next));
            return count != 0;
        }

        void GameTick()
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Get3D(false)) {
                BindGraphs({});
                playerRef.store(nullptr);
                signals.store(0);
                runTick(nullptr, {});
                return;
            }

            const bool changedPlayer = playerRef.exchange(player) != player;
            const bool listening = SampleGraphs(*player);
            if (!listening) BindGraphs({});
            const unsigned events = signals.exchange(0);
            // Discard fire events from a previous player or loadout. A weapon
            // change and a fire event can arrive in the same sampling interval.
            const bool reset = changedPlayer || !listening || (events & invalidated);
            runTick(player, Signals{
                { holdDown[false]->value == 1.0F, holdDown[true]->value == 1.0F },
                { !reset && (events & rightFire), !reset && (events & leftFire) },
                reset
            });
        }

        void StartPump()
        {
            const auto tasks = SKSE::GetTaskInterface();
            // SKSE keeps the plugin loaded for the lifetime of this worker.
            // Queue only one game-thread tick at a time so a slow frame
            // can delay a sample beyond 16 ms without creating a backlog.
            std::thread([tasks] {
                using namespace std::chrono_literals;
                for (;;) {
                    std::this_thread::sleep_for(16ms);
                    if (!worldReady.load() || taskQueued.exchange(true)) continue;
                    tasks->AddTask([] {
                        if (worldReady.load()) GameTick();
                        taskQueued.store(false);
                    });
                }
            }).detach();
        }

        void OnMessage(SKSE::MessagingInterface::Message* message)
        {
            using Messages = SKSE::MessagingInterface;
            switch (message->type) {
            case Messages::kDataLoaded:
                if (auto data = RE::TESDataHandler::GetSingleton()) {
                    // Plugin-local IDs from OHCF's Forms.cpp. StartLaunch sets
                    // the hand's global and EndLaunch clears it on release.
                    holdDown[false] = data->LookupForm<RE::TESGlobal>(0xFEE, framework);
                    holdDown[true] = data->LookupForm<RE::TESGlobal>(0xFED, framework);
                }
                if (const auto source = RE::ScriptEventSourceHolder::GetSingleton();
                    source && holdDown[false] && holdDown[true]) {
                    source->AddEventSink<RE::TESEquipEvent>(&equipSink);
                    StartPump();
                } else {
                    holdDown = {};
                    SKSE::log::warn("Stock OHCF hold-down globals unavailable");
                }
                return;
            case Messages::kPreLoadGame:
            case Messages::kPostLoadGame:
            case Messages::kNewGame:
                // A queued task can outlive this world. Stop sampling while
                // both the observer and the visual update release their state.
                worldReady.store(false);
                playerRef.store(nullptr);
                BindGraphs({});
                signals.store(0);
                runTick(nullptr, {});
                worldReady.store(message->type != Messages::kPreLoadGame && holdDown[false] && holdDown[true]);
                return;
            default:
                return;
            }
        }
    }

    bool Install(Tick tick)
    {
        runTick = tick;
        const auto messaging = SKSE::GetMessagingInterface();
        return messaging && SKSE::GetTaskInterface() && messaging->RegisterListener(OnMessage);
    }
}
