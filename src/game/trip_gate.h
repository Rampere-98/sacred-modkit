#pragma once
// TripGate: when a long shopping trip must wait because a quest that fails if left is at hand (pure, unit-tested in CI:
// tests/trip_gate_test.cpp). 1302 «El Torneo» (3-day deadline, tier 2 «until done»), A4 2026-12-16 14:46:25: spoken to the
// arena's master at 14:46:03, then «no merchant in the game's list and 26 healing potions: off to the one the map remembers
// at 2471,1998 (178 tiles)» (Gear::needsLongTrip: a full backpack, not potions), out of the arena it was to fight in; 14:48-14:49
// Intent quest<->shop every 4 s; 14:53:04 «6 min at the quest's goal … left 15 min». A5 13:18-13:20 did not shop and
// finished it in 2 min («¡Manuda carnicería!»).
namespace TripGate
{
    // The longest the trip is put off in one go (review 21-12, T1): a tier 2 goal parked wrongly within 60 tiles must not
    // hold the trip until the backpack is full.
    inline constexpr unsigned kMaxWaitMs = 600000;

    // `questTier`: the goal's tier (2 = fails if left / done at once). `tilesToGoal`: the hero's distance to it.
    // `potions`: healing potions left. `packFullNow`: not even one more item fits (that one is urgent: loot is lost).
    // `waitedMs`: how long the trip has been waiting already; at kMaxWaitMs it goes.
    inline constexpr bool longTripWaits(int questTier, double tilesToGoal, int potions, bool packFullNow,
                                        unsigned waitedMs = 0)
    {
        return questTier >= 2 && tilesToGoal <= 60.0 && potions >= 3 && !packFullNow && waitedMs < kMaxWaitMs;
    }
} // namespace TripGate
