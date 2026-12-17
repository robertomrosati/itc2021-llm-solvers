// Timetable construction and RobinX solution files.
#pragma once

#include <random>
#include <string>
#include <vector>

#include "instance.h"

namespace itc {

// Random compact double round-robin: circle method with random team labels, random venues
// per pair and random round order inside each half; the second half mirrors the first, so
// the result is always phased. Returns slot_of[i * n + j].
std::vector<int> random_timetable(int n, std::mt19937_64& rng);

std::vector<int> read_solution(const std::string& path, int n, int S);
void write_solution(const std::string& path, const Instance& inst, const std::vector<int>& slot_of, long infeasibility,
                    long objective, const std::string& solution_name);

}  // namespace itc
