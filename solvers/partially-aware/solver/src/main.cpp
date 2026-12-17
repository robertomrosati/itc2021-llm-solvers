// itc_solver: command-line entry point.
//
//   itc_solver INSTANCE.xml [--out SOL.xml] [--time SEC] [--max-iters N] [--seed N]
//              [--init SOL.xml] [--set key=value ...] [--trace TRACE.csv] [--stop-feasible]
//              [--verbose]
//   itc_solver INSTANCE.xml --eval SOL.xml
//
// The last line on stdout is a JSON summary of the run. Costs printed here come from the
// solver's own evaluator; reported results must come from the official validator.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

#include "instance.h"
#include "model.h"
#include "search.h"
#include "solution.h"

using namespace itc;

namespace {

std::string json_escape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o;
}

void set_param(SearchParams& P, const std::string& kv) {
    size_t eq = kv.find('=');
    if (eq == std::string::npos) throw std::runtime_error("--set expects key=value");
    std::string k = kv.substr(0, eq);
    double v = std::stod(kv.substr(eq + 1));
    std::map<std::string, double*> d = {{"t_feas", &P.t_feas},       {"bump", &P.bump},
                                        {"focus", &P.focus},         {"hard_weight", &P.hard_weight},
                                        {"t_end", &P.t_end},         {"t_start_factor", &P.t_start_factor},
                                        {"w_homes", &P.w_homes},     {"w_kempe", &P.w_kempe},
                                        {"w_rounds", &P.w_rounds},   {"w_teams", &P.w_teams},
                                        {"osc_quantile", &P.osc_quantile}, {"osc_target", &P.osc_target},
                                        {"osc_delta", &P.osc_delta}, {"osc_return", &P.osc_return},
                                        {"acc0", &P.acc0},           {"cool", &P.cool},
                                        {"block", &P.block},         {"t_min", &P.t_min},
                                        {"reheat", &P.reheat},       {"w_pteams", &P.w_pteams},
                                        {"focus_soft", &P.focus_soft}, {"hard_mu0", &P.hard_mu0},
                                        {"stuck_return", &P.stuck_return}};
    std::map<std::string, int*> di = {{"smooth_every", &P.smooth_every}, {"opt", &P.opt}, {"hard_mode", &P.hard_mode},
                                      {"stall", &P.stall}, {"elite", &P.elite}, {"kick", &P.kick}, {"new_moves", &P.new_moves},
                                      {"schedule", &P.schedule}, {"t0_mode", &P.t0_mode}};
    if (d.count(k)) {
        *d[k] = v;
    } else if (di.count(k)) {
        *di[k] = static_cast<int>(v);
    } else if (k == "bump_every") {
        P.bump_every = static_cast<long>(v);
    } else if (k == "osc_period") {
        P.osc_period = static_cast<long>(v);
    } else if (k == "scale_temp") {
        P.scale_temp = v != 0;
    } else {
        throw std::runtime_error("unknown parameter " + k);
    }
}

}  // namespace

int main(int argc, char** argv) {
    auto start = std::chrono::steady_clock::now();
    std::clock_t cpu0 = std::clock();
    try {
        if (argc < 2) {
            std::fprintf(stderr, "usage: %s INSTANCE.xml [--out SOL.xml] [--time SEC] [--max-iters N] [--seed N] [--init SOL.xml] "
                                 "[--set key=value] [--trace TRACE.csv] [--stop-feasible] [--verbose] | --eval SOL.xml\n", argv[0]);
            return 2;
        }
        std::string inst_path = argv[1], out_path, init_path, eval_path;
        long selftest = 0;
        SearchParams P;
        for (int a = 2; a < argc; ++a) {
            std::string arg = argv[a];
            auto next = [&]() -> std::string {
                if (a + 1 >= argc) throw std::runtime_error("missing value for " + arg);
                return argv[++a];
            };
            if (arg == "--out") out_path = next();
            else if (arg == "--time") P.time_limit = std::stod(next());
            else if (arg == "--seed") P.seed = std::stoull(next());
            else if (arg == "--max-iters") P.max_iters = std::stol(next());
            else if (arg == "--init") init_path = next();
            else if (arg == "--eval") eval_path = next();
            else if (arg == "--set") set_param(P, next());
            else if (arg == "--verbose") P.verbose = true;
            else if (arg == "--trace") P.trace = next();
            else if (arg == "--stop-feasible") P.stop_at_feasible = true;
            else if (arg == "--selftest") selftest = std::stol(next());
            else throw std::runtime_error("unknown option " + arg);
        }

        Instance inst = load_instance(inst_path);
        Model M(inst);
        State st(M);
        if (P.verbose) std::fprintf(stderr, "%s\n", M.summary().c_str());

        if (!eval_path.empty()) {
            st.set_timetable(read_solution(eval_path, inst.n, inst.S));
            std::string why;
            bool ok = st.check_timetable(why);
            auto costs = st.constraint_costs();
            std::cout << "{\"instance\":\"" << json_escape(inst.name) << "\",\"structure_ok\":" << (ok ? "true" : "false")
                      << ",\"infeasibility\":" << st.hard_cost() << ",\"objective\":" << st.soft_cost()
                      << ",\"constraint_costs\":[";
            for (size_t k = 0; k < costs.size(); ++k) std::cout << (k ? "," : "") << costs[k];
            std::cout << "]}" << std::endl;
            return 0;
        }

        std::mt19937_64 rng(P.seed * 0x9E3779B97F4A7C15ULL + 7);
        if (selftest > 0) {
            st.set_timetable(random_timetable(inst.n, rng));
            std::string msg;
            bool ok = self_test(M, st, selftest, 997, P.seed, msg);
            std::cout << "{\"instance\":\"" << json_escape(inst.name) << "\",\"selftest\":" << (ok ? "true" : "false")
                      << ",\"message\":\"" << json_escape(msg) << "\"}" << std::endl;
            return ok ? 0 : 1;
        }
        if (!init_path.empty())
            st.set_timetable(read_solution(init_path, inst.n, inst.S));
        else
            st.set_timetable(random_timetable(inst.n, rng));

        SearchResult R = run_search(M, st, P, start);

        // Re-evaluate the returned timetable from scratch before writing it.
        State check(M);
        check.set_timetable(R.best_slots);
        std::string why;
        if (!check.check_timetable(why)) throw std::runtime_error("internal error: " + why);
        if (!out_path.empty())
            write_solution(out_path, inst, R.best_slots, check.hard_cost(), check.soft_cost(), "itc2021-llm");
        double cpu = static_cast<double>(std::clock() - cpu0) / CLOCKS_PER_SEC;
        std::cout << "{\"instance\":\"" << json_escape(inst.name) << "\",\"file\":\"" << json_escape(inst_path)
                  << "\",\"seed\":" << P.seed << ",\"time_limit\":" << P.time_limit
                  << ",\"feasible\":" << (check.hard_cost() == 0 ? "true" : "false")
                  << ",\"infeasibility\":" << check.hard_cost() << ",\"objective\":" << check.soft_cost()
                  << ",\"time_to_feasible\":" << R.time_to_feasible << ",\"iters_to_feasible\":" << R.iters_to_feasible
                  << ",\"iterations\":" << R.iterations << ",\"elapsed\":" << R.elapsed << ",\"cpu\":" << cpu
                  << ",\"time_to_best\":" << R.time_to_best << ",\"episodes\":" << R.episodes
                  << ",\"repairs\":" << R.repairs << ",\"opt_iters\":" << R.opt_iters
                  << ",\"opt_iters_infeasible\":" << R.opt_iters_infeasible
                  << ",\"max_infeasible_run\":" << R.max_infeasible_run << ",\"hard_mult\":" << R.hard_mult << "}"
                  << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
