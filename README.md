# OHCF NIF Animations

`OHCFNIFAnimations.dll` is a player-only SKSE plugin for the
[One-Handed Crossbow Framework (OHCF)](https://github.com/ItzIvy05/One-Handed-Crossbow-Framework).
It tells each equipped crossbow when to draw the string, show the equipped
bolt, play the firing animation and return to rest. The weapon model (NIF)
contains the motion. Its behavior graph (HKX) selects which animation to play.

**Keep the original `CrossbowFramework.dll` installed.** OHCF selects and spends
ammunition, launches projectiles and handles shot sounds. The companion reads
the player's state and updates the visible weapons. It leaves OHCF's source,
INI settings and firing logic alone.

## Follow one shot

Equip two identical Steel hand crossbows and select Silver Bolts from Rare
Curios. Hold both triggers, then release only the right one.

1. **Charge.** [Observer.cpp](Observer.cpp) reads two globals from
   `OneHand_Crossbow_Framework.esp`, right `0xFEE` and left `0xFED`.
   [Plugin.cpp](Plugin.cpp) detects each new hold. Both weapons share a form
   ID, so it checks which hand each model is attached to in first and third
   person. Each hand can have two models loaded at once.
2. **Load.** `Tick` reads the player's current ammo. [SelectedBolt.cpp](SelectedBolt.cpp)
   attaches a separate Silver Bolt to each model's socket. If the mesh is
   unavailable, the Steel Bolt built into that crossbow stays in place.
   `OHCF_Charge` plays the draw and brings the bolt into view.
3. **Fire.** Skyrim's `MRh_SpellFire_Event` triggers `OHCF_Discharge` on the
   right-hand models that accepted the charge and are still mounted. The
   left stays loaded. If OHCF selects another ammo type after spending the
   last Silver Bolt, the held left rail updates on the next sample.
4. **Recover.** If the hold ends before the fire event arrives, the companion
   starts a one-second timer. A missing event leads to `OHCF_Reset`. A fire
   event can also arrive while the hold is still active. It takes priority
   if the timeout and fire event fall on the same tick.

The left-hand fire event is `MLh_SpellFire_Event`. A discharge tells us the
player's animation reached its firing cue. Check projectile impact and ammo
count separately when diagnosing a shot.

## How the parts fit together

| Event sent to the weapon | NIF sequence | What you should see |
| --- | --- | --- |
| `OHCF_Charge` | `mIntro` | The mechanism draws the string and seats the visible bolt. |
| `OHCF_Discharge` | `mCast` | The bolt disappears on the first frame and the string releases. |
| `OHCF_Reset` | `mIdle` | The weapon returns to rest with an empty rail. |

To inspect the motion, play those sequences in NifSkope. To trace a charge
through the code, start at `GameTick` in [Observer.cpp](Observer.cpp).
It passes a [snapshot of both hands](Observer.h) to `Tick` in [Plugin.cpp](Plugin.cpp).
`Resolve` finds the model, `SelectedBolt::Refresh` updates the bolt and
`Dispatch` sends the event to the model's graph.

- **Event timing.** The worker requests an SKSE task about every 16 ms, with
  at most one pending. The game thread samples the hold flags and consumes
  the events collected since the last tick. Weapon changes, sheathing and
  interruptions such as pausing reset the visuals. A new hold starts a new charge.
- **Hand and camera ownership.** `Resolve` looks for `OHCF_AuthoredBolt` on
  the mounted weapon. A graph manager shared between hands is ambiguous,
  so neither hand gets that target. If both views of one hand share a
  manager, it receives the event once.
- **Bolt placement.** The animated `OHCF_AuthoredBolt` group contains the
  embedded `OHCF_BoltGeometry` and an empty `OHCF_BoltSocket`. The socket
  starts at the nock, where the bolt meets the string. Local +Y points down
  the rail. The group hides both bolt options on discharge. Each
  [bolt instance](SelectedBolt.h) keeps its copy attached for reuse until
  `Clear` removes it and restores the original bolt's visibility.

### Which bolts have matching art?

Seven fitted meshes cover thirteen ammo variants. Steel and Dwarven each
share their mesh with their three explosive variants. Rare Curios adds
Silver, Orcish, Iron, Bonemold and Corkbulb.

To support another bolt, check `FindSource` and the `models` table in
[SelectedBolt.cpp](SelectedBolt.cpp). Both the ammo and projectile model
paths must match. Provide a fitted NIF with one rigid `OHCF_BoltGeometry`
shape in socket coordinates. Unrecognized pairs, alternate ammo textures
and failed attachments leave the crossbow's own bolt visible during charge.

## Run in Skyrim

Use SKSE and a working OHCF installation with its normal requirements.
The tested setup used **OHCF 6.0.3 and Skyrim SE 1.7.104 on Windows x64**.
[CMakeLists.txt](CMakeLists.txt) also declares 1.6.1170, which remains
untested here. VR is disabled.

This folder builds the DLL only. Install the matching animation assets
separately and let their NIFs win conflicts with the original weapon meshes.

| Package | Contents and dependencies |
| --- | --- |
| **OHCF - NIF Animations** | Steel and Dwarven in both views, the companion DLL, four HKX files and seven fitted bolt meshes. Rare Curios is optional for the base. |
| **OHCF - CC Crossbows NIF Animations** | Twenty weapon NIFs covering ten additional crossbows in both views. Requires the base animation package, OHCF CC Crossbows and Rare Curios. Uses the same DLL and graph. |

Check these paths relative to the game's `Data` directory.

| Path | Purpose |
| --- | --- |
| `SKSE\Plugins\OHCFNIFAnimations.dll` | Companion plugin |
| `Meshes\Magic\OHCF\Mechanics\` | Project, character, behavior and skeleton HKX files |
| `Meshes\Weapons\Demon Hunter Crossbow\` | Animated weapon models |
| `Meshes\OHCF\Animations\Bolts\` | Fitted bolt models, including the `RareCurios` subfolder |

## Build the DLL

Open an **x64 Developer PowerShell for Visual Studio 2022** in the directory
containing [CMakeLists.txt](CMakeLists.txt). Use the C++ toolchain with C++23
support, CMake 3.21 or later, Ninja and Git. Set `VCPKG_ROOT` to a bootstrapped
vcpkg checkout. [vcpkg.json](vcpkg.json) pins the dependency baseline.

Use [ItzIvy's CommonLibSSE-NG fork at 73df32b](https://github.com/ItzIvy05/CommonLibSSE-NG/tree/73df32b0084a1a6dd7af4289ae5f28c5af465548).
Choose an empty path for the dependency checkout, or use an existing checkout
at that revision and skip the Git commands. The static runtime setting
builds CommonLib from source, so the first build can take a while.

```powershell
$commonLib = 'C:\dev\CommonLibSSE-NG'
git clone https://github.com/ItzIvy05/CommonLibSSE-NG.git "$commonLib"
git -C "$commonLib" checkout --detach 73df32b0084a1a6dd7af4289ae5f28c5af465548
git -C "$commonLib" submodule update --init --recursive

cmake -S . -B build -G Ninja `
    "-DCOMMONLIB_SSE_DIR=$commonLib" `
    "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
    -DVCPKG_TARGET_TRIPLET=x64-windows-static `
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded `
    -DCMAKE_BUILD_TYPE=Release `
    -DOHCF_TRACE_DISPATCH=OFF
cmake --build build --target OHCFNIFAnimations
```

With Skyrim closed, place `build\OHCFNIFAnimations.dll` in the base animation
package's `SKSE\Plugins` directory. Leave the framework DLL in its own mod.

## Check a build

Repeat the two-crossbow example in both views. Look down in first person
to see the rails. After the right shot, the left string should still be
drawn. Release the left and check that both rails are empty. Repeat with
Steel Bolts if Rare Curios is unavailable.

For diagnostics, change `OHCF_TRACE_DISPATCH` to `ON` in the configure command
and rebuild. Check `OHCFNIFAnimations.log` in the SKSE log directory for the
hand, view, event acceptance and bolt asset or fallback. An accepted event
still needs a visual check. Restore `OFF` for a normal build.

**Open report.** With two Steel crossbows equipped, the right rail once
stayed loaded. The player may have switched weapons or ammo mid-animation.
Follow-up tests did not reproduce it. If it recurs, record which hand was
held, the order of weapon and ammo changes, the view, the remaining ammo
count and whether a projectile reached the target.

## License

The companion source uses the GNU General Public License v3.0. The game
assets, framework and animation packs are separate from this source project.
