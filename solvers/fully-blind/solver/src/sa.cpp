#include "sa.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include "moves.h"

namespace itc {

const char* move_name(int k) {
  static const char* names[] = {"SwapHomes", "SwapRounds", "SwapTeams", "PartialSwapRounds", "PartialSwapTeams"};
  return names[k];
}

namespace {

// Draws a random move of kind k; returns false if not applicable.
bool random_move(int k, const Instance& in, const Schedule& sc, Rng& rng, std::vector<Cell>& cells) {
  const int n = in.n, S = in.S;
  auto two_teams = [&](int& a, int& b) {
    a = rng.below(n);
    b = rng.below(n - 1);
    if (b >= a) ++b;
  };
  auto two_slots = [&](int& a, int& b) {
    if (in.phased) {
      int hf = in.half();
      a = rng.below(S);
      int base = a < hf ? 0 : hf;
      b = base + rng.below(hf - 1);
      if (b >= a) ++b;
    } else {
      a = rng.below(S);
      b = rng.below(S - 1);
      if (b >= a) ++b;
    }
  };
  int a, b;
  switch (k) {
    case SWAP_HOMES:
      two_teams(a, b);
      return mv_swap_homes(sc, a, b, cells);
    case SWAP_ROUNDS:
      two_slots(a, b);
      return mv_swap_rounds(in, sc, a, b, cells);
    case SWAP_TEAMS:
      two_teams(a, b);
      return mv_swap_teams(sc, a, b, cells);
    case PARTIAL_SWAP_ROUNDS: {
      int t = rng.below(n);
      two_slots(a, b);
      return mv_partial_swap_rounds(in, sc, t, a, b, cells);
    }
    case PARTIAL_SWAP_TEAMS: {
      two_teams(a, b);
      int s = rng.below(S);
      return mv_partial_swap_teams(in, sc, a, b, s, cells);
    }
  }
  return false;
}

// A move aimed at a random violated hard unit: picks a cell (team, slot) that contributes to
// the violation and applies SwapHomes, PartialSwapRounds or PartialSwapTeams at that cell.
bool targeted_move_at(const Model& m, const Unit& u, Rng& rng, std::vector<Cell>& cells);

bool targeted_move(const Model& m, Rng& rng, std::vector<Cell>& cells) {
  const auto& V = m.violated_hard();
  if (V.empty()) return false;
  return targeted_move_at(m, m.units[V[rng.below((int)V.size())]], rng, cells);
}

// The same aimed at a violated soft unit (found by sampling at most 32 random units).
bool targeted_soft_move(const Model& m, Rng& rng, std::vector<Cell>& cells) {
  const int nu = (int)m.units.size();
  for (int k = 0; k < 32; ++k) {
    int i = rng.below(nu);
    if (!m.units[i].hard && m.cost[i] > 0) return targeted_move_at(m, m.units[i], rng, cells);
  }
  return false;
}

bool targeted_move_at(const Model& m, const Unit& u, Rng& rng, std::vector<Cell>& cells) {
  const Schedule& sc = m.sch;
  const Instance& in = m.in;
  const int n = in.n, S = in.S;
  int bt = -1, bs = -1, seen = 0;
  auto offer = [&](int t, int s) {  // reservoir sampling of one candidate cell
    if (rng.below(++seen) == 0) {
      bt = t;
      bs = s;
    }
  };
  auto venue_ok = [&](HMode md, bool h) { return md == HMode::HA || (md == HMode::H) == h; };
  switch (u.type) {
    case CType::CA1:
      for (int s : u.sl)
        if (venue_ok(u.mode, sc.h(u.t, s))) offer(u.t, s);
      break;
    case CType::CA2:
    case CType::CA3:
      for (int s = 0; s < S; ++s) {
        if (u.type == CType::CA2 && !((u.slots >> s) & 1ULL)) continue;
        int o = sc.o(u.t, s);
        if (((u.T2 >> o) & 1U) && venue_ok(u.mode, sc.h(u.t, s))) offer(u.t, s);
      }
      break;
    case CType::CA4:
      for (int s : u.sl)
        for (int i : u.list1) {
          int o = sc.o(i, s);
          if (((u.T2 >> o) & 1U) && venue_ok(u.mode, sc.h(i, s))) offer(i, s);
        }
      break;
    case CType::GA1: {
      long cnt = 0;
      for (auto& [h, a] : u.meet) cnt += (u.slots >> sc.slot(h, a)) & 1ULL;
      for (auto& [h, a] : u.meet) {
        bool in_slots = (u.slots >> sc.slot(h, a)) & 1ULL;
        if ((cnt > u.mx && in_slots) || (cnt < u.mn && !in_slots)) offer(h, sc.slot(h, a));
      }
      break;
    }
    case CType::BR1:
    case CType::BR2: {
      auto teams = u.type == CType::BR1 ? std::vector<int>{u.t} : u.list1;
      for (int t : teams)
        for (int s : u.sl)
          if (s >= 1 && sc.h(t, s) == sc.h(t, s - 1)) offer(t, rng.below(2) ? s : s - 1);
      break;
    }
    case CType::FA2:
      offer(rng.below(2) ? u.t : u.u, rng.below(S));
      break;
    case CType::SE1:
      offer(u.t, rng.below(2) ? sc.slot(u.t, u.u) : sc.slot(u.u, u.t));
      break;
  }
  if (bt < 0) return false;
  double r = rng.uniform();
  if (r < 0.35) return mv_swap_homes(sc, bt, sc.o(bt, bs), cells);
  if (r < 0.75) {
    int s2;
    if (in.phased) {
      int hf = in.half(), base = bs < hf ? 0 : hf;
      s2 = base + rng.below(hf - 1);
      if (s2 >= bs) ++s2;
    } else {
      s2 = rng.below(S - 1);
      if (s2 >= bs) ++s2;
    }
    return mv_partial_swap_rounds(in, sc, bt, bs, s2, cells);
  }
  int j = rng.below(n - 1);
  if (j >= bt) ++j;
  return mv_partial_swap_teams(in, sc, bt, j, bs, cells);
}

}  // namespace

SAResult simulated_annealing(Model& m, const SAParams& p, Rng& rng) {
  using clock = std::chrono::steady_clock;
  const auto start = clock::now();
  auto elapsed = [&] { return std::chrono::duration<double>(clock::now() - start).count(); };

  SAResult res;
  res.best = m.sch;
  res.best_hard = m.hard;
  res.best_soft = m.soft;
  res.feasible = m.hard == 0;
  long wh = m.weighted_hard();
  long kh = m.key_hard();  // static-weight hard cost (keyw, or dynw if keyw is empty)
  long best_key = p.best_weighted ? (m.keyw.empty() ? wh : kh) : m.hard;

  double cum[NUM_MOVES];
  double tot = 0;
  for (int k = 0; k < NUM_MOVES; ++k) tot += p.prob[k];
  double acc = 0;
  for (int k = 0; k < NUM_MOVES; ++k) cum[k] = (acc += p.prob[k] / tot);

  double W = p.hard_weight;
  const double logratio = std::log(p.t1 / p.t0);
  std::vector<Cell> cells, cells2, old_cells;
  cells.reserve(4 * 64 * 32);
  std::vector<int> cand, flips;
  std::vector<uint32_t> seen_pair((size_t)m.sch.n * m.sch.n, 0);
  uint32_t pair_stamp = 0;
  double next_log = p.log_every;
  double T = p.t0;
  long it = 0;
  long infeasible_for = 0;
  double hw_floor = p.hw_min;
  bool repairing = false, repair_tried = false;  // at most one repair per infeasible stretch
  long repair_start = 0;
  double w_before_repair = W;
  const long max_iters = p.time_cooling ? (1L << 62) : p.iters;
  for (; it < max_iters; ++it) {
    if (p.adapt_every && it > 0 && it % p.adapt_every == 0) {
      W = m.hard > 0 ? std::min(p.hw_max, W * p.adapt_up) : std::max(hw_floor, W / p.adapt_up);
      // back to the best feasible solution after `restart_after` iterations without feasibility
      if (repairing) W = p.hw_max;
      if (m.hard > 0) {
        infeasible_for += p.adapt_every;
        if (p.repair_after && !repairing && !repair_tried && infeasible_for >= p.repair_after &&
            (!p.restart_after || infeasible_for < p.restart_after)) {
          repairing = repair_tried = true;
          repair_start = it;
          w_before_repair = W;
          W = p.hw_max;
          ++res.repairs;
        } else if (repairing && it - repair_start >= p.repair_iters) {
          repairing = false;
          W = w_before_repair;
        }
        if (p.restart_after && res.feasible && infeasible_for >= p.restart_after) {
          repairing = repair_tried = false;
          m.set_schedule(res.best);
          wh = m.weighted_hard();
          kh = m.key_hard();
          // each restart doubles the lower bound of the hard weight: on instances where the
          // search keeps losing feasibility it stays closer to the feasible region
          hw_floor = std::min(p.hw_max, hw_floor * 2);
          W = std::max(p.hard_weight, hw_floor);
          infeasible_for = 0;
          ++res.restarts;
        }
      } else {
        infeasible_for = 0;
        repair_tried = false;
      }
    }
    if (repairing && m.hard == 0) {  // repaired: continue from here with the previous weight
      repairing = false;
      W = w_before_repair;
      infeasible_for = 0;
      repair_tried = false;
      ++res.repairs_ok;
    }
    if (p.bump_every && it > 0 && it % p.bump_every == 0) {
      m.bump_violated_hard(1);
      wh = m.weighted_hard();
    }
    if (p.smooth_every && it > 0 && it % p.smooth_every == 0) {
      m.smooth_weights(p.smooth_rho);
      wh = m.weighted_hard();
      kh = m.key_hard();
    }
    if ((it & 1023) == 0) {
      if (!p.time_cooling) T = p.t0 * std::exp(logratio * (double)it / (double)p.iters);
      if (p.time_limit > 0 || p.log_every > 0) {
        double el = elapsed();
        if (p.time_cooling) T = p.t0 * std::exp(logratio * std::min(1.0, el / p.time_limit));
        if (p.time_limit > 0 && el >= p.time_limit) break;
        if (p.log_every > 0 && el >= next_log) {
          std::fprintf(stderr, "  [%s] it=%ld T=%.4g W=%.3g hard=%ld soft=%ld | best %s hard=%ld soft=%ld | %.0fs\n", p.label, it, T,
                       W, m.hard, m.soft, res.feasible ? "feasible" : "infeasible", res.best_hard, res.best_soft, el);
          next_log += p.log_every;
        }
      }
    }
    double r = rng.uniform();
    int k = 0;
    while (k < NUM_MOVES - 1 && r >= cum[k]) ++k;
    const double pt = repairing ? p.repair_target : p.p_target;
    if (pt > 0 && m.hard > 0 && rng.uniform() < pt) {
      if (!targeted_move(m, rng, cells)) continue;
      k = PARTIAL_SWAP_ROUNDS;  // statistics: counted with PartialSwapRounds
    } else if (p.p_target_soft > 0 && rng.uniform() < p.p_target_soft) {
      if (!targeted_soft_move(m, rng, cells)) continue;
      k = PARTIAL_SWAP_ROUNDS;
    } else if (!random_move(k, m.in, m.sch, rng, cells)) {
      continue;
    }
    res.stats.tried[k]++;
    long dh, ds;
    const bool weighted = p.bump_every || p.use_dynw;
    bool accept;
    double df;
    if (p.p_compound > 0 && k != SWAP_HOMES && rng.uniform() < p.p_compound) {
      // compound move: base move, then greedy SwapHomes repair, accepted or undone as a whole
      res.stats.compound++;
      old_cells.clear();
      for (const Cell& c : cells)
        old_cells.push_back(Cell{c.t, c.s, (int8_t)m.sch.o(c.t, c.s), (uint8_t)m.sch.h(c.t, c.s)});
      m.try_move(cells, dh, ds);
      long tdh = dh, tds = ds, twh = m.last_weighted_dhard(), tkh = m.last_key_dhard();
      m.commit();
      cand.clear();
      ++pair_stamp;
      for (const Cell& c : cells) {
        for (int d = -1; d <= 1; ++d) {
          const int s2 = c.s + d;
          if (s2 < 0 || s2 >= m.sch.S) continue;
          const int a = c.t, b = m.sch.o(c.t, s2);
          const int key2 = std::min(a, b) * m.sch.n + std::max(a, b);
          if (seen_pair[key2] == pair_stamp) continue;
          seen_pair[key2] = pair_stamp;
          cand.push_back(key2);
        }
      }
      // random order, at most compound_cap candidates; first improvement, at most
      // compound_steps venue swaps
      const int nc = std::min((int)cand.size(), p.compound_cap);
      for (int i = 0; i < nc; ++i) std::swap(cand[i], cand[i + rng.below((int)cand.size() - i)]);
      cand.resize(nc);
      flips.clear();
      int ci = 0;
      while ((int)flips.size() < p.compound_steps && ci < nc) {
        const int c = cand[ci++];
        mv_swap_homes(m.sch, c / m.sch.n, c % m.sch.n, cells2);
        long dh2, ds2;
        m.try_move(cells2, dh2, ds2);
        const double df2 = W * (double)(weighted ? m.last_weighted_dhard() : dh2) + p.soft_weight * (double)ds2;
        if (df2 < 0) {
          tdh += dh2;
          tds += ds2;
          twh += m.last_weighted_dhard();
          tkh += m.last_key_dhard();
          m.commit();
          flips.push_back(c);
        } else {
          m.rollback();
        }
      }
      df = W * (double)(weighted ? twh : tdh) + p.soft_weight * (double)tds;
      accept = df <= 0 || rng.uniform() < std::exp(-df / T);
      if (accept) {
        wh += twh;
        kh += tkh;
        res.stats.compound_accepted++;
        res.stats.compound_flips += (long)flips.size();
      } else {  // undo: the venue swaps in reverse order (each is its own inverse), then the base
        for (int i = (int)flips.size() - 1; i >= 0; --i) {
          mv_swap_homes(m.sch, flips[i] / m.sch.n, flips[i] % m.sch.n, cells2);
          long dh2, ds2;
          m.try_move(cells2, dh2, ds2);
          m.commit();
        }
        long dh2, ds2;
        m.try_move(old_cells, dh2, ds2);
        m.commit();
      }
    } else {
      m.try_move(cells, dh, ds);
      df = W * (double)(weighted ? m.last_weighted_dhard() : dh) + p.soft_weight * (double)ds;
      accept = df <= 0 || rng.uniform() < std::exp(-df / T);
      if (accept) {
        wh += m.last_weighted_dhard();
        kh += m.last_key_dhard();
        m.commit();
      } else {
        m.rollback();
      }
    }
    if (accept) {
      res.stats.accepted[k]++;
      if (df < 0) res.stats.improved[k]++;
      const long key = p.best_weighted ? (m.keyw.empty() ? wh : kh) : m.hard;
      bool better = m.hard == 0 ? (!res.feasible || m.soft < res.best_soft)
                                : (!res.feasible && (key < best_key || (key == best_key && m.soft < res.best_soft)));
      if (better || (p.best_weighted && key < best_key)) {
        best_key = key;
        res.best = m.sch;
        res.best_hard = m.hard;
        res.best_soft = m.soft;
        res.feasible = m.hard == 0;
        if ((res.feasible || (p.best_weighted && key == 0)) && p.stop_when_feasible) {
          ++it;
          break;
        }
      }
    }
  }
  res.stats.iters = it;
  res.stats.seconds = elapsed();
  return res;
}

double worsening_quantile(Model& m, const SAParams& p, Rng& rng, int samples, double q) {
  double tot = 0;
  for (int k = 0; k < NUM_MOVES; ++k) tot += p.prob[k];
  std::vector<Cell> cells;
  std::vector<double> d;
  for (int i = 0; i < samples; ++i) {
    double r = rng.uniform() * tot;
    int k = 0;
    while (k < NUM_MOVES - 1 && r >= p.prob[k]) r -= p.prob[k++];
    if (!random_move(k, m.in, m.sch, rng, cells)) continue;
    long dh, ds;
    m.try_move(cells, dh, ds);
    m.rollback();
    if (dh != 0) continue;  // soft scale only: moves that do not change the hard cost
    double df = p.soft_weight * (double)ds;
    if (df > 0) d.push_back(df);
  }
  if (d.empty()) return 0;
  std::sort(d.begin(), d.end());
  return d[std::min(d.size() - 1, (size_t)(q * (double)d.size()))];
}

}  // namespace itc
