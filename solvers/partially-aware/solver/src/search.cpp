#include "search.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "optimize.h"

namespace itc {

SearchResult run_search(const Model& M, State& st, const SearchParams& P, std::chrono::steady_clock::time_point start) {
    std::mt19937_64 rng(P.seed);
    std::uniform_real_distribution<double> U(0.0, 1.0);
    Mover mv(M, st, rng);
    const MoveMix mix = P.mix();

    SearchResult res;
    res.best_slots = st.slots();
    res.best_hard = st.hard_cost();
    res.best_soft = st.soft_cost();
    long iter = 0;

    auto finish = [&]() {
        res.iterations = iter;
        res.elapsed = seconds_since(start);
        return res;
    };
    // Called as soon as the timetable is feasible: the optimisation stage takes over.
    auto feasible_now = [&]() {
        res.feasible = true;
        res.time_to_feasible = seconds_since(start);
        res.iters_to_feasible = iter;
        if (P.stop_at_feasible) {
            res.best_slots = st.slots();
            res.best_hard = 0;
            res.best_soft = st.soft_cost();
            return finish();
        }
        iter = optimize(M, st, P, start, rng, mv, iter, res);
        return finish();
    };

    if (st.hard_cost() == 0) return feasible_now();
    st.alpha = 0.0;
    st.recompute_F();

    // Feasibility stage: guided objective with adaptive weights on violated hard counters.
    double T = P.t_feas;
    long bumps = 0;
    double now = seconds_since(start), last_log = now;
    while (true) {
        if (P.max_iters > 0 && iter >= P.max_iters) break;
        if ((iter & 255) == 0) {
            now = seconds_since(start);
            if (now >= P.time_limit) break;
            if ((iter & ((1 << 20) - 1)) == 0) st.recompute_F();
            if (P.verbose && now - last_log > 5.0) {
                last_log = now;
                std::fprintf(stderr, "[%.1fs] it=%ld stage=1 hard=%ld soft=%ld F=%.1f T=%.3f viol=%zu\n", now, iter,
                             st.hard_cost(), st.soft_cost(), st.F(), T, st.violated().size());
            }
        }
        ++iter;
        if (!st.violated().empty() && U(rng) < P.focus)
            mv.focused_hard(mix);
        else
            mv.random(mix);
        double dF = st.apply(mv.rem, mv.add);
        bool accept = dF <= 0 || U(rng) < std::exp(-dF / T);
        if (accept)
            st.commit();
        else
            st.undo();

        if (accept && st.hard_cost() < res.best_hard) {
            res.best_hard = st.hard_cost();
            res.best_soft = st.soft_cost();
            res.best_slots = st.slots();
        }
        if (st.hard_cost() == 0) return feasible_now();
        if (iter % P.bump_every == 0) {
            st.bump_violated(P.bump);
            if (++bumps % P.smooth_every == 0) st.scale_hard_weights(0.5, 1.0);
            if (P.scale_temp && !st.violated().empty()) {
                double m = 0;
                for (int c : st.violated()) m += st.lam[c];
                T = P.t_feas * m / st.violated().size();
            }
        }
    }
    return finish();
}

bool self_test(const Model& M, State& st, long moves, long check_every, uint64_t seed, std::string& msg) {
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> U(0.0, 1.0);
    Mover mv(M, st, rng);
    const int n = M.n, S = M.S;
    for (auto& l : st.lam) l = 1.0 + 4.0 * U(rng);
    st.alpha = 1.0;
    st.recompute_F();
    for (long k = 1; k <= moves; ++k) {
        double r = U(rng);
        int i = mv.rand_int(n), j = mv.rand_int(n - 1);
        if (j >= i) ++j;
        int s1 = mv.rand_int(S), s2 = mv.other_slot(s1);
        if (r < 0.3) mv.swap_homes(i, j);
        else if (r < 0.7) mv.kempe(i, s1, s2);
        else if (r < 0.85) mv.swap_rounds(s1, s2);
        else if (r < 0.92 || !mv.partial_swap_teams(i, j, s1)) mv.swap_teams(i, j);
        long h0 = st.hard_cost(), s0 = st.soft_cost();
        double f0 = st.F();
        double dF = st.apply(mv.rem, mv.add);
        if (U(rng) < 0.6) {
            st.commit();
            if (std::abs(st.F() - (f0 + dF)) > 1e-6) {
                msg = "F bookkeeping mismatch";
                return false;
            }
        } else {
            st.undo();
            if (st.hard_cost() != h0 || st.soft_cost() != s0) {
                msg = "undo changed costs";
                return false;
            }
        }
        if (k % check_every == 0) {
            std::string why;
            if (!st.check_timetable(why)) {
                msg = "timetable broken after move " + std::to_string(k) + ": " + why;
                return false;
            }
            State fresh(M);
            fresh.lam = st.lam;
            fresh.alpha = st.alpha;
            fresh.set_timetable(st.slots());
            double f_inc = st.F();
            if (fresh.hard_cost() != st.hard_cost() || fresh.soft_cost() != st.soft_cost() ||
                fresh.violated().size() != st.violated().size() ||
                fresh.violated_soft().size() != st.violated_soft().size() || std::abs(fresh.F() - f_inc) > 1e-6 * (1 + std::abs(f_inc))) {
                msg = "mismatch after move " + std::to_string(k) + ": incremental hard=" + std::to_string(st.hard_cost()) +
                      " soft=" + std::to_string(st.soft_cost()) + " full hard=" + std::to_string(fresh.hard_cost()) +
                      " soft=" + std::to_string(fresh.soft_cost());
                return false;
            }
        }
    }
    msg = "ok";
    return true;
}

}  // namespace itc
