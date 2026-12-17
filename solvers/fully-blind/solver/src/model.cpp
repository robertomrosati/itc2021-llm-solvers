#include "model.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <set>
#include <stdexcept>

namespace itc {

namespace {
std::vector<int> uniq(const std::vector<int>& v) {
  std::set<int> s(v.begin(), v.end());
  return std::vector<int>(s.begin(), s.end());
}
uint64_t smask(const std::vector<int>& v) {
  uint64_t m = 0;
  for (int s : v) m |= 1ULL << s;
  return m;
}
uint32_t tmask(const std::vector<int>& v) {
  uint32_t m = 0;
  for (int t : v) m |= 1U << t;
  return m;
}
inline long pos(long x) { return x > 0 ? x : 0; }
inline int pc(uint64_t x) { return std::popcount(x); }
}  // namespace

Model::Model(const Instance& inst) : in(inst), sch(inst.n, inst.S) {
  const int n = in.n, S = in.S;
  const uint64_t all = sch.all_slots();
  index_.assign(n, {});
  for (auto& c : in.cons) {
    cons_units_begin.push_back((int)units.size());
    Unit base;
    base.type = c.type;
    base.hard = c.hard;
    base.w = c.penalty;
    base.cidx = c.index;
    base.mode = c.mode;
    base.every = c.every;
    base.slots = smask(c.slots);
    base.sl = uniq(c.slots);
    base.T2 = tmask(c.teams2);
    base.list2 = uniq(c.teams2);
    base.mn = c.min;
    base.mx = c.max;
    base.intp = c.intp;
    const uint32_t allt = n >= 32 ? ~0U : ((1U << n) - 1);
    // home_only: the unit reads only venues (CA1, BR1, BR2, FA2).
    auto add = [&](Unit u, const std::vector<int>& teams, uint64_t dep, bool home_only = false, uint32_t opps = ~0U) {
      int id = (int)units.size();
      units.push_back(std::move(u));
      for (int t : teams) index_[t].push_back({id, home_only, opps & allt, dep});
    };
    switch (c.type) {
      case CType::CA1:
        for (int t : uniq(c.teams1)) {
          Unit u = base;
          u.t = t;
          add(u, {t}, u.slots, true);
        }
        break;
      case CType::CA2:
        for (int t : uniq(c.teams1)) {
          Unit u = base;
          u.t = t;
          add(u, {t}, u.slots, false, u.T2);
        }
        break;
      case CType::CA3:
        for (int t : uniq(c.teams1)) {
          Unit u = base;
          u.t = t;
          add(u, {t}, all, false, u.T2);
        }
        break;
      case CType::BR1:
        for (int t : uniq(c.teams1)) {
          Unit u = base;
          u.t = t;
          add(u, {t}, (u.slots | (u.slots >> 1)) & all, true);
        }
        break;
      case CType::CA4: {
        Unit u = base;
        u.list1 = uniq(c.teams1);
        // Counting goes through the cells of teams1 (H/A) and, for HA, also of teams2.
        std::vector<int> dep = u.list1;
        add(u, dep, u.slots, false, u.T2);
        break;
      }
      case CType::GA1: {
        Unit u = base;
        u.meet = c.meetings;
        std::vector<int> hs;
        uint32_t aw = 0;
        for (auto& m : c.meetings) {
          hs.push_back(m.first);
          aw |= 1U << m.second;
        }
        add(u, uniq(hs), u.slots, false, aw);
        break;
      }
      case CType::BR2: {
        Unit u = base;
        u.list1 = uniq(c.teams1);
        add(u, u.list1, (u.slots | (u.slots >> 1)) & all, true);
        break;
      }
      case CType::FA2: {
        auto T = uniq(c.teams1);
        int maxs = base.sl.empty() ? 0 : base.sl.back();
        uint64_t dep = (maxs + 1 >= 64) ? ~0ULL : ((1ULL << (maxs + 1)) - 1);
        std::vector<uint64_t> pre;
        for (int s : base.sl) pre.push_back(s + 1 >= 64 ? ~0ULL : ((1ULL << (s + 1)) - 1));
        for (size_t a = 0; a < T.size(); ++a)
          for (size_t b = a + 1; b < T.size(); ++b) {
            Unit u = base;
            u.t = T[a];
            u.u = T[b];
            u.prefix = pre;
            add(u, {T[a], T[b]}, dep & all, true);
          }
        break;
      }
      case CType::SE1: {
        auto T = uniq(c.teams1);
        for (size_t a = 0; a < T.size(); ++a)
          for (size_t b = a + 1; b < T.size(); ++b) {
            Unit u = base;
            u.t = T[a];
            u.u = T[b];
            index_[T[a]].push_back({(int)units.size(), false, 1U << T[b], all});
            units.push_back(u);
          }
        break;
      }
    }
  }
  cons_units_begin.push_back((int)units.size());
  cell_index_.assign(n * S, {});
  for (int t = 0; t < n; ++t)
    for (const Dep& d : index_[t])
      for (int s = 0; s < S; ++s)
        if ((d.slots >> s) & 1ULL) cell_index_[t * S + s].push_back({d.uid, d.home_only, d.opps});
  cost.assign(units.size(), 0);
  newcost_.assign(units.size(), 0);
  stamp_.assign(units.size(), 0);
  dynw.assign(units.size(), 1);
  changed_.assign(n, 0);
  home_changed_.assign(n, 0);
  opp_touched_.assign(n, 0);
  (void)S;
}

long Model::unit_dev(const Unit& u) const {
  const Schedule& sc = sch;
  const int n = sc.n;
  switch (u.type) {
    case CType::CA1: {
      uint64_t hm = sc.home[u.t];
      long cnt = u.mode == HMode::H ? pc(hm & u.slots) : u.mode == HMode::A ? pc(~hm & u.slots) : pc(u.slots);
      return pos(cnt - u.mx) + pos(u.mn - cnt);
    }
    case CType::CA2:
    case CType::CA3: {
      uint64_t m = 0;
      const int t = u.t;
      for (int o : u.list2) {
        if (o == t) continue;
        if (u.mode != HMode::A) m |= 1ULL << sc.slot_of[t * n + o];
        if (u.mode != HMode::H) m |= 1ULL << sc.slot_of[o * n + t];
      }
      if (u.type == CType::CA2) {
        long cnt = pc(m & u.slots);
        return pos(cnt - u.mx) + pos(u.mn - cnt);
      }
      long dev = 0;
      const uint64_t win = (1ULL << u.intp) - 1;
      for (int w = 0; w + u.intp <= sc.S; ++w) {
        long cnt = pc((m >> w) & win);
        dev += pos(cnt - u.mx) + pos(u.mn - cnt);
      }
      return dev;
    }
    case CType::CA4: {
      if (!u.every) {
        long cnt = 0;
        for (int i : u.list1)
          for (int j : u.list2) {
            if (i == j) continue;
            if (u.mode != HMode::A) cnt += (u.slots >> sc.slot_of[i * n + j]) & 1ULL;
            if (u.mode != HMode::H) cnt += (u.slots >> sc.slot_of[j * n + i]) & 1ULL;
          }
        return pos(cnt - u.mx) + pos(u.mn - cnt);
      }
      long dev = 0;
      for (int s : u.sl) {
        long cnt = 0;
        for (int i : u.list1) {
          int o = sc.o(i, s);
          if (!((u.T2 >> o) & 1U)) continue;
          bool hm = sc.h(i, s);
          if (u.mode == HMode::H) cnt += hm;
          else if (u.mode == HMode::A) cnt += !hm;
          else cnt += 1;
        }
        dev += pos(cnt - u.mx) + pos(u.mn - cnt);
      }
      return dev;
    }
    case CType::GA1: {
      long cnt = 0;
      for (auto& [h, a] : u.meet) cnt += (u.slots >> sc.slot_of[h * n + a]) & 1ULL;
      return pos(u.mn - cnt) + pos(cnt - u.mx);
    }
    case CType::BR1: {
      const uint64_t all = sc.all_slots();
      uint64_t h = sc.home[u.t], hp = h << 1;
      uint64_t valid = all & ~1ULL;
      uint64_t b;
      if (u.mode == HMode::H) b = h & hp;
      else if (u.mode == HMode::A) b = ~h & ~hp;
      else b = ~(h ^ hp);
      long cnt = pc(b & valid & u.slots);
      return pos(cnt - u.intp);
    }
    case CType::BR2: {
      const uint64_t all = sc.all_slots();
      uint64_t valid = all & ~1ULL & u.slots;
      long cnt = 0;
      for (int t : u.list1) {
        uint64_t h = sc.home[t];
        cnt += pc(~(h ^ (h << 1)) & valid);
      }
      return pos(cnt - u.intp);
    }
    case CType::FA2: {
      uint64_t hi = sc.home[u.t], hj = sc.home[u.u];
      long worst = 0;
      for (uint64_t p : u.prefix) {
        long d = std::labs((long)pc(hi & p) - (long)pc(hj & p));
        if (d > worst) worst = d;
      }
      return pos(worst - u.intp);
    }
    case CType::SE1: {
      int a = sc.slot_of[u.t * n + u.u], b = sc.slot_of[u.u * n + u.t];
      int gap = std::abs(a - b) - 1;
      return pos(u.mn - gap);
    }
  }
  return 0;
}

void Model::viol_update(int uid) {
  bool v = units[uid].hard && cost[uid] > 0;
  int p = viol_pos_[uid];
  if (v && p < 0) {
    viol_pos_[uid] = (int)viol_.size();
    viol_.push_back(uid);
  } else if (!v && p >= 0) {
    int last = viol_.back();
    viol_[p] = last;
    viol_pos_[last] = p;
    viol_.pop_back();
    viol_pos_[uid] = -1;
  }
}

void Model::set_schedule(const Schedule& s) {
  sch = s;
  hard = soft = 0;
  viol_.clear();
  viol_pos_.assign(units.size(), -1);
  for (size_t i = 0; i < units.size(); ++i) {
    cost[i] = unit_cost(units[i]);
    if (units[i].hard) hard += cost[i];
    else soft += cost[i];
    viol_update((int)i);
  }
}

void Model::try_move(const std::vector<Cell>& cells, long& dhard, long& dsoft) {
  undo_.clear();
  for (auto& c : cells) undo_.push_back({c.t, c.s, (int8_t)sch.o(c.t, c.s), (uint8_t)sch.h(c.t, c.s)});
  for (auto& c : cells) sch.set(c.t, c.s, c.o, c.h);
  ++cur_stamp_;
  if (cur_stamp_ == 0) {
    std::fill(stamp_.begin(), stamp_.end(), 0);
    cur_stamp_ = 1;
  }
  touched_.clear();
  const int S = sch.S;
  for (size_t k = 0; k < cells.size(); ++k) {
    const Cell& c = cells[k];
    const Cell& old = undo_[k];
    bool home_changed = old.h != c.h;
    if (!home_changed && old.o == c.o) continue;
    uint32_t ot = (1U << old.o) | (1U << c.o);
    for (const CellDep& d : cell_index_[c.t * S + c.s]) {
      if (d.home_only ? !home_changed : !(d.opps & ot)) continue;
      if (stamp_[d.uid] == cur_stamp_) continue;
      stamp_[d.uid] = cur_stamp_;
      touched_.push_back(d.uid);
    }
  }
  dhard = dsoft = 0;
  dwh_ = 0;
  dkw_ = 0;
  const bool kw = !keyw.empty();
  for (int uid : touched_) {
    long nc = unit_cost(units[uid]);
    newcost_[uid] = nc;
    long d = nc - cost[uid];
    if (units[uid].hard) {
      dhard += d;
      dwh_ += d * dynw[uid];
      if (kw) dkw_ += d * keyw[uid];
    } else {
      dsoft += d;
    }
  }
}

void Model::commit() {
  for (int uid : touched_) {
    long d = newcost_[uid] - cost[uid];
    if (units[uid].hard) hard += d;
    else soft += d;
    cost[uid] = newcost_[uid];
    if (units[uid].hard) viol_update(uid);
  }
  touched_.clear();
}

void Model::rollback() {
  for (auto& c : undo_) sch.set(c.t, c.s, c.o, c.h);
  touched_.clear();
}

long Model::weighted_hard() const {
  long r = 0;
  for (size_t i = 0; i < units.size(); ++i)
    if (units[i].hard) r += cost[i] * dynw[i];
  return r;
}

long Model::key_hard() const {
  long r = 0;
  for (size_t i = 0; i < units.size(); ++i)
    if (units[i].hard) r += cost[i] * (keyw.empty() ? dynw[i] : keyw[i]);
  return r;
}

void Model::bump_violated_hard(int by) {
  for (size_t i = 0; i < units.size(); ++i)
    if (units[i].hard && cost[i] > 0 && dynw[i] > 0) dynw[i] += by;
}

void Model::smooth_weights(double rho) {
  for (size_t i = 0; i < units.size(); ++i)
    if (units[i].hard && dynw[i] > 1) dynw[i] = 1 + (int)(rho * (double)(dynw[i] - 1));
}

void Model::reset_weights() { std::fill(dynw.begin(), dynw.end(), 1); }

bool Model::check(long* h, long* s) const {
  long hh = 0, ss = 0;
  bool ok = true;
  for (size_t i = 0; i < units.size(); ++i) {
    long c = unit_cost(units[i]);
    if (c != cost[i]) ok = false;
    if (units[i].hard) hh += c;
    else ss += c;
  }
  if (hh != hard || ss != soft) ok = false;
  if (h) *h = hh;
  if (s) *s = ss;
  return ok;
}

}  // namespace itc
