#pragma once

#include <cstdint>

namespace mbcoop::game {

// Extracted directly from Megabonk Assembly-CSharp.dll (ECharacter)
enum class ECharacter : int32_t {
    Fox = 0,
    Calcium = 1,
    SirOofie = 2,
    Cl4nk = 3,
    Megachad = 4,
    Ogre = 5,
    Robinette = 6,
    Athena = 7,
    Birdo = 8,
    Bush = 9,
    Bandit = 10,
    Monke = 11,
    Noelle = 12,
    TonyMcZoom = 13,
    Amog = 14,
    Spaceman = 15,
    Ninja = 16,
    Vlad = 17,
    Dicehead = 18,
    SirChadwell = 19,
    Roberto = 20,
    Count = 21
};

inline const char* CharacterName(int32_t id) {
    static constexpr const char* kNames[] = {
        "Fox", "Calcium", "Sir Oofie", "Cl4nk", "Megachad", "Ogre", "Robinette",
        "Athena", "Birdo", "Bush", "Bandit", "Monke", "Noelle", "Tony McZoom",
        "Amog", "Spaceman", "Ninja", "Vlad", "Dicehead", "Sir Chadwell", "Roberto"
    };
    if (id >= 0 && id < static_cast<int32_t>(ECharacter::Count)) {
        return kNames[id];
    }
    return "Unknown";
}

// Extracted directly from Megabonk Assembly-CSharp.dll
// (Assets.Scripts.Inventory__Items__Pickups.Items.EItem)
inline const char* ItemName(int32_t id) {
    static constexpr const char* kItems[] = {
        "Key", "Beer", "Spiky Shield", "Bonker", "Slippery Ring", "Coward's Cloak",
        "Gym Sauce", "Battery", "Phantom Shroud", "Forbidden Juice", "Demon Blade",
        "Grandma's Secret Tonic", "Giant Fork", "Moldy Cheese", "Golden Sneakers",
        "Spicy Meatball", "Chonkplate", "Lightning Orb", "Ice Cube", "Demonic Blood",
        "Demonic Soul", "Beefy Ring", "Dragonfire", "Golden Glove", "Golden Shield",
        "Za Warudo", "Overpowered Lamp", "Feathers", "Ghost", "Slutty Cannon",
        "Turbo Socks", "Shattered Wisdom", "Echo Shard", "Sucky Magnet", "Backpack",
        "Clover", "Campfire", "Rollerblades", "Skuleg", "Eagle Claw", "Scarf",
        "Anvil", "Oats", "Cursed Doll", "Energy Core", "Electric Plug", "Bob Dead",
        "Soul Harvester", "Mirror", "Joe's Dagger", "Weeb Headset", "Speed Boi",
        "Gasmask", "Toxic Barrel", "Holy Book", "Brass Knuckles", "Idle Juice",
        "Kevin", "Borgar", "Medkit", "Gamer Goggles", "Unstable Transfusion",
        "Bloody Cleaver", "Credit Card (Red)", "Credit Card (Green)", "Boss Buster",
        "Leeching Crystal", "Tactical Glasses", "Cactus", "Cage Key", "Ice Crystal",
        "Time Bracelet", "Glove: Lightning", "Glove: Poison", "Glove: Blood",
        "Glove: Curse", "Glove: Power", "Wrench", "Beacon", "Golden Ring",
        "Quin's Mask", "Crypt Key", "Old Mask", "Snek", "Pot", "Bob's Lantern",
        "Pumpkin", "Wizard's Hat"
    };
    constexpr int32_t count = static_cast<int32_t>(sizeof(kItems) / sizeof(kItems[0]));
    if (id >= 0 && id < count) {
        return kItems[id];
    }
    return "Item";
}

} // namespace mbcoop::game
