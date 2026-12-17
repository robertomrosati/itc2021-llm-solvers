#include "moves.h"

#include <algorithm>
#include <cstdlib>

namespace itc {

Mover::Mover(const Model& m, const State& s, std::mt19937_64& r) : M(m), st(s), rng(r), n(m.n), S(m.S) {
    mark.assign(n, 0);
}

int Mover::other_slot(int s) {
    if (M.phased) {
        int half = n - 1, base = s < half ? 0 : half;
        int t = base + rand_int(half - 1);
        return t >= s ? t + 1 : t;
    }
    int t = rand_int(S - 1);
    return t >= s ? t + 1 : t;
}

void Mover::swap_homes(int i, int j) {
    clear();
    int s1 = st.slot(i, j), s2 = st.slot(j, i);
    rem = {{i, j, s1}, {j, i, s2}};
    add = {{i, j, s2}, {j, i, s1}};
}

void Mover::swap_rounds(int s1, int s2) {
    clear();
    for (int t = 0; t < n; ++t) {
        if (st.home(t, s1)) {
            int o = st.opp(t, s1);
            rem.push_back({t, o, s1});
            add.push_back({t, o, s2});
        }
        if (st.home(t, s2)) {
            int o = st.opp(t, s2);
            rem.push_back({t, o, s2});
            add.push_back({t, o, s1});
        }
    }
}

void Mover::swap_teams(int i, int j) {
    clear();
    for (int s = 0; s < S; ++s) {
        int a = st.opp(i, s);
        if (a == j) continue;
        int b = st.opp(j, s);
        if (st.home(i, s)) {
            rem.push_back({i, a, s});
            add.push_back({j, a, s});
        } else {
            rem.push_back({a, i, s});
            add.push_back({a, j, s});
        }
        if (st.home(j, s)) {
            rem.push_back({j, b, s});
            add.push_back({i, b, s});
        } else {
            rem.push_back({b, j, s});
            add.push_back({b, i, s});
        }
    }
}

void Mover::kempe(int t, int s1, int s2) {
    clear();
    ++stamp;
    int u = t;
    cycle.clear();
    while (mark[u] != stamp) {
        mark[u] = stamp;
        cycle.push_back(u);
        int v = st.opp(u, s1);
        mark[v] = stamp;
        cycle.push_back(v);
        u = st.opp(v, s2);
    }
    for (int a : cycle) {
        if (st.home(a, s1)) {
            int o = st.opp(a, s1);
            rem.push_back({a, o, s1});
            add.push_back({a, o, s2});
        }
        if (st.home(a, s2)) {
            int o = st.opp(a, s2);
            rem.push_back({a, o, s2});
            add.push_back({a, o, s1});
        }
    }
}

void Mover::random(const MoveMix& w) {
    double r = rand_unit() * (w.homes + w.kempe + w.rounds + w.teams);
    if (r < w.homes) {
        int i = rand_int(n), j = rand_int(n - 1);
        if (j >= i) ++j;
        swap_homes(i, j);
    } else if ((r -= w.homes) < w.kempe) {
        int s1 = rand_int(S);
        kempe(rand_int(n), s1, other_slot(s1));
    } else if ((r -= w.kempe) < w.rounds) {
        int s1 = rand_int(S);
        swap_rounds(s1, other_slot(s1));
    } else if (w.pteams <= 0 || r - w.rounds < w.teams) {
        int i = rand_int(n), j = rand_int(n - 1);
        if (j >= i) ++j;
        swap_teams(i, j);
    } else {
        for (int tries = 0; tries < 8; ++tries) {
            int i = rand_int(n), j = rand_int(n - 1);
            if (j >= i) ++j;
            if (partial_swap_teams(i, j, rand_int(S))) return;
        }
        int s1 = rand_int(S);
        kempe(rand_int(n), s1, other_slot(s1));
    }
}

bool Mover::partial_swap_teams(int t1, int t2, int s) {
    if (st.opp(t1, s) == t2) return false;
    // Slot r -> the slot where t1 plays t2's game of slot r (same opponent and venue); a
    // permutation of the slots without the mutual games, so the chain closes at s.
    chain.clear();
    int r = s;
    do {
        chain.push_back(r);
        int b = st.opp(t2, r);
        r = st.home(t2, r) ? st.slot(t1, b) : st.slot(b, t1);
    } while (r != s);
    clear();
    for (int q : chain) {
        int a = st.opp(t1, q), b = st.opp(t2, q);
        if (st.home(t1, q)) {
            rem.push_back({t1, a, q});
            add.push_back({t2, a, q});
        } else {
            rem.push_back({a, t1, q});
            add.push_back({a, t2, q});
        }
        if (st.home(t2, q)) {
            rem.push_back({t2, b, q});
            add.push_back({t1, b, q});
        } else {
            rem.push_back({b, t2, q});
            add.push_back({b, t1, q});
        }
    }
    if (M.phased) {
        const int half = n - 1;
        for (const Placement& p : add) {
            int other = st.slot(p.j, p.i);
            for (const Placement& o : rem)
                if (o.i == p.j && o.j == p.i) other = -1;
            for (const Placement& o : add)
                if (o.i == p.j && o.j == p.i) other = o.s;
            if (other >= 0 && (other < half) == (p.s < half)) {
                clear();
                return false;
            }
        }
    }
    return true;
}

void Mover::focused_hard(const MoveMix& w) {
    const auto& viol = st.violated();
    int c = viol[rand_int(static_cast<int>(viol.size()))];
    const Counter& k = M.counters[c];
    const int b = M.cev_start[c], e = M.cev_start[c + 1];
    bool too_many = true;  // otherwise too few (GA1 min)
    {
        // infer the direction from a sample of events
        int active = 0, total = std::min(e - b, 64);
        for (int q = 0; q < total; ++q) {
            int ev = M.cev_list[b + q];
            if (ev >= 0 && st.slot(ev / (n * S), (ev / S) % n) == ev % S) ++active;
        }
        too_many = !(k.lo > 0 && active <= k.lo);
    }
    focused_counter(c, too_many, w);
}

void Mover::focused_soft(const MoveMix& w) {
    const auto& vs = st.violated_soft();
    std::vector<int> se;  // violated soft SE1 constraints; few per instance
    for (size_t e = 0; e < M.se1.size(); ++e)
        if (!M.se1[e].hard && st.se1_dev(static_cast<int>(e)) > 0) se.push_back(static_cast<int>(e));
    const int nc = static_cast<int>(vs.size()), total = nc + static_cast<int>(se.size());
    if (total == 0) {
        random(w);
        return;
    }
    // Tournament of 3 on the cost: biased towards expensive constraints, O(1) per move.
    int pick = -1;
    long best = -1;
    for (int k = 0; k < 3; ++k) {
        int x = rand_int(total);
        long cost;
        if (x < nc) {
            const Counter& ct = M.counters[vs[x]];
            cost = static_cast<long>(counter_dev(ct, st.value(vs[x]))) * ct.pen;
        } else {
            const SE1c& sc = M.se1[se[x - nc]];
            cost = static_cast<long>(st.se1_dev(se[x - nc])) * sc.pen;
        }
        if (cost > best) best = cost, pick = x;
    }
    if (pick < nc) {
        int c = vs[pick];
        focused_counter(c, st.value(c) > M.counters[c].hi, w);
    } else if (!se1_move(se[pick - nc])) {
        random(w);
    }
}

// Moves one game of a pair of an SE1 constraint that is played too close to the other.
bool Mover::se1_move(int e) {
    const SE1c& c = M.se1[e];
    const int k = static_cast<int>(c.teams.size());
    if (k < 2) return false;
    for (int tries = 0; tries < 16; ++tries) {
        int a = c.teams[rand_int(k)], b = c.teams[rand_int(k)];
        if (a == b) continue;
        int s1 = st.slot(a, b), s2 = st.slot(b, a);
        if (std::abs(s1 - s2) - 1 >= c.min) continue;
        // move the game of slot `from`, keeping the other at `fixed`
        int from = s1, fixed = s2;
        if (rand_unit() < 0.5) std::swap(from, fixed);
        int lo = 0, hi = S;  // allowed slots for the moved game
        if (M.phased) {
            int half = n - 1;
            lo = from < half ? 0 : half;
            hi = lo + half;
        }
        for (int t = 0; t < 8; ++t) {
            int to = lo + rand_int(hi - lo);
            if (to != from && std::abs(to - fixed) - 1 >= c.min) {
                kempe(a, from, to);
                return true;
            }
        }
    }
    return false;
}

void Mover::focused_counter(int c, bool too_many, const MoveMix& w) {
    const int b = M.cev_start[c], e = M.cev_start[c + 1];
    for (int tries = 0; tries < 32 && e > b; ++tries) {
        int ev = M.cev_list[b + rand_int(e - b)];
        double r = rand_unit();
        if (ev >= 0) {
            int i = ev / (n * S), j = (ev / S) % n, s = ev % S;
            bool active = st.slot(i, j) == s;
            if (too_many && active) {
                if (r < 0.45) kempe(i, s, other_slot(s));
                else if (r < 0.8) swap_homes(i, j);
                else {
                    int x = rand_int(n - 1);
                    if (x >= i) ++x;
                    swap_teams(r < 0.9 ? i : j, x);
                }
                return;
            }
            if (!too_many && !active) {
                int cur = st.slot(i, j);
                bool same_half = !M.phased || (cur < n - 1) == (s < n - 1);
                if (same_half) kempe(i, cur, s);
                else if (st.slot(j, i) == s) swap_homes(i, j);
                else kempe(i, cur, other_slot(cur));
                return;
            }
        } else {
            int ts = -ev - 1, t = ts / S, s = ts % S;
            if (s >= 1 && st.home(t, s) == st.home(t, s - 1)) {
                if (r < 0.4) swap_homes(t, st.opp(t, s));
                else if (r < 0.7) swap_homes(t, st.opp(t, s - 1));
                else kempe(t, s, other_slot(s));
                return;
            }
        }
    }
    random(w);
}

}  // namespace itc
