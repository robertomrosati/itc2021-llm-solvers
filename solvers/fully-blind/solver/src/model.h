// Fast evaluator with incremental (delta) evaluation of moves.
//
// Every constraint of the instance is split into "units" whose deviations add up to the
// deviation of the constraint: one unit per team for CA1/CA2/CA3/BR1 (the deviation is a
// sum over teams), one unit per pair for FA2/SE1 (sum over pairs), one unit otherwise.
// Each unit depends on the cells (team, slot) of a known set of teams and slots, which gives
// an index team -> (unit, slot mask) used to find the units touched by a move.
#pragma once

#include <cstdint>
#include <vector>

#include "instance.h"
#include "schedule.h"

namespace itc {

struct Unit {
  CType type;
  bool hard;
  int w;       // penalty weight
  int cidx;    // constraint index
  int t = -1, u = -1;  // team / pair
  HMode mode = HMode::HA;
  bool every = false;
  uint64_t slots = 0;
  uint32_t T2 = 0;  // mask of teams2
  int mn = 0, mx = 0, intp = 0;
  std::vector<int> list1, list2, sl;
  std::vector<std::pair<int, int>> meet;
  std::vector<uint64_t> prefix;  // FA2: masks of slots [0, s] for each s in sl
};

struct Cell {
  int8_t t, s, o;
  uint8_t h;
};

class Model {
 public:
  explicit Model(const Instance& in);

  const Instance& in;
  std::vector<Unit> units;
  std::vector<int> cons_units_begin;  // units of constraint c are a contiguous range

  // Current state.
  Schedule sch;
  std::vector<long> cost;  // weighted deviation of each unit
  long hard = 0, soft = 0;

  void set_schedule(const Schedule& s);  // full recomputation
  long unit_dev(const Unit& u) const;    // deviation (unweighted) in the current state
  long unit_cost(const Unit& u) const { return unit_dev(u) * u.w; }

  // Tentative move: writes the given new cells, evaluates the touched units and returns the
  // change in hard and soft cost. Must be followed by commit() or rollback().
  void try_move(const std::vector<Cell>& cells, long& dhard, long& dsoft);
  // Change of the hard cost weighted with the dynamic weights, for the last try_move.
  long last_weighted_dhard() const { return dwh_; }
  // Static weights of the hard units for tracking the best solution of a run (empty = unused)
  std::vector<int> keyw;
  long last_key_dhard() const { return dkw_; }
  long key_hard() const;  // sum over hard units of cost * keyw

  // Dynamic weights of the units (used for hard units in the feasibility phase).
  std::vector<int> dynw;
  long weighted_hard() const;     // sum over hard units of cost * dynw
  void bump_violated_hard(int by);  // dynw += by for every violated hard unit
  void smooth_weights(double rho);  // dynw = 1 + rho * (dynw - 1) for the hard units with dynw > 0
  void reset_weights();
  void commit();
  void rollback();

  // Consistency check of the cached costs against a full recomputation (for tests).
  bool check(long* h = nullptr, long* s = nullptr) const;

  long touched_units() const { return (long)touched_.size(); }

  // Violated hard units (kept up to date by set_schedule and commit).
  const std::vector<int>& violated_hard() const { return viol_; }

 private:
  // Dependency of a unit on the cells of one team: the unit may change only if a cell of the
  // team in a slot of `slots` changes and, for home-only units, its venue changes; for the
  // others, the old or new opponent in that cell belongs to `opps`.
  struct Dep {
    int uid;
    bool home_only;
    uint32_t opps;
    uint64_t slots;
  };
  std::vector<std::vector<Dep>> index_;
  struct CellDep {
    int uid;
    bool home_only;
    uint32_t opps;
  };
  std::vector<std::vector<CellDep>> cell_index_;  // [t * S + s]
  std::vector<Cell> undo_;
  std::vector<int> touched_;
  std::vector<long> newcost_;
  std::vector<uint32_t> stamp_;
  std::vector<int> viol_, viol_pos_;
  void viol_update(int uid);
  long dwh_ = 0, dkw_ = 0;
  uint32_t cur_stamp_ = 0;
  std::vector<uint64_t> changed_;       // per team: changed slots in the pending move
  std::vector<uint64_t> home_changed_;  // per team: slots whose venue changed
  std::vector<uint32_t> opp_touched_;   // per team: old and new opponents in changed cells
};

}  // namespace itc
