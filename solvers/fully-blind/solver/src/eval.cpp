#include "eval.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

namespace itc {

namespace {

// Table view: games[s] = list of (home, away) in slot s.
struct Table {
  int n, S;
  std::vector<std::vector<std::pair<int, int>>> games;
  std::vector<std::vector<int>> opp;   // opp[t][s]
  std::vector<std::vector<int>> isH;   // 1 if t at home in s
};

Table make_table(const Schedule& sc) {
  Table tb{sc.n, sc.S, {}, {}, {}};
  tb.games.assign(sc.S, {});
  tb.opp.assign(sc.n, std::vector<int>(sc.S, -1));
  tb.isH.assign(sc.n, std::vector<int>(sc.S, 0));
  for (auto& g : sc.games()) {
    tb.games[g.slot].push_back({g.home, g.away});
    tb.opp[g.home][g.slot] = g.away;
    tb.opp[g.away][g.slot] = g.home;
    tb.isH[g.home][g.slot] = 1;
  }
  return tb;
}

bool mode_ok(HMode m, bool at_home) {
  return m == HMode::HA || (m == HMode::H && at_home) || (m == HMode::A && !at_home);
}

long pos(long x) { return x > 0 ? x : 0; }

std::vector<int> uniq(const std::vector<int>& v) {
  std::set<int> s(v.begin(), v.end());
  return std::vector<int>(s.begin(), s.end());
}

// Number of games of team t in slot s matching the mode against a team of `against`.
int games_against(const Table& tb, int t, int s, HMode m, const std::set<int>& against) {
  int o = tb.opp[t][s];
  if (o < 0 || !against.count(o)) return 0;
  return mode_ok(m, tb.isH[t][s]) ? 1 : 0;
}

// Break of team t in slot s (s >= 1): same venue as in slot s-1. Returns 'H', 'A' or 0.
char brk(const Table& tb, int t, int s) {
  if (s < 1) return 0;
  if (tb.isH[t][s] && tb.isH[t][s - 1]) return 'H';
  if (!tb.isH[t][s] && !tb.isH[t][s - 1]) return 'A';
  return 0;
}

long deviation(const Table& tb, const Constraint& c) {
  const int S = tb.S;
  std::set<int> T2(c.teams2.begin(), c.teams2.end());
  std::set<int> SL(c.slots.begin(), c.slots.end());
  long dev = 0;
  switch (c.type) {
    case CType::CA1:
      for (int t : std::set<int>(c.teams1.begin(), c.teams1.end())) {
        long cnt = 0;
        for (int s : SL) cnt += mode_ok(c.mode, tb.isH[t][s]) ? 1 : 0;
        dev += pos(cnt - c.max) + pos(c.min - cnt);
      }
      break;
    case CType::CA2:
      for (int t : std::set<int>(c.teams1.begin(), c.teams1.end())) {
        long cnt = 0;
        for (int s : SL) cnt += games_against(tb, t, s, c.mode, T2);
        dev += pos(cnt - c.max) + pos(c.min - cnt);
      }
      break;
    case CType::CA3:
      for (int t : std::set<int>(c.teams1.begin(), c.teams1.end())) {
        for (int w = 0; w + c.intp <= S; ++w) {
          long cnt = 0;
          for (int s = w; s < w + c.intp; ++s) cnt += games_against(tb, t, s, c.mode, T2);
          dev += pos(cnt - c.max) + pos(c.min - cnt);
        }
      }
      break;
    case CType::CA4: {
      std::set<int> T1(c.teams1.begin(), c.teams1.end());
      auto count_slot = [&](int s) {
        long cnt = 0;
        for (auto& [h, a] : tb.games[s]) {
          bool hh = T1.count(h) && T2.count(a);  // game (i,j), i in teams1, j in teams2
          bool aa = T1.count(a) && T2.count(h);  // game (j,i)
          if (c.mode == HMode::H) cnt += hh;
          else if (c.mode == HMode::A) cnt += aa;
          else cnt += (hh ? 1 : 0) + (aa ? 1 : 0);
        }
        return cnt;
      };
      if (c.every) {
        for (int s : SL) {
          long cnt = count_slot(s);
          dev += pos(cnt - c.max) + pos(c.min - cnt);
        }
      } else {
        long cnt = 0;
        for (int s : SL) cnt += count_slot(s);
        dev += pos(cnt - c.max) + pos(c.min - cnt);
      }
      break;
    }
    case CType::GA1: {
      long cnt = 0;
      for (int s : SL)
        for (auto& [h, a] : tb.games[s])
          for (auto& m : c.meetings)
            if (m.first == h && m.second == a) ++cnt;
      dev += pos(c.min - cnt) + pos(cnt - c.max);
      break;
    }
    case CType::BR1:
      for (int t : std::set<int>(c.teams1.begin(), c.teams1.end())) {
        long cnt = 0;
        for (int s : SL) {
          char b = brk(tb, t, s);
          if (b && (c.mode == HMode::HA || (c.mode == HMode::H && b == 'H') || (c.mode == HMode::A && b == 'A'))) ++cnt;
        }
        dev += pos(cnt - c.intp);
      }
      break;
    case CType::BR2: {
      long cnt = 0;
      for (int t : std::set<int>(c.teams1.begin(), c.teams1.end()))
        for (int s : SL)
          if (brk(tb, t, s)) ++cnt;
      dev += pos(cnt - c.intp);
      break;
    }
    case CType::FA2: {
      std::vector<int> T = uniq(c.teams1);
      for (size_t a = 0; a < T.size(); ++a)
        for (size_t b = a + 1; b < T.size(); ++b) {
          long worst = 0;
          int hi = 0, hj = 0;
          for (int s = 0; s < S; ++s) {
            hi += tb.isH[T[a]][s];
            hj += tb.isH[T[b]][s];
            if (SL.count(s)) worst = std::max<long>(worst, std::abs(hi - hj));
          }
          dev += pos(worst - c.intp);
        }
      break;
    }
    case CType::SE1: {
      std::vector<int> T = uniq(c.teams1);
      for (size_t a = 0; a < T.size(); ++a)
        for (size_t b = a + 1; b < T.size(); ++b) {
          std::vector<int> when;
          for (int s = 0; s < S; ++s)
            if (tb.opp[T[a]][s] == T[b]) when.push_back(s);
          for (size_t k = 1; k < when.size(); ++k) dev += pos(c.min - (when[k] - when[k - 1] - 1));
        }
      break;
    }
  }
  return dev;
}

}  // namespace

Evaluation evaluate(const Instance& in, const Schedule& sc) {
  Evaluation ev;
  ev.structure = sc.structural_error(in);
  Table tb = make_table(sc);
  for (auto& c : in.cons) {
    long d = deviation(tb, c);
    long cost = d * c.penalty;
    ev.per_constraint.push_back({c.index, d, cost});
    if (c.hard) ev.infeasibility += cost;
    else ev.objective += cost;
  }
  return ev;
}

std::string report(const Instance& in, const Evaluation& ev, bool list_violations) {
  std::ostringstream o;
  o << "instance: " << in.name << "\n";
  o << "structure: " << (ev.structure.empty() ? "ok" : ev.structure) << "\n";
  o << "infeasibility: " << ev.infeasibility << "\n";
  o << "objective: " << ev.objective << "\n";
  std::map<std::string, std::pair<long, long>> by_type;  // type/kind -> (count violated, cost)
  for (auto& r : ev.per_constraint) {
    if (r.cost == 0) continue;
    const auto& c = in.cons[r.index];
    auto& e = by_type[std::string(ctype_name(c.type)) + (c.hard ? " HARD" : " SOFT")];
    e.first++;
    e.second += r.cost;
  }
  for (auto& [k, v] : by_type) o << "  " << k << ": " << v.first << " violated, cost " << v.second << "\n";
  if (list_violations)
    for (auto& r : ev.per_constraint)
      if (r.cost != 0)
        o << "  dev=" << r.deviation << " cost=" << r.cost << " " << in.cons[r.index].xml << "\n";
  return o.str();
}

}  // namespace itc
