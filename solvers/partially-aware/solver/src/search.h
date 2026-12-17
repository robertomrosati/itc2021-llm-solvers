// Local search: simulated annealing over compact double round-robin timetables with
// adaptive weights on hard constraints (feasibility stage, here) and soft-cost optimisation
// (optimize.h), which starts as soon as the timetable is feasible.
#pragma once

#include <chrono>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "model.h"
#include "moves.h"

namespace itc {

struct SearchParams {
    double time_limit = 60.0;     // seconds of wall-clock time, measured from `start`
    long max_iters = 0;           // if > 0, also stop after this many iterations; schedules then
                                  // follow iterations instead of time, so runs are reproducible
    uint64_t seed = 1;
    // Feasibility stage
    double t_feas = 0.5;          // temperature
    long bump_every = 5000;       // iterations between weight bumps
    double bump = 1.0;            // weight increment for violated hard counters
    int smooth_every = 50;        // bumps between weight smoothing steps
    bool scale_temp = true;       // feasibility temperature = t_feas * mean weight of violated counters
    double focus = 0.5;           // probability of a move focused on a violated hard counter
    // Optimisation stage (optimize.h). opt = 0 is the first prototype's stage (default: it was
    // the best on the development set at 60 s, LOG.md 2026-10-21); opt = 1 is the newer stage,
    // with strategic oscillation and one anneal or episodes with restarts from an elite set.
    int opt = 0;
    // opt = 0
    double hard_weight = 50.0;    // minimum weight of hard counters once feasible
    double t_end = 0.05;          // final temperature
    double t_start_factor = 1.0;  // initial temperature = factor * median positive delta
    double stuck_return = 0;      // if > 0, after stuck_return * n(n-1) consecutive infeasible iterations go
                                  // back to the best feasible timetable, keeping the hard weights raised
                                  // while infeasible (0: never, as in the first prototype)
    // opt = 1: hard constraints. hard_mode 0 lets the search visit infeasible timetables
    // (strategic oscillation), hard_mode 1 rejects every move that breaks a hard constraint,
    // hard_mode 2 starts every hard weight at hard_mu0 and raises the weights of violated
    // constraints by bump * hard_mu0 * 0.1 every bump_every iterations (breakout, as opt = 0).
    int hard_mode = 0;
    double osc_quantile = 0.9;    // initial hard multiplier = this quantile of |soft delta| of random moves,
    double hard_mu0 = 0;          // or this value if > 0
    double osc_target = 0.1;      // wanted fraction of iterations spent infeasible
    double osc_delta = 0.05;      // every osc_period iterations the multiplier is multiplied by
    long osc_period = 1000;       // exp(osc_delta * (infeasible fraction - osc_target) / osc_target)
    double osc_return = 100;      // after osc_return * n(n-1) iterations infeasible, repair or restart
    // opt = 1: annealing schedule. schedule 0: episodes of fixed length in iterations, with
    // restarts; schedule 1: one anneal from T0 to t_min * T0 over the whole remaining budget
    // (time, or iterations with max_iters).
    int schedule = 1;
    int t0_mode = 0;              // 0: T0 from acc0, final T = t_min * T0; 1: T0 = t_start_factor *
                                  // median worsening delta, final T = t_end (as opt = 0)
    double acc0 = 0.2;            // initial temperature: mean acceptance of worsening moves
    double cool = 0.97;           // temperature factor per block
    double block = 10;            // block length = block * n(n-1) iterations
    double t_min = 1e-3;          // an episode ends when T < t_min * T0 ...
    int stall = 30;               // ... or after `stall` blocks without improving the episode's best
    double reheat = 0.3;          // later episodes start at reheat * T0
    int elite = 8;                // size of the elite set
    int kick = 5;                 // random feasibility-preserving moves applied at a restart
    // Moves of the optimisation stage (both values of opt)
    int new_moves = 0;            // 1: also PartialSwapTeams and the focused soft move
    double w_pteams = 0.15;       // weight of PartialSwapTeams, relative to w_homes etc.
    double focus_soft = 0.2;      // probability of a move aimed at a violated soft constraint
    // Move mix (relative weights)
    double w_homes = 0.35, w_kempe = 0.45, w_rounds = 0.05, w_teams = 0.15;
    bool verbose = false;
    bool stop_at_feasible = false;  // return the first feasible timetable, without optimisation
    std::string trace;            // if set, the optimisation stage writes its progress to this file

    // PartialSwapTeams and the focused soft move are used only in the optimisation stage, and
    // only with new_moves = 1; the feasibility stage keeps the prototype's moves.
    MoveMix mix() const { return {w_homes, w_kempe, w_rounds, w_teams}; }
    MoveMix opt_mix() const { return {w_homes, w_kempe, w_rounds, w_teams, new_moves ? w_pteams : 0.0}; }
};

struct SearchResult {
    std::vector<int> best_slots;  // best feasible if any, otherwise least infeasible
    bool feasible = false;
    long best_hard = 0;
    long best_soft = 0;
    double time_to_feasible = -1;  // seconds from `start`, -1 if never feasible
    long iters_to_feasible = -1;
    long iterations = 0;
    double elapsed = 0;
    // Optimisation stage statistics
    long episodes = 0;
    long repairs = 0;            // forced returns to the feasible region (both values of opt)
    long opt_iters = 0;          // iterations of the optimisation stage
    long opt_iters_infeasible = 0;
    long max_infeasible_run = 0;  // longest run of consecutive infeasible iterations in the optimisation stage
    double hard_mult = 0;        // final hard multiplier
    double time_to_best = -1;    // seconds from `start` to the best feasible solution
};

inline double seconds_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

SearchResult run_search(const Model& M, State& st, const SearchParams& P,
                        std::chrono::steady_clock::time_point start);

// Applies random moves (committing or undoing at random) and checks every `check_every`
// moves that the incremental costs equal a full recomputation. Returns false on mismatch.
bool self_test(const Model& M, State& st, long moves, long check_every, uint64_t seed, std::string& msg);

}  // namespace itc
