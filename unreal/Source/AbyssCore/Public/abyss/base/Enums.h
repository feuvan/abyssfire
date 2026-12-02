// Game-wide enums that appear in data tables, saves, commands and events, with their exact JSON/save spellings.
//
// EnumName(e) returns the data/save string; ParseEnum(s, out) parses it (false for unknown strings). EnumCount<E>()
// is the number of values. String tables are the single source of truth for the spellings (they are the web ids).
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "abyss/base/Platform.h"

namespace abyss {

enum class ClassId : uint8_t { Warrior, Mage, Rogue };
enum class Difficulty : uint8_t { Normal, Nightmare, Hell };
enum class DamageType : uint8_t { Physical, Fire, Ice, Lightning, Poison, Arcane };
// Quality order (loot floors): normal < magic < rare < legendary < set (loot spec 2.1).
enum class ItemQuality : uint8_t { Normal, Magic, Rare, Legendary, Set };
enum class ItemType : uint8_t { Weapon, Armor, Accessory, Consumable, Gem, Material, Scroll };
// The 10 equipment slots, in the web's declaration order (loot spec 2.1).
enum class EquipSlot : uint8_t { Helmet, Armor, Gloves, Boots, Weapon, Offhand, Necklace, Ring1, Ring2, Belt };
enum class WeaponType : uint8_t { Sword, Axe, Mace, Dagger, Bow, Staff, Wand, Shield };
// Ashnumb (dark remake K6, monsters.md 4: breach-blood contact) is appended: the web's six keep their values and mask
// bits.
enum class StatusType : uint8_t { Burn, Freeze, Poison, Bleed, Slow, Stun, Ashnumb };
// Hit feedback weight (combat-feel.md 11.0).
enum class HitWeight : uint8_t { Tick, Light, Normal, Heavy, Crit, Kill };
// Animation rig presets (anim_timing.json "presets"; monster animCategory + the 3 hero rigs).
enum class AnimRig : uint8_t { Humanoid, Slime, Beast, Large, Flying, Serpentine, Demonic, Warrior, Mage, Rogue };
// Plains..Abyss are the web's themes (map generator configs, moods, terrain styles, camp kits). March, MarchDawn and
// BreachRim are the dark remake's mood / presentation themes (Docs/dark-remake/chapter1.md 15: zone_moods.json moods,
// map presentationTheme and mood regions); no map generator config uses them (the generator theme of the Chapter 1 zone
// stays Plains, so the golden maps do not move). Pit and PitCleansed (K7, DECISIONS DR17: the Pit of the Faithful's
// presentation theme, whose art parent is March, and the mood it shows once its cleansed flag is set) are of the same
// kind: a hand-authored sub-dungeon names them, no generator reads them.
// Generator, presentation and mood themes. Appended only (saves and tables name them by string; arrays index them).
// Phase 4 [R7] (chapter2.md 15; DECISIONS DR18): Chapter 2's presentation themes hangwood (parent march) and barrow
// (parent hangwood) and its moods hangwood_dawn, gallows_oak (a region) and barrow_cleansed.
enum class MapTheme : uint8_t {
  Plains, Forest, Mountain, Desert, Abyss, March, MarchDawn, BreachRim, Pit, PitCleansed,
  Hangwood, HangwoodDawn, GallowsOak, Barrow, BarrowCleansed
};
enum class AutoLootMode : uint8_t { Off, All, Magic, Rare, Legendary };
enum class LocaleId : uint8_t { ZhCN, ZhTW, En };
// Hero skill trees are data (skill_trees.json); this is the hero/monster/pet "side" of a hit.
enum class Faction : uint8_t { Hero, Monster, Neutral };

template <class E>
struct EnumStrings;

// Declares the string table of an enum (usable by area headers for their own enums, e.g. MonsterState).
#define ABYSS_ENUM_STRINGS(E, ...)                                                    \
  template <>                                                                         \
  struct EnumStrings<E> {                                                             \
    static constexpr auto kNames = std::to_array<std::string_view>({__VA_ARGS__});    \
  };

ABYSS_ENUM_STRINGS(ClassId, "warrior", "mage", "rogue")
ABYSS_ENUM_STRINGS(Difficulty, "normal", "nightmare", "hell")
ABYSS_ENUM_STRINGS(DamageType, "physical", "fire", "ice", "lightning", "poison", "arcane")
ABYSS_ENUM_STRINGS(ItemQuality, "normal", "magic", "rare", "legendary", "set")
ABYSS_ENUM_STRINGS(ItemType, "weapon", "armor", "accessory", "consumable", "gem", "material", "scroll")
ABYSS_ENUM_STRINGS(EquipSlot, "helmet", "armor", "gloves", "boots", "weapon", "offhand", "necklace", "ring1", "ring2",
                   "belt")
ABYSS_ENUM_STRINGS(WeaponType, "sword", "axe", "mace", "dagger", "bow", "staff", "wand", "shield")
ABYSS_ENUM_STRINGS(StatusType, "burn", "freeze", "poison", "bleed", "slow", "stun", "ashnumb")
ABYSS_ENUM_STRINGS(HitWeight, "tick", "light", "normal", "heavy", "crit", "kill")
ABYSS_ENUM_STRINGS(AnimRig, "humanoid", "slime", "beast", "large", "flying", "serpentine", "demonic", "warrior", "mage",
                   "rogue")
ABYSS_ENUM_STRINGS(MapTheme, "plains", "forest", "mountain", "desert", "abyss", "march", "march_dawn", "breach_rim", "pit",
                   "pit_cleansed", "hangwood", "hangwood_dawn", "gallows_oak", "barrow", "barrow_cleansed")
ABYSS_ENUM_STRINGS(AutoLootMode, "off", "all", "magic", "rare", "legendary")
ABYSS_ENUM_STRINGS(LocaleId, "zh-CN", "zh-TW", "en")
ABYSS_ENUM_STRINGS(Faction, "hero", "monster", "neutral")

template <class E>
constexpr size_t EnumCount() {
  return EnumStrings<E>::kNames.size();
}

template <class E>
constexpr std::string_view EnumName(E e) {
  const auto i = static_cast<size_t>(e);
  return i < EnumStrings<E>::kNames.size() ? EnumStrings<E>::kNames[i] : std::string_view{};
}

template <class E>
constexpr bool ParseEnum(std::string_view s, E& out) {
  for (size_t i = 0; i < EnumStrings<E>::kNames.size(); ++i) {
    if (EnumStrings<E>::kNames[i] == s) {
      out = static_cast<E>(i);
      return true;
    }
  }
  return false;
}

template <class E>
constexpr size_t EnumIndex(E e) {
  return static_cast<size_t>(e);
}

// Quality helpers (loot spec 2.1).
constexpr bool QualityMeetsFloor(ItemQuality q, ItemQuality floor) { return EnumIndex(q) >= EnumIndex(floor); }

}  // namespace abyss
