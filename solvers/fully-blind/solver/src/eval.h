// Reference evaluator: computes the deviation of every constraint directly from the list
// of games, following the text of the problem description (V7) as literally as possible.
// It is deliberately simple and slow; the fast incremental evaluator (model.h) is tested
// against it.
#pragma once

#include <string>
#include <vector>

#include "instance.h"
#include "schedule.h"

namespace itc {

struct ConstraintResult {
  int index;      // constraint index in the instance
  long deviation; // sum of the deviation vector
  long cost;      // deviation * penalty
};

struct Evaluation {
  long infeasibility = 0;  // sum of hard constraint costs
  long objective = 0;      // sum of soft constraint costs
  std::string structure;   // "" if the timetable is a valid (phased if required) compact 2RR
  std::vector<ConstraintResult> per_constraint;
};

Evaluation evaluate(const Instance& in, const Schedule& sc);

// Human-readable report: totals, totals per constraint type, violated constraints.
std::string report(const Instance& in, const Evaluation& ev, bool list_violations);

}  // namespace itc
