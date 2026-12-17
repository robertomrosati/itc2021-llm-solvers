// Neighbourhoods over compact double round-robin timetables. A move is built as lists of
// removed and added placements on the current timetable and evaluated with State::apply().
#pragma once

#include <cstdint>
#include <random>
#include <vector>

#include "model.h"

namespace itc {

// Relative weights of the basic moves in a random draw.
struct MoveMix {
    double homes = 0.35, kempe = 0.45, rounds = 0.05, teams = 0.15;
    double pteams = 0.0;  // partial_swap_teams
};

class Mover {
   public:
    Mover(const Model& m, const State& s, std::mt19937_64& r);

    std::vector<Placement> rem, add;

    int rand_int(int k) { return std::uniform_int_distribution<int>(0, k - 1)(rng); }
    double rand_unit() { return std::uniform_real_distribution<double>(0.0, 1.0)(rng); }

    // A slot different from s, in the same half when the instance is phased.
    int other_slot(int s);

    // Exchange the venues of the two games between i and j.
    void swap_homes(int i, int j);
    // Exchange the games of two slots.
    void swap_rounds(int s1, int s2);
    // Exchange the schedules of teams i and j, except their mutual games.
    void swap_teams(int i, int j);
    // Kempe chain: the cycle through team t in the union of the matchings of slots s1 and
    // s2 moves its games of s1 to s2 and vice versa.
    void kempe(int t, int s1, int s2);
    // PartialSwapTeams: teams t1 and t2 exchange their games (opponent and venue) in the
    // smallest set of slots that contains s and keeps every ordered game exactly once. Returns
    // false, with no move built, if s is the slot of their mutual game or if the result would
    // break the phase structure.
    bool partial_swap_teams(int t1, int t2, int s);

    // One of the moves above, drawn with the weights of `w` and random arguments.
    void random(const MoveMix& w);
    // Move aimed at a violated hard counter: one of the events it counts that should
    // disappear (value above the bound) or appear (value below the bound) is moved.
    // Falls back to random(w) when no such event is found.
    void focused_hard(const MoveMix& w);
    // Move aimed at violated counter c: an event it counts in excess (too_many) or one it
    // lacks is moved. Falls back to random(w) when no such event is found.
    void focused_counter(int c, bool too_many, const MoveMix& w);
    // Move aimed at a violated soft constraint, the costliest of a few drawn at random: a
    // counter (CA, GA1, BR1, BR2) as in focused_counter, or an SE1 pair played too close.
    void focused_soft(const MoveMix& w);

    void clear() {
        rem.clear();
        add.clear();
    }

   private:
    const Model& M;
    const State& st;
    std::mt19937_64& rng;
    int n, S;
    std::vector<uint32_t> mark;
    uint32_t stamp = 0;
    std::vector<int> cycle, chain;
    bool se1_move(int e);
};

}  // namespace itc
