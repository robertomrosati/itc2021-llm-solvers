// Constraint intermediate representation and incremental evaluation.
//
// Every ITC2021 constraint is compiled into one of three forms:
//  - counters over game placements (CA1, CA2, CA3, CA4, GA1): a counter holds the
//    number of placements (home i, away j, slot s) that match it, with bounds [lo, hi];
//  - counters over break events (BR1, BR2): a break of team t at slot s (s >= 1) is the
//    event "t plays with the same venue in s-1 and s";
//  - special constraints (FA2, SE1), re-evaluated on the teams or pairs a move touches.
// The deviation of a counter with value v is max(0, lo - v) + max(0, v - hi); the cost of
// a constraint is its penalty times the sum of its deviations, as in the official manual.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "instance.h"

namespace itc {

struct Placement {
    int i;  // home team
    int j;  // away team
    int s;  // slot
};

struct Counter {
    int lo;
    int hi;
    int pen;
    bool hard;
    int con;  // index of the original constraint
};

inline int counter_dev(const Counter& c, int v) {
    int d = 0;
    if (v < c.lo) d += c.lo - v;
    if (v > c.hi) d += v - c.hi;
    return d;
}

struct FA2c {
    std::vector<int> teams;
    std::vector<char> slot_mask;
    int intp;
    int pen;
    bool hard;
    int con;
};

struct SE1c {
    int min;
    int pen;
    bool hard;
    int con;
    std::vector<int> teams;
};

class Model {
   public:
    explicit Model(const Instance& inst);

    const Instance& inst;
    int n;
    int S;
    bool phased;

    std::vector<Counter> counters;
    // Game placement (i, j, s) -> counters, in CSR form keyed by gkey().
    std::vector<int> gs_start, gs_list;
    // Break event (t, s, type) -> counters, keyed by bkey(); type 0 any, 1 home, 2 away.
    std::vector<int> br_start, br_list;

    std::vector<FA2c> fa2;
    std::vector<std::vector<int>> team_fa2;
    std::vector<SE1c> se1;
    std::vector<std::vector<int>> pair_se1;  // keyed by pkey(i, j), i < j

    // Teams and slots a counter is about, used to focus moves on violations.
    std::vector<std::vector<int>> counter_teams;
    std::vector<std::vector<int>> counter_slots;
    // Counter -> events it counts (CSR): a game key gkey(i, j, s) >= 0, or a break event
    // encoded as -(t * S + s) - 1.
    std::vector<int> cev_start, cev_list;

    int gkey(int i, int j, int s) const { return (i * n + j) * S + s; }
    int bkey(int t, int s, int type) const { return (t * S + s) * 3 + type; }
    int pkey(int i, int j) const { return i < j ? i * n + j : j * n + i; }

    int num_hard_counters() const;
    std::string summary() const;
};

class State {
   public:
    explicit State(const Model& m);

    // Install a full timetable: slot_of[i * n + j] is the slot of game (i home, j away).
    void set_timetable(const std::vector<int>& slot_of);
    void full_recompute();

    // Apply a move given as removed and added placements; returns the change of the guided
    // objective F. The move stays applied until commit() or undo().
    double apply(const std::vector<Placement>& rem, const std::vector<Placement>& add);
    void commit();
    void undo();

    int slot(int i, int j) const { return slot_[i * n_ + j]; }
    int opp(int t, int s) const { return opp_[t * S_ + s]; }
    bool home(int t, int s) const { return home_[t * S_ + s] != 0; }
    const std::vector<int>& slots() const { return slot_; }

    long hard_cost() const { return hard_; }
    long soft_cost() const { return soft_; }
    double F() const { return F_; }
    long pending_hard_delta() const { return pend_dH_; }
    long pending_soft_delta() const { return pend_dS_; }

    // Guided objective F = sum over hard counters of lam * pen * dev + alpha * soft cost
    // (FA2 and SE1 hard constraints use lam_special).
    double alpha = 1.0;
    std::vector<double> lam;
    std::vector<double> lam_fa2, lam_se1;
    void recompute_F();
    void bump_violated(double inc);
    void raise_hard_weights(double at_least);
    void scale_hard_weights(double factor, double floor);

    // Hard counters with a positive deviation, and the same for soft counters.
    const std::vector<int>& violated() const { return viol_; }
    const std::vector<int>& violated_soft() const { return vsoft_; }
    int value(int c) const { return val_[c]; }
    int se1_dev(int e) const { return se1_dev_[e]; }
    // Cost of each original constraint, for reports and differential tests.
    std::vector<long> constraint_costs() const;
    bool check_timetable(std::string& why) const;

   private:
    const Model& M;
    int n_, S_;
    std::vector<int> slot_, opp_;
    std::vector<char> home_;
    std::vector<int> val_;
    std::vector<int> fa2_dev_, se1_dev_;
    long hard_ = 0, soft_ = 0;
    double F_ = 0;

    std::vector<int> viol_, vsoft_, viol_pos_;  // viol_pos_[c]: position of c in viol_ or vsoft_
    void set_violated(int c, bool v);

    // Undo log of the pending move.
    uint32_t stamp_ = 0;
    std::vector<uint32_t> c_stamp_, ts_stamp_, br_stamp_, pair_stamp_, team_stamp_, fa2_stamp_, se1_stamp_;
    std::vector<std::pair<int, int>> log_counters_;  // counter, old value
    std::vector<int> log_ts_;                        // t * S + s
    std::vector<int> ts_old_opp_;
    std::vector<char> ts_old_home_;
    std::vector<std::pair<int, int>> log_games_;  // i * n + j, old slot
    std::vector<std::pair<int, int>> log_fa2_, log_se1_;
    std::vector<int> pairs_;
    std::vector<int> se_old_;
    long pend_dH_ = 0, pend_dS_ = 0;
    double pend_dF_ = 0;
    bool pending_ = false;

    void touch(int c) {
        if (c_stamp_[c] != stamp_) {
            c_stamp_[c] = stamp_;
            log_counters_.emplace_back(c, val_[c]);
        }
    }
    void record_ts(int t, int s) {
        int k = t * S_ + s;
        if (ts_stamp_[k] != stamp_) {
            ts_stamp_[k] = stamp_;
            ts_old_opp_[k] = opp_[k];
            ts_old_home_[k] = home_[k];
            log_ts_.push_back(k);
        }
    }
    bool old_home(int t, int s) const {
        int k = t * S_ + s;
        return ts_stamp_[k] == stamp_ ? ts_old_home_[k] != 0 : home_[k] != 0;
    }
    int fa2_eval(int f) const;
    int se1_pair_dev(int e, int i, int j) const;
    double weight(int c) const {
        const Counter& k = M.counters[c];
        return k.hard ? lam[c] * k.pen : alpha * k.pen;
    }
};

}  // namespace itc
