// Simulated annealing over compact 2RR timetables.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "instance.h"
#include "model.h"
#include "rng.h"
#include "schedule.h"

namespace itc {

enum MoveKind { SWAP_HOMES, SWAP_ROUNDS, SWAP_TEAMS, PARTIAL_SWAP_ROUNDS, PARTIAL_SWAP_TEAMS, NUM_MOVES };
const char* move_name(int k);

struct SAParams {
  uint64_t seed = 1;
  long iters = 10000000;        // total iterations
  double time_limit = 0;        // seconds (0 = none); stops early if reached
  double t0 = 10, t1 = 0.05;    // initial and final temperature (geometric cooling)
  double hard_weight = 100;     // weight of hard cost in the objective
  double soft_weight = 1;       // weight of soft cost in the objective
  std::array<double, NUM_MOVES> prob = {0.25, 0.05, 0.05, 0.35, 0.30};
  double log_every = 5;         // seconds between progress lines (0 = silent)
  bool stop_when_feasible = false;
  // Constraint weighting (feasibility phase): every `bump_every` iterations the dynamic
  // weight of each violated hard unit grows by 1, and the hard part of the objective uses
  // the dynamic weights. 0 = off.
  long bump_every = 0;
  bool use_dynw = false;  // hard part of the objective weighted with the dynamic weights
  // Smoothing of the dynamic weights: every `smooth_every` iterations (0 = never) each weight
  // w becomes 1 + rho (w - 1). Without it the weights grow without bound during a long run and
  // the search freezes (as in the weight smoothing of SAPS, Hutter, Tompkins, Hoos, CP 2002).
  long smooth_every = 0;
  double smooth_rho = 0.5;
  // Probability of drawing a move "targeted" at a random violated hard unit (when any).
  double p_target = 0;
  double p_target_soft = 0;  // the same for a random violated soft unit
  // Track the best solution by the weighted hard cost (dynamic weights) instead of the plain
  // hard cost; used to repair one family of constraints while tolerating others.
  bool best_weighted = false;
  // Cooling driven by elapsed time instead of iterations (needs time_limit > 0); the run then
  // ends at the time limit whatever `iters` is.
  bool time_cooling = false;
  // Strategic oscillation (adaptive weight of the hard cost, as in the TTSA of Anagnostopoulos
  // et al. 2006): every `adapt_every` iterations the hard weight is multiplied by `adapt_up`
  // if the current solution is infeasible and divided by it otherwise, within [hw_min, hw_max].
  long adapt_every = 0;
  double adapt_up = 1.1, hw_min = 1, hw_max = 1e6;
  long restart_after = 0;  // see above (0 = never)
  // Repair: after `repair_after` consecutive infeasible iterations (0 = never), the hard
  // weight is raised to hw_max and moves targeted at violated hard units are drawn with
  // probability `repair_target`, for at most `repair_iters` iterations or until the current
  // solution is feasible again. Unlike a restart from the best feasible solution, this reaches
  // a feasible solution close to the current one, whose soft cost may be better.
  long repair_after = 0, repair_iters = 100000;
  double repair_target = 0.5;
  // Compound moves: with probability `p_compound` a move that changes pairings (not
  // SwapHomes) is followed by at most `compound_steps` improving SwapHomes (first improvement,
  // random order) on the games next to the changed cells (at most `compound_cap` candidates), and the
  // whole sequence is accepted or undone as one move. A pairing change usually breaks venue
  // constraints (breaks, home/away limits) that one or two venue swaps would restore; alone,
  // the change is rejected even when the repaired timetable would be better.
  double p_compound = 0;
  int compound_steps = 3, compound_cap = 48;
  const char* label = "sa";
};

struct SAStats {
  long iters = 0;
  double seconds = 0;
  std::array<long, NUM_MOVES> tried{}, accepted{}, improved{};
  long compound = 0, compound_accepted = 0, compound_flips = 0;
};

struct SAResult {
  Schedule best;           // best feasible if any, else the least infeasible
  long best_hard = 0, best_soft = 0;
  bool feasible = false;
  long restarts = 0;
  long repairs = 0, repairs_ok = 0;
  SAStats stats;
};

SAResult simulated_annealing(Model& m, const SAParams& p, Rng& rng);

// Samples `samples` random moves (move mix and weights of p) from the current schedule of m
// without applying them and returns the q-quantile of the cost increases of the worsening ones
// (0 if there are none). Used to scale the temperatures to the instance.
double worsening_quantile(Model& m, const SAParams& p, Rng& rng, int samples, double q);

}  // namespace itc
