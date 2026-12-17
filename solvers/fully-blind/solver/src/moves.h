// Neighbourhoods on compact double round-robin timetables. Each function writes into `out`
// the cells that change and returns false if the move is not applicable (trivial, or it
// would break the phased structure when the instance requires it).
//
// The moves are the classical ones for round-robin timetables of the Traveling Tournament
// Problem literature (Anagnostopoulos, Michel, Van Hentenryck, Vergados, J. Sched. 2006):
//  - SwapHomes(i, j): exchange the venues of the two games between i and j;
//  - SwapRounds(s1, s2): exchange two whole slots;
//  - SwapTeams(i, j): exchange the schedules of teams i and j (except their mutual games);
//  - PartialSwapRounds(t, s1, s2): exchange between slots s1 and s2 the games of the smallest
//    set of teams containing t that keeps every slot a perfect matching (the connected
//    component of t in the union of the two matchings, i.e. a Kempe chain);
//  - PartialSwapTeams(i, j, s): exchange the games of i and j in slot s and in the minimal
//    cycle of further slots that keeps every pair meeting once at each venue.
#pragma once

#include <vector>

#include "instance.h"
#include "model.h"
#include "schedule.h"

namespace itc {

bool mv_swap_homes(const Schedule& sc, int i, int j, std::vector<Cell>& out);
bool mv_swap_rounds(const Instance& in, const Schedule& sc, int s1, int s2, std::vector<Cell>& out);
bool mv_swap_teams(const Schedule& sc, int i, int j, std::vector<Cell>& out);
bool mv_partial_swap_rounds(const Instance& in, const Schedule& sc, int t, int s1, int s2, std::vector<Cell>& out);
bool mv_partial_swap_teams(const Instance& in, const Schedule& sc, int i, int j, int s, std::vector<Cell>& out);

// Canonical round-robin built with the circle method, mirrored (phased), with random
// relabelling of the teams, random order of the slots inside each half and random venues.
template <class Rng>
Schedule random_initial(const Instance& in, Rng& rng);

// Low-break initial timetable: the circle method with the venue rule of de Werra (1981),
// which gives n-2 breaks in a single round robin, mirrored with inverted venues for the
// second half (3n-6 breaks in total). Randomised by relabelling the teams, rotating the
// rounds and possibly inverting all venues.
template <class Rng>
Schedule low_break_initial(const Instance& in, Rng& rng);

}  // namespace itc

#include "moves_impl.h"
