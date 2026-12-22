// Fit a cosmetic copy of the equipped bolt to each loaded rail.
// The crossbow's own bolt remains available if the replacement cannot load.
#include "SelectedBolt.h"

#include <algorithm>

namespace SelectedBolt
{
    namespace
    {
        struct BoltModel
        {
            std::string_view ammo, projectile;
            const char* source;
        };

        // Each entry pairs the ammo and projectile paths with a fitted mesh.
        // Explosive Steel and Dwarven variants reuse their base model pairs.
        constexpr BoltModel models[] = {
            { R"(DLC01\Weapons\Crossbow\SteelBolt.nif)",
              R"(DLC01\Weapons\Crossbow\BoltProjectile.nif)",
              R"(OHCF\Animations\Bolts\Steel.nif)" },
            { R"(DLC01\Weapons\Dwarven Crossbow\DwarvenBolt.nif)",
              R"(DLC01\Weapons\Dwarven Crossbow\DwarvenBoltProjectile.nif)",
              R"(OHCF\Animations\Bolts\Dwarven.nif)" },
            { R"(CreationClub\BGSSSE037\Weapons\Silver\SilverBolt01.nif)",
              R"(CreationClub\BGSSSE037\Weapons\Silver\SilverBolt01Projectile.nif)",
              R"(OHCF\Animations\Bolts\RareCurios\Silver.nif)" },
            { R"(CreationClub\BGSSSE037\Weapons\Orcish\OrcishBolt01.nif)",
              R"(CreationClub\BGSSSE037\Weapons\Orcish\OrcishBolt01Projectile.nif)",
              R"(OHCF\Animations\Bolts\RareCurios\Orcish.nif)" },
            { R"(CreationClub\BGSSSE037\Weapons\Iron\IronBolt01.nif)",
              R"(CreationClub\BGSSSE037\Weapons\Iron\IronBolt01Projectile.nif)",
              R"(OHCF\Animations\Bolts\RareCurios\Iron.nif)" },
            { R"(CreationClub\BGSSSE037\Weapons\Bonemold\BonemoldBolt01.nif)",
              R"(CreationClub\BGSSSE037\Weapons\Bonemold\BonemoldBolt01Projectile.nif)",
              R"(OHCF\Animations\Bolts\RareCurios\Bonemold.nif)" },
            { R"(CreationClub\BGSSSE037\Weapons\Corkbulb\CorkbulbBolt01.nif)",
              R"(CreationClub\BGSSSE037\Weapons\Corkbulb\CorkbulbBolt01Projectile.nif)",
              R"(OHCF\Animations\Bolts\RareCurios\Corkbulb.nif)" },
        };

        bool SamePath(std::string_view a, std::string_view b)
        {
            const auto fold = [](char c) {
                if (c == '/') return '\\';
                return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            };
            return std::ranges::equal(a, b, {}, fold, fold);
        }

        const char* FindSource(const RE::TESAmmo* ammo)
        {
            // The fitted meshes carry their original textures. Keep the
            // fallback for texture swaps and unfamiliar model combinations.
            if (!ammo || ammo->numAlternateTextures) return nullptr;
            const auto& data = ammo->GetRuntimeData().data;
            if (data.flags.any(RE::AMMO_DATA::Flag::kNonBolt)) return nullptr;
            const auto ammoPath = ammo->GetModel();
            const auto projectilePath = data.projectile ? data.projectile->GetModel() : nullptr;
            if (!ammoPath || !projectilePath) return nullptr;
            for (const auto& model : models) {
                if (SamePath(ammoPath, model.ammo) && SamePath(projectilePath, model.projectile)) return model.source;
            }
            return nullptr;
        }

        RE::BSGeometry* RigidShape(RE::NiAVObject* object)
        {
            // The weapon graph supplies all motion. Accept only a single
            // rigid shape that can move with the socket without a skeleton.
            if (!object || object->controllers || object->collisionObject ||
                !object->AsTriShape() || object->AsDynamicTriShape()) return nullptr;
            const auto shape = object->AsGeometry();
            return shape && !shape->GetGeometryRuntimeData().skinInstance ? shape : nullptr;
        }

        bool Attach(Instance& instance, const char* path)
        {
            const auto group = instance.group->AsNode();
            if (!group) return false;
            const auto namedSocket = group->GetObjectByName("OHCF_BoltSocket");
            const auto socket = namedSocket ? namedSocket->AsNode() : nullptr;
            const auto fallback = group->GetObjectByName("OHCF_BoltGeometry");
            if (!socket || socket->parent != group || socket->controllers || socket->collisionObject ||
                socket->GetAppCulled() || socket->children.size() != 0 || !fallback || fallback->parent != group) {
                return false;
            }

            RE::NiPointer<RE::NiNode> source;
            const RE::BSModelDB::DBTraits::ArgsType args{};
            if (RE::BSModelDB::Demand(path, source, args) != RE::BSResource::ErrorCode::kNone ||
                !source || source->controllers || source->collisionObject || source->children.size() != 1) {
                return false;
            }
            const auto shape = RigidShape(source->GetObjectByName("OHCF_BoltGeometry"));
            if (!shape || shape->parent != source.get()) return false;

            // The model database can return shared art. Each hand and view
            // needs its own child to attach, hide and detach independently.
            const RE::NiPointer<RE::NiObject> privateObject{ shape->Clone() };
            const auto clone = privateObject ? RigidShape(privateObject->AsGeometry()) : nullptr;
            if (!clone || clone == shape || clone->parent) return false;

            // The verified bolt assets already use the nock socket's local frame.
            clone->local = RE::NiTransform{};
            clone->SetAppCulled(false);
            socket->AttachChild(clone, true);
            if (clone->parent != socket) return false;
            RE::NiUpdateData update{};
            socket->UpdateWorldData(&update);
            clone->UpdateWorldData(&update);
            clone->UpdateWorldBound();

            // Hide the original only after the new bolt is in place. Remember
            // its visibility so Clear can restore exactly what we found.
            instance.socket.reset(socket);
            instance.clone.reset(clone);
            instance.fallback.reset(fallback);
            instance.fallbackWasCulled = fallback->GetAppCulled();
            fallback->SetAppCulled(true);
            return true;
        }
    }

    void Clear(Instance& instance)
    {
        if (instance.clone && instance.clone->parent == instance.socket.get()) {
            instance.clone->SetAppCulled(true);
            instance.socket->DetachChild(instance.clone.get());
        }
        if (instance.fallback && instance.fallback->parent == instance.group.get()) {
            instance.fallback->SetAppCulled(instance.fallbackWasCulled);
        }
        instance = {};
    }

    void Refresh(Instance& instance, RE::NiAVObject* group, const RE::TESAmmo* ammo)
    {
        const auto id = ammo ? ammo->GetFormID() : 0;
        // Cache fallback decisions too. A missing asset should cost one load
        // attempt per group and ammo binding, even during a long hold.
        if (instance.group.get() == group && instance.ammo == id) return;
        Clear(instance);
        if (!group) return;
        instance.group.reset(group);
        instance.ammo = id;
        const auto path = FindSource(ammo);
        const bool attached = path && Attach(instance, path);
        SKSE::log::debug("Rail {:p} equipped ammo {:08X} model {}",
            static_cast<const void*>(group), id, attached ? path : "family fallback");
    }
}
