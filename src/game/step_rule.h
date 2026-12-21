#pragma once

// The step rules of MapMemory::routeWithin as pure functions (no logging, no globals), unit-tested in CI
// (tests/step_rule_test.cpp).
namespace StepRule
{
    // A diagonal step needs both side tiles walkable (no squeezing between two walls), except out of the start tile: the
    // hero stands on it, so it got there, and a start tile walled on all four sides is left only by a diagonal (A4/A5
    // 2026-12-17: 2884,1462, 15 reloads; the net's trip found no node because the fill never left the first tile).
    inline bool diagonalOk(bool sideAWalkable, bool sideBWalkable, bool fromStart)
    {
        return (sideAWalkable && sideBWalkable) || fromStart;
    }
} // namespace StepRule
