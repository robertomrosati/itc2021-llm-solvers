#include "model.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

namespace itc {

namespace {

struct Builder {
    const Instance& inst;
    int n, S;
    std::vector<std::vector<int>> gs, br;
    Builder(const Instance& in) : inst(in), n(in.n), S(in.S), gs(n * n * S), br(n * S * 3) {}

    void game(int c, int i, int j, int s) {
        if (i == j) return;
        auto& v = gs[(i * n + j) * S + s];
        if (v.empty() || v.back() != c) v.push_back(c);
    }
    void brk(int c, int t, int s, int type) {
        if (s < 1) return;  // no break can occur in the first slot
        auto& v = br[(t * S + s) * 3 + type];
        if (v.empty() || v.back() != c) v.push_back(c);
    }
};

// Venue mode of a capacity constraint: 1 = home games of the constrained team, 2 = away, 3 = both.
int venue_mode(const std::string& m) {
    if (m == "H") return 1;
    if (m == "A") return 2;
    if (m == "HA") return 3;
    throw std::runtime_error("unknown venue mode '" + m + "'");
}

int break_type(const std::string& m) {
    if (m == "HA" || m.empty()) return 0;
    if (m == "H") return 1;
    if (m == "A") return 2;
    throw std::runtime_error("unknown break mode '" + m + "'");
}

void csr(const std::vector<std::vector<int>>& lists, std::vector<int>& start, std::vector<int>& flat) {
    start.assign(lists.size() + 1, 0);
    for (size_t k = 0; k < lists.size(); ++k) start[k + 1] = start[k] + static_cast<int>(lists[k].size());
    flat.clear();
    flat.reserve(start.back());
    for (const auto& l : lists) flat.insert(flat.end(), l.begin(), l.end());
}

}  // namespace

Model::Model(const Instance& in) : inst(in), n(in.n), S(in.S), phased(in.phased) {
    Builder b(in);
    team_fa2.assign(n, {});
    pair_se1.assign(n * n, {});
    auto new_counter = [&](int lo, int hi, const Constraint& con, std::vector<int> teams, std::vector<int> slots) {
        counters.push_back({lo, hi, con.penalty, con.hard, con.index});
        counter_teams.push_back(std::move(teams));
        counter_slots.push_back(std::move(slots));
        return static_cast<int>(counters.size()) - 1;
    };
    std::vector<int> all_slots(S);
    for (int s = 0; s < S; ++s) all_slots[s] = s;

    for (const Constraint& con : in.cons) {
        switch (con.kind) {
            case Kind::CA1: {
                int vm = venue_mode(con.mode);
                for (int t : con.teams) {
                    int c = new_counter(0, con.max, con, {t}, con.slots);
                    for (int s : con.slots)
                        for (int j = 0; j < n; ++j) {
                            if (vm & 1) b.game(c, t, j, s);
                            if (vm & 2) b.game(c, j, t, s);
                        }
                }
                break;
            }
            case Kind::CA2: {
                if (con.mode2 != "GLOBAL") throw std::runtime_error("CA2 supports only mode2=GLOBAL");
                int vm = venue_mode(con.mode1);
                for (int t : con.teams1) {
                    int c = new_counter(0, con.max, con, {t}, con.slots);
                    for (int s : con.slots)
                        for (int j : con.teams2) {
                            if (vm & 1) b.game(c, t, j, s);
                            if (vm & 2) b.game(c, j, t, s);
                        }
                }
                break;
            }
            case Kind::CA3: {
                if (con.mode2 != "SLOTS") throw std::runtime_error("CA3 supports only mode2=SLOTS");
                int vm = venue_mode(con.mode1);
                for (int t : con.teams1)
                    for (int w = 0; w + con.intp <= S; ++w) {
                        std::vector<int> ws;
                        for (int s = w; s < w + con.intp; ++s) ws.push_back(s);
                        int c = new_counter(0, con.max, con, {t}, ws);
                        for (int s : ws)
                            for (int j : con.teams2) {
                                if (vm & 1) b.game(c, t, j, s);
                                if (vm & 2) b.game(c, j, t, s);
                            }
                    }
                break;
            }
            case Kind::CA4: {
                int vm = venue_mode(con.mode1);
                auto add_games = [&](int c, int s) {
                    for (int i : con.teams1)
                        for (int j : con.teams2) {
                            if (vm & 1) b.game(c, i, j, s);
                            if (vm & 2) b.game(c, j, i, s);
                        }
                };
                if (con.mode2 == "GLOBAL") {
                    int c = new_counter(0, con.max, con, con.teams1, con.slots);
                    for (int s : con.slots) add_games(c, s);
                } else if (con.mode2 == "EVERY") {
                    for (int s : con.slots) {
                        int c = new_counter(0, con.max, con, con.teams1, {s});
                        add_games(c, s);
                    }
                } else {
                    throw std::runtime_error("CA4 supports only mode2=GLOBAL or EVERY");
                }
                break;
            }
            case Kind::GA1: {
                std::vector<int> teams;
                for (auto [i, j] : con.meetings) {
                    teams.push_back(i);
                    teams.push_back(j);
                }
                std::sort(teams.begin(), teams.end());
                teams.erase(std::unique(teams.begin(), teams.end()), teams.end());
                int c = new_counter(con.min, con.max, con, teams, con.slots);
                for (int s : con.slots)
                    for (auto [i, j] : con.meetings) b.game(c, i, j, s);
                break;
            }
            case Kind::BR1: {
                int type = break_type(con.mode2);
                for (int t : con.teams) {
                    int c = new_counter(0, con.intp, con, {t}, con.slots);
                    for (int s : con.slots) b.brk(c, t, s, type);
                }
                break;
            }
            case Kind::BR2: {
                int c = new_counter(0, con.intp, con, con.teams, con.slots);
                for (int t : con.teams)
                    for (int s : con.slots) b.brk(c, t, s, 0);
                break;
            }
            case Kind::FA2: {
                FA2c f;
                f.teams = con.teams;
                f.slot_mask.assign(S, 0);
                for (int s : con.slots) f.slot_mask[s] = 1;
                f.intp = con.intp;
                f.pen = con.penalty;
                f.hard = con.hard;
                f.con = con.index;
                int id = static_cast<int>(fa2.size());
                fa2.push_back(std::move(f));
                for (int t : con.teams) team_fa2[t].push_back(id);
                break;
            }
            case Kind::SE1: {
                int id = static_cast<int>(se1.size());
                se1.push_back({con.min, con.penalty, con.hard, con.index, con.teams});
                for (size_t a = 0; a < con.teams.size(); ++a)
                    for (size_t c = a + 1; c < con.teams.size(); ++c)
                        if (con.teams[a] != con.teams[c]) pair_se1[pkey(con.teams[a], con.teams[c])].push_back(id);
                break;
            }
        }
    }
    csr(b.gs, gs_start, gs_list);
    csr(b.br, br_start, br_list);
    std::vector<std::vector<int>> ev(counters.size());
    for (size_t key = 0; key < b.gs.size(); ++key)
        for (int c : b.gs[key]) ev[c].push_back(static_cast<int>(key));
    for (size_t key = 0; key < b.br.size(); ++key)
        for (int c : b.br[key]) {
            int ts = static_cast<int>(key / 3);
            if (ev[c].empty() || ev[c].back() != -ts - 1) ev[c].push_back(-ts - 1);
        }
    csr(ev, cev_start, cev_list);
}

int Model::num_hard_counters() const {
    int k = 0;
    for (const auto& c : counters) k += c.hard;
    return k;
}

std::string Model::summary() const {
    std::ostringstream ss;
    int count[9] = {0}, hard[9] = {0};
    for (const auto& c : inst.cons) {
        count[static_cast<int>(c.kind)]++;
        hard[static_cast<int>(c.kind)] += c.hard;
    }
    ss << "n=" << n << " S=" << S << " phased=" << phased << " counters=" << counters.size()
       << " events=" << gs_list.size() + br_list.size();
    for (int k = 0; k < 9; ++k)
        if (count[k]) ss << " " << kind_name(static_cast<Kind>(k)) << "=" << hard[k] << "h/" << count[k] - hard[k] << "s";
    return ss.str();
}

// ---------------------------------------------------------------------------

State::State(const Model& m) : M(m), n_(m.n), S_(m.S) {
    slot_.assign(n_ * n_, -1);
    opp_.assign(n_ * S_, -1);
    home_.assign(n_ * S_, 0);
    val_.assign(M.counters.size(), 0);
    fa2_dev_.assign(M.fa2.size(), 0);
    se1_dev_.assign(M.se1.size(), 0);
    lam.assign(M.counters.size(), 1.0);
    lam_fa2.assign(M.fa2.size(), 1.0);
    lam_se1.assign(M.se1.size(), 1.0);
    viol_pos_.assign(M.counters.size(), -1);
    c_stamp_.assign(M.counters.size(), 0);
    ts_stamp_.assign(n_ * S_, 0);
    ts_old_opp_.assign(n_ * S_, -1);
    ts_old_home_.assign(n_ * S_, 0);
    br_stamp_.assign(n_ * S_, 0);
    pair_stamp_.assign(n_ * n_, 0);
    team_stamp_.assign(n_, 0);
    fa2_stamp_.assign(M.fa2.size(), 0);
    se1_stamp_.assign(M.se1.size(), 0);
}

void State::set_timetable(const std::vector<int>& slot_of) {
    slot_ = slot_of;
    std::fill(opp_.begin(), opp_.end(), -1);
    for (int i = 0; i < n_; ++i)
        for (int j = 0; j < n_; ++j) {
            if (i == j) continue;
            int s = slot_[i * n_ + j];
            if (s < 0 || s >= S_) throw std::runtime_error("game without slot");
            if (opp_[i * S_ + s] != -1 || opp_[j * S_ + s] != -1)
                throw std::runtime_error("a team plays twice in a slot");
            opp_[i * S_ + s] = j;
            opp_[j * S_ + s] = i;
            home_[i * S_ + s] = 1;
            home_[j * S_ + s] = 0;
        }
    full_recompute();
}

int State::fa2_eval(int f) const {
    const FA2c& c = M.fa2[f];
    const int k = static_cast<int>(c.teams.size());
    // cumulative home games after each slot
    std::vector<int> cum(k * S_);
    for (int a = 0; a < k; ++a) {
        int acc = 0;
        for (int s = 0; s < S_; ++s) {
            acc += home_[c.teams[a] * S_ + s];
            cum[a * S_ + s] = acc;
        }
    }
    int dev = 0;
    for (int a = 0; a < k; ++a)
        for (int b = a + 1; b < k; ++b) {
            int worst = 0;
            for (int s = 0; s < S_; ++s)
                if (c.slot_mask[s]) worst = std::max(worst, std::abs(cum[a * S_ + s] - cum[b * S_ + s]));
            dev += std::max(0, worst - c.intp);
        }
    return dev;
}

int State::se1_pair_dev(int e, int i, int j) const {
    int s1 = slot_[i * n_ + j], s2 = slot_[j * n_ + i];
    int between = std::abs(s1 - s2) - 1;
    return std::max(0, M.se1[e].min - between);
}

void State::set_violated(int c, bool v) {
    auto& list = M.counters[c].hard ? viol_ : vsoft_;
    if (v && viol_pos_[c] < 0) {
        viol_pos_[c] = static_cast<int>(list.size());
        list.push_back(c);
    } else if (!v && viol_pos_[c] >= 0) {
        int p = viol_pos_[c], last = list.back();
        list[p] = last;
        viol_pos_[last] = p;
        list.pop_back();
        viol_pos_[c] = -1;
    }
}

void State::full_recompute() {
    std::fill(val_.begin(), val_.end(), 0);
    for (int i = 0; i < n_; ++i)
        for (int j = 0; j < n_; ++j) {
            if (i == j) continue;
            int key = M.gkey(i, j, slot_[i * n_ + j]);
            for (int p = M.gs_start[key]; p < M.gs_start[key + 1]; ++p) val_[M.gs_list[p]]++;
        }
    for (int t = 0; t < n_; ++t)
        for (int s = 1; s < S_; ++s) {
            bool a = home_[t * S_ + s - 1], b = home_[t * S_ + s];
            if (a != b) continue;
            for (int type : {0, b ? 1 : 2}) {
                int key = M.bkey(t, s, type);
                for (int p = M.br_start[key]; p < M.br_start[key + 1]; ++p) val_[M.br_list[p]]++;
            }
        }
    for (size_t f = 0; f < M.fa2.size(); ++f) fa2_dev_[f] = fa2_eval(static_cast<int>(f));
    std::fill(se1_dev_.begin(), se1_dev_.end(), 0);
    for (int i = 0; i < n_; ++i)
        for (int j = i + 1; j < n_; ++j)
            for (int e : M.pair_se1[M.pkey(i, j)]) se1_dev_[e] += se1_pair_dev(e, i, j);
    hard_ = soft_ = 0;
    viol_.clear();
    vsoft_.clear();
    std::fill(viol_pos_.begin(), viol_pos_.end(), -1);
    for (size_t c = 0; c < M.counters.size(); ++c) {
        int d = counter_dev(M.counters[c], val_[c]);
        (M.counters[c].hard ? hard_ : soft_) += static_cast<long>(d) * M.counters[c].pen;
        if (d > 0) set_violated(static_cast<int>(c), true);
    }
    for (size_t f = 0; f < M.fa2.size(); ++f) (M.fa2[f].hard ? hard_ : soft_) += static_cast<long>(fa2_dev_[f]) * M.fa2[f].pen;
    for (size_t e = 0; e < M.se1.size(); ++e) (M.se1[e].hard ? hard_ : soft_) += static_cast<long>(se1_dev_[e]) * M.se1[e].pen;
    recompute_F();
}

void State::recompute_F() {
    double F = 0;
    for (size_t c = 0; c < M.counters.size(); ++c) {
        int d = counter_dev(M.counters[c], val_[c]);
        if (d) F += weight(static_cast<int>(c)) * d;
    }
    for (size_t f = 0; f < M.fa2.size(); ++f)
        F += (M.fa2[f].hard ? lam_fa2[f] : alpha) * M.fa2[f].pen * fa2_dev_[f];
    for (size_t e = 0; e < M.se1.size(); ++e)
        F += (M.se1[e].hard ? lam_se1[e] : alpha) * M.se1[e].pen * se1_dev_[e];
    F_ = F;
}

void State::bump_violated(double inc) {
    for (int c : viol_) {
        lam[c] += inc;
        F_ += inc * M.counters[c].pen * counter_dev(M.counters[c], val_[c]);
    }
    for (size_t f = 0; f < M.fa2.size(); ++f)
        if (M.fa2[f].hard && fa2_dev_[f]) {
            lam_fa2[f] += inc;
            F_ += inc * M.fa2[f].pen * fa2_dev_[f];
        }
    for (size_t e = 0; e < M.se1.size(); ++e)
        if (M.se1[e].hard && se1_dev_[e]) {
            lam_se1[e] += inc;
            F_ += inc * M.se1[e].pen * se1_dev_[e];
        }
}

void State::raise_hard_weights(double at_least) {
    for (auto& l : lam) l = std::max(l, at_least);
    for (auto& l : lam_fa2) l = std::max(l, at_least);
    for (auto& l : lam_se1) l = std::max(l, at_least);
    recompute_F();
}

void State::scale_hard_weights(double factor, double floor) {
    for (auto& l : lam) l = std::max(floor, l * factor);
    for (auto& l : lam_fa2) l = std::max(floor, l * factor);
    for (auto& l : lam_se1) l = std::max(floor, l * factor);
    recompute_F();
}

double State::apply(const std::vector<Placement>& rem, const std::vector<Placement>& add) {
    if (pending_) throw std::logic_error("apply() with a pending move");
    pending_ = true;
    ++stamp_;
    log_counters_.clear();
    log_ts_.clear();
    log_games_.clear();
    log_fa2_.clear();
    log_se1_.clear();
    pairs_.clear();
    se_old_.clear();

    // SE1 contributions before the move.
    if (!M.se1.empty()) {
        for (const auto* list : {&rem, &add})
            for (const Placement& p : *list) {
                int k = M.pkey(p.i, p.j);
                if (pair_stamp_[k] != stamp_ && !M.pair_se1[k].empty()) {
                    pair_stamp_[k] = stamp_;
                    pairs_.push_back(k);
                }
            }
        for (int k : pairs_)
            for (int e : M.pair_se1[k]) se_old_.push_back(se1_pair_dev(e, k / n_, k % n_));
    }

    // Game-placement counters.
    for (const Placement& p : rem) {
        int key = M.gkey(p.i, p.j, p.s);
        for (int q = M.gs_start[key]; q < M.gs_start[key + 1]; ++q) {
            int c = M.gs_list[q];
            touch(c);
            val_[c]--;
        }
    }
    for (const Placement& p : add) {
        int key = M.gkey(p.i, p.j, p.s);
        for (int q = M.gs_start[key]; q < M.gs_start[key + 1]; ++q) {
            int c = M.gs_list[q];
            touch(c);
            val_[c]++;
        }
    }

    // Timetable arrays.
    for (const Placement& p : rem) {
        record_ts(p.i, p.s);
        record_ts(p.j, p.s);
    }
    for (const Placement& p : add) {
        record_ts(p.i, p.s);
        record_ts(p.j, p.s);
    }
    for (const Placement& p : rem) {
        int g = p.i * n_ + p.j;
        log_games_.emplace_back(g, slot_[g]);
        slot_[g] = -1;
    }
    for (const Placement& p : add) {
        int g = p.i * n_ + p.j;
        log_games_.emplace_back(g, slot_[g]);
        slot_[g] = p.s;
        opp_[p.i * S_ + p.s] = p.j;
        opp_[p.j * S_ + p.s] = p.i;
        home_[p.i * S_ + p.s] = 1;
        home_[p.j * S_ + p.s] = 0;
    }

    // Break counters and FA2 for teams whose venue changed.
    bool any_fa2 = false;
    for (int k : log_ts_) {
        if (ts_old_home_[k] == home_[k]) continue;
        int t = k / S_, s = k % S_;
        if (!M.fa2.empty() && team_stamp_[t] != stamp_) {
            team_stamp_[t] = stamp_;
            for (int f : M.team_fa2[t])
                if (fa2_stamp_[f] != stamp_) {
                    fa2_stamp_[f] = stamp_;
                    log_fa2_.emplace_back(f, fa2_dev_[f]);
                    any_fa2 = true;
                }
        }
        for (int p = s; p <= s + 1; ++p) {
            if (p < 1 || p >= S_) continue;
            int bk = t * S_ + p;
            if (br_stamp_[bk] == stamp_) continue;
            br_stamp_[bk] = stamp_;
            bool oa = old_home(t, p - 1), ob = old_home(t, p);
            bool na = home_[t * S_ + p - 1], nb = home_[t * S_ + p];
            int ot = oa == ob ? (ob ? 1 : 2) : 0;
            int nt = na == nb ? (nb ? 1 : 2) : 0;
            if (ot == nt) continue;
            if (ot) {
                for (int type : {0, ot}) {
                    int key = M.bkey(t, p, type);
                    for (int q = M.br_start[key]; q < M.br_start[key + 1]; ++q) {
                        int c = M.br_list[q];
                        touch(c);
                        val_[c]--;
                    }
                }
            }
            if (nt) {
                for (int type : {0, nt}) {
                    int key = M.bkey(t, p, type);
                    for (int q = M.br_start[key]; q < M.br_start[key + 1]; ++q) {
                        int c = M.br_list[q];
                        touch(c);
                        val_[c]++;
                    }
                }
            }
        }
    }

    double dF = 0;
    long dH = 0, dS = 0;
    for (auto [c, old] : log_counters_) {
        const Counter& k = M.counters[c];
        int dd = counter_dev(k, val_[c]) - counter_dev(k, old);
        if (!dd) continue;
        dF += weight(c) * dd;
        (k.hard ? dH : dS) += static_cast<long>(dd) * k.pen;
    }
    if (any_fa2) {
        for (auto [f, old] : log_fa2_) {
            int nd = fa2_eval(f);
            fa2_dev_[f] = nd;
            int dd = nd - old;
            if (!dd) continue;
            const FA2c& c = M.fa2[f];
            dF += (c.hard ? lam_fa2[f] : alpha) * c.pen * dd;
            (c.hard ? dH : dS) += static_cast<long>(dd) * c.pen;
        }
    }
    if (!pairs_.empty()) {
        size_t idx = 0;
        for (int k : pairs_)
            for (int e : M.pair_se1[k]) {
                int dd = se1_pair_dev(e, k / n_, k % n_) - se_old_[idx++];
                if (!dd) continue;
                if (se1_stamp_[e] != stamp_) {
                    se1_stamp_[e] = stamp_;
                    log_se1_.emplace_back(e, se1_dev_[e]);
                }
                se1_dev_[e] += dd;
                const SE1c& c = M.se1[e];
                dF += (c.hard ? lam_se1[e] : alpha) * c.pen * dd;
                (c.hard ? dH : dS) += static_cast<long>(dd) * c.pen;
            }
    }
    pend_dH_ = dH;
    pend_dS_ = dS;
    pend_dF_ = dF;
    return dF;
}

void State::commit() {
    if (!pending_) throw std::logic_error("commit() without a pending move");
    pending_ = false;
    hard_ += pend_dH_;
    soft_ += pend_dS_;
    F_ += pend_dF_;
    for (auto [c, old] : log_counters_) set_violated(c, counter_dev(M.counters[c], val_[c]) > 0);
}

void State::undo() {
    if (!pending_) throw std::logic_error("undo() without a pending move");
    pending_ = false;
    for (auto [c, old] : log_counters_) val_[c] = old;
    for (int k : log_ts_) {
        opp_[k] = ts_old_opp_[k];
        home_[k] = ts_old_home_[k];
    }
    for (auto it = log_games_.rbegin(); it != log_games_.rend(); ++it) slot_[it->first] = it->second;
    for (auto [f, old] : log_fa2_) fa2_dev_[f] = old;
    for (auto [e, old] : log_se1_) se1_dev_[e] = old;
}

std::vector<long> State::constraint_costs() const {
    std::vector<long> cost(M.inst.cons.size(), 0);
    for (size_t c = 0; c < M.counters.size(); ++c)
        cost[M.counters[c].con] += static_cast<long>(counter_dev(M.counters[c], val_[c])) * M.counters[c].pen;
    for (size_t f = 0; f < M.fa2.size(); ++f) cost[M.fa2[f].con] += static_cast<long>(fa2_dev_[f]) * M.fa2[f].pen;
    for (size_t e = 0; e < M.se1.size(); ++e) cost[M.se1[e].con] += static_cast<long>(se1_dev_[e]) * M.se1[e].pen;
    return cost;
}

bool State::check_timetable(std::string& why) const {
    for (int t = 0; t < n_; ++t)
        for (int s = 0; s < S_; ++s) {
            int o = opp_[t * S_ + s];
            if (o < 0 || o == t || opp_[o * S_ + s] != t) {
                why = "slot structure broken";
                return false;
            }
            bool h = home_[t * S_ + s];
            if (h == static_cast<bool>(home_[o * S_ + s])) {
                why = "venue inconsistency";
                return false;
            }
            int g = h ? t * n_ + o : o * n_ + t;
            if (slot_[g] != s) {
                why = "slot index inconsistency";
                return false;
            }
        }
    if (M.phased) {
        int half = n_ - 1;
        for (int i = 0; i < n_; ++i)
            for (int j = i + 1; j < n_; ++j)
                if ((slot_[i * n_ + j] < half) == (slot_[j * n_ + i] < half)) {
                    why = "phase violated";
                    return false;
                }
    }
    return true;
}

}  // namespace itc
