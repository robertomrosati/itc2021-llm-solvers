#include "moves.h"

namespace itc {

namespace {
inline Cell cell(int t, int s, int o, bool h) { return Cell{(int8_t)t, (int8_t)s, (int8_t)o, (uint8_t)h}; }
inline bool same_half(const Instance& in, int a, int b) { return (a < in.half()) == (b < in.half()); }
}  // namespace

bool mv_swap_homes(const Schedule& sc, int i, int j, std::vector<Cell>& out) {
  out.clear();
  if (i == j) return false;
  int s1 = sc.slot(i, j), s2 = sc.slot(j, i);
  out.push_back(cell(i, s1, j, false));
  out.push_back(cell(j, s1, i, true));
  out.push_back(cell(i, s2, j, true));
  out.push_back(cell(j, s2, i, false));
  return true;
}

bool mv_swap_rounds(const Instance& in, const Schedule& sc, int s1, int s2, std::vector<Cell>& out) {
  out.clear();
  if (s1 == s2) return false;
  if (in.phased && !same_half(in, s1, s2)) return false;
  for (int t = 0; t < sc.n; ++t) {
    out.push_back(cell(t, s1, sc.o(t, s2), sc.h(t, s2)));
    out.push_back(cell(t, s2, sc.o(t, s1), sc.h(t, s1)));
  }
  return true;
}

bool mv_swap_teams(const Schedule& sc, int i, int j, std::vector<Cell>& out) {
  out.clear();
  if (i == j) return false;
  for (int s = 0; s < sc.S; ++s) {
    int oi = sc.o(i, s), oj = sc.o(j, s);
    if (oi == j) continue;
    bool hi = sc.h(i, s), hj = sc.h(j, s);
    out.push_back(cell(i, s, oj, hj));
    out.push_back(cell(j, s, oi, hi));
    out.push_back(cell(oi, s, j, !hi));
    out.push_back(cell(oj, s, i, !hj));
  }
  return true;
}

bool mv_partial_swap_rounds(const Instance& in, const Schedule& sc, int t, int s1, int s2, std::vector<Cell>& out) {
  out.clear();
  if (s1 == s2) return false;
  if (in.phased && !same_half(in, s1, s2)) return false;
  int x = t;
  do {
    int y = sc.o(x, s1);
    out.push_back(cell(x, s1, sc.o(x, s2), sc.h(x, s2)));
    out.push_back(cell(x, s2, sc.o(x, s1), sc.h(x, s1)));
    out.push_back(cell(y, s1, sc.o(y, s2), sc.h(y, s2)));
    out.push_back(cell(y, s2, sc.o(y, s1), sc.h(y, s1)));
    x = sc.o(y, s2);
  } while (x != t);
  return true;
}

// Phased instances: the chain is built inside the half that contains s, on opponents only
// (ignoring venues), so that every pair still meets once in each half. Afterwards, team i
// meets each opponent x of the chain with the venue that j had against x, and vice versa;
// where these differ, the venue of the game i-x and of the game j-x in the other half is
// flipped, so that every ordered pair still occurs exactly once.
static bool partial_swap_teams_phased(const Instance& in, const Schedule& sc, int i, int j, int s,
                                      std::vector<Cell>& out) {
  const int hf = in.half();
  const bool first = s < hf;
  auto in_half = [&](int r) { return (r < hf) == first; };
  int rounds[kMaxSlots];
  int nr = 0;
  int cur = s;
  for (;;) {
    rounds[nr++] = cur;
    int oj = sc.o(j, cur);
    int r = sc.slot(i, oj);
    if (!in_half(r)) r = sc.slot(oj, i);
    if (r == s) break;
    cur = r;
  }
  for (int k = 0; k < nr; ++k) {
    int r = rounds[k];
    int oi = sc.o(i, r), oj = sc.o(j, r);
    bool hi = sc.h(i, r), hj = sc.h(j, r);
    out.push_back(cell(i, r, oj, hj));
    out.push_back(cell(j, r, oi, hi));
    out.push_back(cell(oi, r, j, !hi));
    out.push_back(cell(oj, r, i, !hj));
    // x = oj: i's new venue against x is hj; i's old venue against x (in this half) is the
    // venue of the game i-x in this half.
    int x = oj;
    int ri = sc.slot(i, x);
    if (!in_half(ri)) ri = sc.slot(x, i);
    bool hix = sc.h(i, ri);  // old venue of i against x in this half
    if (hix != hj) {
      int oi_slot = sc.slot(i, x);
      if (in_half(oi_slot)) oi_slot = sc.slot(x, i);  // game i-x in the other half
      out.push_back(cell(i, oi_slot, x, !sc.h(i, oi_slot)));
      out.push_back(cell(x, oi_slot, i, !sc.h(x, oi_slot)));
      int oj_slot = sc.slot(j, x);
      if (in_half(oj_slot)) oj_slot = sc.slot(x, j);  // game j-x in the other half
      out.push_back(cell(j, oj_slot, x, !sc.h(j, oj_slot)));
      out.push_back(cell(x, oj_slot, j, !sc.h(x, oj_slot)));
    }
  }
  return true;
}

bool mv_partial_swap_teams(const Instance& in, const Schedule& sc, int i, int j, int s, std::vector<Cell>& out) {
  out.clear();
  if (i == j || sc.o(i, s) == j) return false;
  if (in.phased) return partial_swap_teams_phased(in, sc, i, j, s, out);
  int rounds[kMaxSlots];
  int nr = 0;
  int cur = s;
  for (;;) {
    rounds[nr++] = cur;
    int oj = sc.o(j, cur);
    bool hj = sc.h(j, cur);
    int r = hj ? sc.slot(i, oj) : sc.slot(oj, i);
    if (r == s) break;
    cur = r;
  }
  for (int k = 0; k < nr; ++k) {
    int r = rounds[k];
    int oi = sc.o(i, r), oj = sc.o(j, r);
    bool hi = sc.h(i, r), hj = sc.h(j, r);
    out.push_back(cell(i, r, oj, hj));
    out.push_back(cell(j, r, oi, hi));
    out.push_back(cell(oi, r, j, !hi));
    out.push_back(cell(oj, r, i, !hj));
  }
  return true;
}

}  // namespace itc
