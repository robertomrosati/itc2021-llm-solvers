// Optimisation stage: reduces the soft cost starting from a feasible timetable.
#pragma once

#include <chrono>
#include <random>

#include "model.h"
#include "moves.h"
#include "search.h"

namespace itc {

// Runs the optimisation stage on `st`, which must hold a feasible timetable, until the time
// or iteration limit of P. `iter` is the number of iterations done so far; the feasibility
// fields of `res` (feasible, time_to_feasible, iters_to_feasible) must already be set.
// Updates res.best_slots and res.best_soft and returns the iteration count at the end.
long optimize(const Model& M, State& st, const SearchParams& P, std::chrono::steady_clock::time_point start,
              std::mt19937_64& rng, Mover& mv, long iter, SearchResult& res);

}  // namespace itc
