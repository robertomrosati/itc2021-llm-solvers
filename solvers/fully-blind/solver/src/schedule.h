// A compact double round-robin timetable: for each team and slot, the opponent and the venue.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "instance.h"

namespace itc {

struct Game {
  int home, away, slot;
};

struct Schedule {
  int n = 0, S = 0;
  std::vector<int8_t> opp;      // opp[t * S + s]: opponent of t in slot s
  std::vector<uint64_t> home;   // home[t]: bit s set if t plays at home in slot s
  std::vector<int8_t> slot_of;  // slot_of[h * n + a]: slot of the game h (home) vs a (away)

  Schedule() = default;
  Schedule(int n_, int S_) : n(n_), S(S_), opp(n_ * S_, -1), home(n_, 0), slot_of(n_ * n_, -1) {}

  int o(int t, int s) const { return opp[t * S + s]; }
  bool h(int t, int s) const { return (home[t] >> s) & 1ULL; }
  int slot(int hm, int aw) const { return slot_of[hm * n + aw]; }
  uint64_t all_slots() const { return S == 64 ? ~0ULL : ((1ULL << S) - 1); }

  // Writes one cell (no consistency maintenance of the partner cell).
  void set(int t, int s, int op, bool hm) {
    opp[t * S + s] = (int8_t)op;
    if (hm) {
      home[t] |= 1ULL << s;
      slot_of[t * n + op] = (int8_t)s;
    } else {
      home[t] &= ~(1ULL << s);
    }
  }
  void rebuild_slot_of();

  std::vector<Game> games() const;
  static Schedule from_games(int n, int S, const std::vector<Game>& g);  // throws if not compact

  // Structural check: each team plays once per slot, every ordered pair exactly once,
  // and (if phased) every pair meets once in each half. Returns "" if valid.
  std::string structural_error(const Instance& in) const;
};

// Solution files in the ITC2021 format.
void write_solution(const std::string& path, const Instance& in, const Schedule& s, const std::string& solution_name,
                    long infeasibility, long objective);
Schedule read_solution(const std::string& path, const Instance& in);

}  // namespace itc
