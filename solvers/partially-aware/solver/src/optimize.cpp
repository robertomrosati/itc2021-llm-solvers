#include "optimize.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

namespace itc {

namespace {

// Optimisation stage of the first prototype (opt = 0): one annealing run from T0 to t_end over
// the remaining time, hard weights at least hard_weight. With new_moves = 0 it is exactly the
// prototype's; otherwise it also uses PartialSwapTeams and the focused soft move.
long optimize_legacy(const Model& M, State& st, const SearchParams& P, std::chrono::steady_clock::time_point start,
                     std::mt19937_64& rng, Mover& mv, long iter, SearchResult& res) {
    std::uniform_real_distribution<double> U(0.0, 1.0);
    const MoveMix mix = P.opt_mix();

    res.best_slots = st.slots();
    res.best_hard = 0;
    res.best_soft = st.soft_cost();
    st.alpha = 1.0;
    st.raise_hard_weights(P.hard_weight);
    // Initial temperature from the median worsening delta of moves that keep feasibility.
    double T0 = 1.0;
    std::vector<double> d;
    for (int k = 0; k < 300; ++k) {
        mv.random(mix);
        double dF = st.apply(mv.rem, mv.add);
        if (dF > 0 && st.pending_hard_delta() == 0) d.push_back(dF);
        st.undo();
    }
    if (!d.empty()) {
        std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
        T0 = std::max(P.t_end * 2, P.t_start_factor * d[d.size() / 2]);
    }
    double T = T0;
    double now = seconds_since(start), last_log = now;
    const double t2_start = now;
    const long it2_start = iter;
    // Return rule: the stage can wander off the feasible region and stay there, with ever larger
    // weights on the violated counters (13% of the runs on the training set, LOG.md 2026-10-28).
    // Going back with the weights of the start of the stage does not help: the search leaves the
    // feasible region again at once.
    const long max_inf = P.stuck_return > 0 ? static_cast<long>(P.stuck_return * M.n * (M.n - 1)) : 0;
    long inf_run = 0;
    if (P.verbose)
        std::fprintf(stderr, "[%.2fs] feasible at iteration %ld, soft=%ld, T0=%.3f\n", now, iter, st.soft_cost(), T0);

    while (true) {
        if (P.max_iters > 0 && iter >= P.max_iters) break;
        if ((iter & 255) == 0) {
            now = seconds_since(start);
            if (now >= P.time_limit) break;
            double frac;
            if (P.max_iters > 0) {
                frac = static_cast<double>(iter - it2_start) / std::max(1L, P.max_iters - it2_start);
            } else {
                double span = std::max(1e-9, P.time_limit - t2_start);
                frac = std::min(1.0, (now - t2_start) / span);
            }
            T = T0 * std::pow(P.t_end / T0, frac);
            if ((iter & ((1 << 20) - 1)) == 0) st.recompute_F();
            if (P.verbose && now - last_log > 5.0) {
                last_log = now;
                std::fprintf(stderr, "[%.1fs] it=%ld stage=2 hard=%ld soft=%ld F=%.1f T=%.3f best_soft=%ld viol=%zu\n", now,
                             iter, st.hard_cost(), st.soft_cost(), st.F(), T, res.best_soft, st.violated().size());
            }
        }
        ++iter;
        if (!st.violated().empty() && U(rng) < P.focus)
            mv.focused_hard(mix);
        else if (P.new_moves && U(rng) < P.focus_soft)
            mv.focused_soft(mix);
        else
            mv.random(mix);
        double dF = st.apply(mv.rem, mv.add);
        bool accept = dF <= 0 || U(rng) < std::exp(-dF / T);
        if (accept)
            st.commit();
        else
            st.undo();

        if (accept && st.hard_cost() == 0 && st.soft_cost() < res.best_soft) {
            res.best_soft = st.soft_cost();
            res.best_slots = st.slots();
            res.time_to_best = seconds_since(start);
        }
        ++res.opt_iters;
        if (st.hard_cost() > 0) {
            ++res.opt_iters_infeasible;
            res.max_infeasible_run = std::max(res.max_infeasible_run, ++inf_run);
        } else {
            inf_run = 0;
        }
        if (iter % P.bump_every == 0 && st.hard_cost() > 0) st.bump_violated(P.bump * P.hard_weight * 0.1);
        if (max_inf > 0 && inf_run >= max_inf) {
            ++res.repairs;
            st.set_timetable(res.best_slots);
            inf_run = 0;
        }
    }
    return iter;
}

// The K best feasible timetables found, pairwise at least `min_dist` games apart.
class Elite {
   public:
    struct Entry {
        long soft;
        std::vector<int> slots;
    };
    Elite(int cap, int min_dist) : cap_(std::max(1, cap)), min_dist_(min_dist) {}

    // Returns true if the timetable entered the set.
    bool add(long soft, const std::vector<int>& slots) {
        for (auto& e : v_)
            if (distance(e.slots, slots) < min_dist_) {
                if (soft >= e.soft) return false;
                e = {soft, slots};
                sort();
                return true;
            }
        if (static_cast<int>(v_.size()) < cap_) {
            v_.push_back({soft, slots});
        } else if (soft < v_.back().soft) {
            v_.back() = {soft, slots};
        } else {
            return false;
        }
        sort();
        return true;
    }
    const std::vector<Entry>& entries() const { return v_; }

   private:
    int cap_, min_dist_;
    std::vector<Entry> v_;  // by increasing soft cost
    void sort() {
        std::sort(v_.begin(), v_.end(), [](const Entry& a, const Entry& b) { return a.soft < b.soft; });
    }
    static int distance(const std::vector<int>& a, const std::vector<int>& b) {
        int d = 0;
        for (size_t k = 0; k < a.size(); ++k) d += a[k] != b[k];
        return d;
    }
};

// Statistics of random moves from the current feasible timetable: the temperature at which
// worsening moves that keep feasibility are accepted with mean probability `acc`, and the
// q-quantile of |soft delta| over all moves.
struct Calibration {
    double T0 = 1.0;
    double soft_q = 1.0;
    double median_worse = 1.0;  // median worsening delta of moves that keep feasibility
};

Calibration calibrate(State& st, Mover& mv, const MoveMix& mix, double acc, double q, int samples) {
    std::vector<double> worse, all;
    for (int k = 0; k < samples; ++k) {
        mv.random(mix);
        st.apply(mv.rem, mv.add);
        long dS = st.pending_soft_delta(), dH = st.pending_hard_delta();
        st.undo();
        if (dS != 0) all.push_back(std::abs(static_cast<double>(dS)));
        if (dH == 0 && dS > 0) worse.push_back(static_cast<double>(dS));
    }
    Calibration c;
    if (!all.empty()) {
        size_t k = std::min(all.size() - 1, static_cast<size_t>(q * all.size()));
        std::nth_element(all.begin(), all.begin() + k, all.end());
        c.soft_q = std::max(1.0, all[k]);
    }
    if (!worse.empty()) {
        std::vector<double> w = worse;
        std::nth_element(w.begin(), w.begin() + w.size() / 2, w.end());
        c.median_worse = w[w.size() / 2];
        auto mean_acc = [&](double T) {
            double m = 0;
            for (double d : worse) m += std::exp(-d / T);
            return m / worse.size();
        };
        double lo = 1e-6, hi = 1e9;  // mean_acc is increasing in T
        for (int it = 0; it < 100; ++it) {
            double mid = std::sqrt(lo * hi);
            (mean_acc(mid) < acc ? lo : hi) = mid;
        }
        c.T0 = hi;
    }
    return c;
}

// Simulated annealing for the soft cost (opt = 1). With schedule = 1 a single anneal cools
// geometrically from T0 to t_min * T0 over the remaining budget. With schedule = 0 the search
// runs in episodes, each cooling geometrically from its start temperature in blocks of
// iterations; at the end of an episode the search restarts from the episode's best timetable if it
// is at least as good as where the episode started, otherwise from a member of the elite set,
// after a few random moves that keep feasibility. With hard_mode = 0, hard counters are weighted
// mu * rel_c * penalty, where rel_c are the weights learnt in the feasibility stage (mean 1)
// and mu is adjusted every osc_period iterations so that the search spends on average a fraction
// osc_target of its iterations infeasible; a long stay outside the feasible region triggers a
// greedy repair on the hard cost, then a restart from the best timetable if that fails.
long optimize_episodes(const Model& M, State& st, const SearchParams& P, std::chrono::steady_clock::time_point start,
                       std::mt19937_64& rng, Mover& mv, long iter, SearchResult& res) {
    std::uniform_real_distribution<double> U(0.0, 1.0);
    const MoveMix mix = P.opt_mix();
    auto next_move = [&]() {
        if (!st.violated().empty() && U(rng) < P.focus)
            mv.focused_hard(mix);
        else if (P.new_moves && U(rng) < P.focus_soft)
            mv.focused_soft(mix);
        else
            mv.random(mix);
    };
    const long nn = static_cast<long>(M.n) * (M.n - 1);
    const long block_len = std::max(1L, static_cast<long>(P.block * nn));
    const long max_infeasible = std::max(1L, static_cast<long>(P.osc_return * nn));
    auto out_of_budget = [&]() {
        return (P.max_iters > 0 && iter >= P.max_iters) || ((iter & 255) == 0 && seconds_since(start) >= P.time_limit);
    };

    st.alpha = 1.0;
    // Relative hard weights from the feasibility stage, normalised to mean 1.
    double sum = 0;
    long cnt = 0;
    for (size_t c = 0; c < M.counters.size(); ++c)
        if (M.counters[c].hard) sum += st.lam[c], ++cnt;
    for (size_t f = 0; f < M.fa2.size(); ++f)
        if (M.fa2[f].hard) sum += st.lam_fa2[f], ++cnt;
    for (size_t e = 0; e < M.se1.size(); ++e)
        if (M.se1[e].hard) sum += st.lam_se1[e], ++cnt;
    const double mean = cnt ? sum / cnt : 1.0;
    auto rel = [&](double l) { return std::clamp(l / mean, 0.25, 4.0); };
    const std::vector<double> rel_c = [&] {
        std::vector<double> r(st.lam.size());
        for (size_t c = 0; c < r.size(); ++c) r[c] = rel(st.lam[c]);
        return r;
    }();
    std::vector<double> rel_f(st.lam_fa2.size()), rel_e(st.lam_se1.size());
    for (size_t f = 0; f < rel_f.size(); ++f) rel_f[f] = rel(st.lam_fa2[f]);
    for (size_t e = 0; e < rel_e.size(); ++e) rel_e[e] = rel(st.lam_se1[e]);
    auto set_mult = [&](double mu) {
        for (size_t c = 0; c < rel_c.size(); ++c) st.lam[c] = mu * rel_c[c];
        for (size_t f = 0; f < rel_f.size(); ++f) st.lam_fa2[f] = mu * rel_f[f];
        for (size_t e = 0; e < rel_e.size(); ++e) st.lam_se1[e] = mu * rel_e[e];
        st.recompute_F();
    };

    const Calibration cal = calibrate(st, mv, mix, P.acc0, P.osc_quantile, 2000);
    const double T0 = P.t0_mode == 1 ? std::max(P.t_end * 2, P.t_start_factor * cal.median_worse) : cal.T0;
    const double T_end = P.t0_mode == 1 ? P.t_end : P.t_min * T0;
    const double mu0 = P.hard_mu0 > 0 ? P.hard_mu0 : cal.soft_q;
    double mu = mu0;
    if (P.hard_mode == 2) {
        for (auto& l : st.lam) l = mu0;
        for (auto& l : st.lam_fa2) l = mu0;
        for (auto& l : st.lam_se1) l = mu0;
        st.recompute_F();
    } else {
        set_mult(mu);
    }

    Elite elite(P.elite, M.n);
    elite.add(st.soft_cost(), st.slots());
    res.best_slots = st.slots();
    res.best_hard = 0;
    res.best_soft = st.soft_cost();
    res.time_to_best = seconds_since(start);

    std::ofstream trace;
    if (!P.trace.empty()) {
        trace.open(P.trace);
        trace << "time,iter,event,best_soft,soft,hard,T,mu\n";
    }
    double T = T0;
    auto log_trace = [&](const char* event) {
        if (trace)
            trace << seconds_since(start) << "," << iter << "," << event << "," << res.best_soft << "," << st.soft_cost()
                  << "," << st.hard_cost() << "," << T << "," << mu << "\n";
    };
    log_trace("start");
    if (P.verbose)
        std::fprintf(stderr, "[%.2fs] optimisation from soft=%ld at iteration %ld: T0=%.3f mu0=%.1f\n",
                     seconds_since(start), st.soft_cost(), iter, T0, mu0);

    const double t_start = seconds_since(start);
    const long it_start = iter;
    double T_ep = T0;                  // start temperature of the current episode
    long ep_start_soft = st.soft_cost();
    long ep_best = st.soft_cost();
    std::vector<int> ep_best_slots = st.slots();
    bool ep_improved = false;
    long blk_it = 0, stall_blocks = 0, period_it = 0, period_inf = 0, inf_run = 0;
    double last_log = seconds_since(start);

    // Restart from `slots`, then apply a few random moves that keep feasibility.
    auto restart_from = [&](const std::vector<int>& slots, int kicks) {
        st.set_timetable(slots);
        for (int k = 0; k < kicks; ++k) {
            mv.random(mix);
            st.apply(mv.rem, mv.add);
            if (st.pending_hard_delta() == 0)
                st.commit();
            else
                st.undo();
        }
        ep_start_soft = ep_best = st.soft_cost();
        ep_best_slots = st.slots();
        ep_improved = false;
        blk_it = stall_blocks = 0;
        inf_run = 0;
    };

    while (!out_of_budget()) {
        if ((iter & ((1 << 20) - 1)) == 0) st.recompute_F();
        ++iter;
        next_move();
        double dF = st.apply(mv.rem, mv.add);
        bool accept;
        if (P.hard_mode == 1 && st.pending_hard_delta() > 0)
            accept = false;
        else
            accept = dF <= 0 || U(rng) < std::exp(-dF / T);
        if (accept)
            st.commit();
        else
            st.undo();

        const bool feasible = st.hard_cost() == 0;
        if (accept && feasible) {
            long sc = st.soft_cost();
            if (sc < ep_best) {
                ep_best = sc;
                ep_best_slots = st.slots();
                ep_improved = true;
            }
            if (sc < res.best_soft) {
                res.best_soft = sc;
                res.best_slots = st.slots();
                res.time_to_best = seconds_since(start);
                log_trace("best");
            }
        }
        ++res.opt_iters;
        if (feasible) {
            inf_run = 0;
        } else {
            ++res.opt_iters_infeasible;
            ++period_inf;
            ++inf_run;
        }

        if (P.hard_mode == 2 && iter % P.bump_every == 0 && st.hard_cost() > 0) st.bump_violated(P.bump * mu0 * 0.1);
        if (P.hard_mode == 0 && ++period_it >= P.osc_period) {
            // Proportional rule: log mu moves by osc_delta * (phi - target) / target, so the mean
            // fraction of infeasible iterations settles at the target (a symmetric up/down rule
            // would settle where half of the periods are infeasible).
            double phi = static_cast<double>(period_inf) / period_it;
            mu = std::clamp(mu * std::exp(P.osc_delta * (phi - P.osc_target) / P.osc_target), mu0 * 1e-3, mu0 * 1e4);
            set_mult(mu);
            period_it = period_inf = 0;
        }

        if (inf_run > max_infeasible) {
            // Greedy descent on the hard cost, the soft cost as tie-breaker.
            ++res.repairs;
            for (long r = 0; r < max_infeasible && st.hard_cost() > 0 && !out_of_budget(); ++r) {
                ++iter;
                if (!st.violated().empty() && U(rng) < P.focus)
                    mv.focused_hard(mix);
                else
                    mv.random(mix);
                double d = st.apply(mv.rem, mv.add);
                long dH = st.pending_hard_delta();
                if (dH < 0 || (dH == 0 && d <= 0))
                    st.commit();
                else
                    st.undo();
            }
            log_trace("repair");
            if (st.hard_cost() > 0) restart_from(elite.entries().front().slots, 0);
            inf_run = 0;
        }

        if (P.schedule == 1) {
            if ((iter & 255) == 0) {
                double frac;
                if (P.max_iters > 0)
                    frac = static_cast<double>(iter - it_start) / std::max(1L, P.max_iters - it_start);
                else
                    frac = (seconds_since(start) - t_start) / std::max(1e-9, P.time_limit - t_start);
                T = T0 * std::pow(T_end / T0, std::min(1.0, frac));
            }
        } else if (++blk_it >= block_len) {
            blk_it = 0;
            T *= P.cool;
            stall_blocks = ep_improved ? 0 : stall_blocks + 1;
            ep_improved = false;
            bool frozen = T < T_end || (T < 0.1 * T_ep && stall_blocks >= P.stall);
            if (frozen) {
                ++res.episodes;
                elite.add(ep_best, ep_best_slots);
                log_trace("episode");
                if (ep_best <= ep_start_soft) {
                    restart_from(ep_best_slots, P.kick);
                } else {
                    const auto& es = elite.entries();
                    double u = U(rng);
                    size_t k = std::min(es.size() - 1, static_cast<size_t>(u * u * es.size()));
                    restart_from(es[k].slots, P.kick);
                }
                T = T_ep = P.reheat * T0;
            }
        }

        if (P.verbose && (iter & 4095) == 0) {
            double now = seconds_since(start);
            if (now - last_log > 5.0) {
                last_log = now;
                std::fprintf(stderr,
                             "[%.1fs] it=%ld ep=%ld hard=%ld soft=%ld best=%ld T=%.3f mu=%.1f infeasible=%.3f repairs=%ld\n",
                             now, iter, res.episodes, st.hard_cost(), st.soft_cost(), res.best_soft, T, mu,
                             static_cast<double>(res.opt_iters_infeasible) / std::max(1L, res.opt_iters), res.repairs);
            }
        }
    }
    res.hard_mult = mu;
    log_trace("end");
    return iter;
}

}  // namespace

long optimize(const Model& M, State& st, const SearchParams& P, std::chrono::steady_clock::time_point start,
              std::mt19937_64& rng, Mover& mv, long iter, SearchResult& res) {
    if (P.opt == 0) return optimize_legacy(M, st, P, start, rng, mv, iter, res);
    return optimize_episodes(M, st, P, start, rng, mv, iter, res);
}

}  // namespace itc
