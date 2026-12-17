// Command line front end.
//
//   itc eval INSTANCE SOLUTION [-v]        evaluate a solution with the reference evaluator
//   itc solve INSTANCE [options]            run the solver
//   itc selftest INSTANCE [moves] [seed]    random moves: incremental vs full evaluation
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>

#include "eval.h"
#include "instance.h"
#include "model.h"
#include "moves.h"
#include "rng.h"
#include "sa.h"
#include "schedule.h"

#ifndef ITC_GIT_COMMIT
#define ITC_GIT_COMMIT "unknown"
#endif

using namespace itc;

namespace {

double cpu_seconds() {
  rusage ru{};
  getrusage(RUSAGE_SELF, &ru);
  return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6;
}

std::string cpu_model() {
  std::ifstream f("/proc/cpuinfo");
  std::string line;
  while (std::getline(f, line))
    if (line.rfind("model name", 0) == 0) {
      auto p = line.find(':');
      if (p != std::string::npos) return line.substr(p + 2);
    }
  return "unknown";
}

std::string hostname() {
  char buf[256] = {0};
  gethostname(buf, sizeof buf - 1);
  return buf;
}

std::string json_escape(const std::string& s) {
  std::string r;
  for (char c : s) {
    if (c == '"' || c == '\\') r += '\\';
    r += c;
  }
  return r;
}

struct Args {
  std::vector<std::string> pos;
  std::map<std::string, std::string> opt;
  bool has(const std::string& k) const { return opt.count(k) > 0; }
  std::string get(const std::string& k, const std::string& d) const {
    auto it = opt.find(k);
    return it == opt.end() ? d : it->second;
  }
  double num(const std::string& k, double d) const { return has(k) ? std::stod(opt.at(k)) : d; }
};

Args parse_args(int argc, char** argv, int from) {
  Args a;
  for (int i = from; i < argc; ++i) {
    std::string s = argv[i];
    if (s.rfind("--", 0) == 0) {
      std::string k = s.substr(2), v = "1";
      auto eq = k.find('=');
      if (eq != std::string::npos) {
        v = k.substr(eq + 1);
        k = k.substr(0, eq);
      } else if (i + 1 < argc && std::strncmp(argv[i + 1], "--", 2) != 0) {
        v = argv[++i];
      }
      a.opt[k] = v;
    } else {
      a.pos.push_back(s);
    }
  }
  return a;
}

int cmd_eval(const Args& a) {
  if (a.pos.size() < 2) {
    std::cerr << "usage: itc eval INSTANCE SOLUTION [--v]\n";
    return 2;
  }
  Instance in = Instance::read(a.pos[0]);
  Schedule sc = read_solution(a.pos[1], in);
  Evaluation ev = evaluate(in, sc);
  std::cout << report(in, ev, a.has("v"));
  Model m(in);
  m.set_schedule(sc);
  if (m.hard != ev.infeasibility || m.soft != ev.objective)
    std::cout << "WARNING: fast evaluator disagrees: hard=" << m.hard << " soft=" << m.soft << "\n";
  return 0;
}

int cmd_selftest(const Args& a) {
  if (a.pos.empty()) {
    std::cerr << "usage: itc selftest INSTANCE [--moves N] [--seed S]\n";
    return 2;
  }
  Instance in = Instance::read(a.pos[0]);
  long moves = (long)a.num("moves", 20000);
  Rng rng((uint64_t)a.num("seed", 1));
  Model m(in);
  m.set_schedule(random_initial(in, rng));
  std::vector<Cell> cells;
  long checked = 0, errors = 0;
  for (long i = 0; i < moves; ++i) {
    int k = rng.below(NUM_MOVES);
    int t1 = rng.below(in.n), t2 = rng.below(in.n), s1 = rng.below(in.S), s2 = rng.below(in.S);
    bool ok = false;
    switch (k) {
      case SWAP_HOMES: ok = mv_swap_homes(m.sch, t1, t2, cells); break;
      case SWAP_ROUNDS: ok = mv_swap_rounds(in, m.sch, s1, s2, cells); break;
      case SWAP_TEAMS: ok = mv_swap_teams(m.sch, t1, t2, cells); break;
      case PARTIAL_SWAP_ROUNDS: ok = mv_partial_swap_rounds(in, m.sch, t1, s1, s2, cells); break;
      case PARTIAL_SWAP_TEAMS: ok = mv_partial_swap_teams(in, m.sch, t1, t2, s1, cells); break;
    }
    if (!ok) continue;
    long dh, ds, h0 = m.hard, s0 = m.soft;
    Schedule before = m.sch;
    m.try_move(cells, dh, ds);
    std::string err = m.sch.structural_error(in);
    if (!err.empty()) {
      std::cerr << "move " << move_name(k) << " produced invalid schedule: " << err << "\n";
      return 1;
    }
    bool accept = rng.below(2);
    if (accept) m.commit();
    else {
      m.rollback();
      if (m.sch.opp != before.opp || m.sch.home != before.home || m.sch.slot_of != before.slot_of) {
        std::cerr << "rollback did not restore the schedule after " << move_name(k) << "\n";
        return 1;
      }
    }
    if (i % 97 == 0 || i < 200) {
      ++checked;
      long fh, fs;
      if (!m.check(&fh, &fs)) {
        ++errors;
        std::cerr << "cache mismatch after " << move_name(k) << ": cached " << m.hard << "/" << m.soft << " full " << fh
                  << "/" << fs << " (before " << h0 << "/" << s0 << ", delta " << dh << "/" << ds << ")\n";
        return 1;
      }
      Evaluation ev = evaluate(in, m.sch);
      if (ev.infeasibility != m.hard || ev.objective != m.soft || !ev.structure.empty()) {
        ++errors;
        std::cerr << "reference evaluator disagrees: ref " << ev.infeasibility << "/" << ev.objective << " fast "
                  << m.hard << "/" << m.soft << "\n";
        // Per-constraint comparison.
        for (auto& c : in.cons) {
          long fast = 0;
          for (int u = m.cons_units_begin[c.index]; u < m.cons_units_begin[c.index + 1]; ++u) fast += m.cost[u];
          if (fast != ev.per_constraint[c.index].cost)
            std::cerr << "  " << c.xml << " ref=" << ev.per_constraint[c.index].cost << " fast=" << fast << "\n";
        }
        return 1;
      }
    }
  }
  std::cout << "selftest ok: " << in.name << ", " << checked << " full checks, final hard=" << m.hard
            << " soft=" << m.soft << "\n";
  return errors ? 1 : 0;
}

int cmd_solve(const Args& a) {
  if (a.pos.empty()) {
    std::cerr << "usage: itc solve INSTANCE [--out FILE] [--seed N] [--time SEC]\n"
                 "  feasibility phase: [--f-iters N] [--f-t0 X] [--f-t1 X] [--f-sw X] [--f-tries N]\n"
                 "  optimisation phase: [--iters N] [--t0 X] [--t1 X] [--hw X] [--rounds N]\n"
                 "  moves: [--p-sh X --p-sr X --p-st X --p-psr X --p-pst X]   [--init FILE] [--log SEC]\n";
    return 2;
  }
  Instance in = Instance::read(a.pos[0]);
  // --phased on: search only phased timetables even if the instance does not require it
  // (a phased timetable is valid for any instance).
  if (a.get("phased", "") == "on") in.phased = true;
  const uint64_t seed = (uint64_t)a.num("seed", 1);
  const double time_limit = a.num("time", 0);
  SAParams base;
  base.prob[SWAP_HOMES] = a.num("p-sh", 0.30);
  base.prob[SWAP_ROUNDS] = a.num("p-sr", 0.01);
  base.prob[SWAP_TEAMS] = a.num("p-st", 0.01);
  base.prob[PARTIAL_SWAP_ROUNDS] = a.num("p-psr", 0.38);
  base.prob[PARTIAL_SWAP_TEAMS] = a.num("p-pst", 0.30);
  base.log_every = a.num("log", 5);
  base.compound_steps = (int)a.num("compound-steps", 3);
  base.compound_cap = (int)a.num("compound-cap", 48);

  SAParams pf = base;  // feasibility: minimise hard cost (soft weight small)
  pf.iters = (long)a.num("f-iters", 2e6);
  pf.t0 = a.num("f-t0", 0.5);
  pf.t1 = a.num("f-t1", 0.05);
  pf.hard_weight = 1;
  pf.soft_weight = a.num("f-sw", 0);
  pf.stop_when_feasible = true;
  pf.bump_every = (long)a.num("f-bump", 0);
  pf.p_target = a.num("f-target", 0);
  pf.label = "feas";
  pf.p_compound = a.num("f-compound", 0);
  pf.smooth_every = (long)a.num("f-smooth", 0);
  pf.smooth_rho = a.num("f-smooth-rho", 0.5);
  const int f_tries = (int)a.num("f-tries", 1000);

  SAParams po = base;  // optimisation: hw * hard + soft
  po.iters = (long)a.num("iters", 1e7);
  po.t0 = a.get("t0", "") == "auto" ? 5 : a.num("t0", 5);
  po.t1 = a.get("t1", "") == "auto" ? 0.1 : a.num("t1", 0.1);
  po.hard_weight = a.num("hw", 10);
  po.label = "opt";
  po.p_compound = a.num("o-compound", 0);
  po.p_target = a.num("o-target", 0);
  po.p_target_soft = a.num("o-target-soft", 0);
  po.time_cooling = a.get("cool", "iters") == "time";
  po.adapt_every = (long)a.num("adapt", 0);
  po.adapt_up = a.num("adapt-up", 1.1);
  po.hw_min = a.num("hw-min", 1);
  po.hw_max = a.num("hw-max", 1e6);
  po.restart_after = (long)a.num("restart-after", 0);
  po.repair_after = (long)a.num("repair-after", 0);
  po.repair_iters = (long)a.num("repair-iters", 100000);
  po.repair_target = a.num("repair-target", 0.5);
  const int rounds = (int)a.num("rounds", 1);

  using clock = std::chrono::steady_clock;
  const auto start = clock::now();
  auto remaining = [&]() -> double {
    if (time_limit <= 0) return 0;
    double el = std::chrono::duration<double>(clock::now() - start).count();
    return std::max(1e-3, time_limit - el);
  };
  auto out_of_time = [&] {
    return time_limit > 0 && std::chrono::duration<double>(clock::now() - start).count() >= time_limit;
  };

  Rng rng(seed);
  Model m(in);
  std::fprintf(stderr, "%s: n=%d S=%d phased=%d constraints=%zu units=%zu\n", in.name.c_str(), in.n, in.S,
               (int)in.phased, in.cons.size(), m.units.size());

  Schedule best;
  long best_hard = -1, best_soft = 0;
  auto consider = [&](const Schedule& s, long h, long so) {
    if (best_hard < 0 || h < best_hard || (h == best_hard && so < best_soft)) {
      best = s;
      best_hard = h;
      best_soft = so;
    }
  };
  SAStats total;
  auto add_stats = [&](const SAStats& st) {
    total.iters += st.iters;
    for (int k = 0; k < NUM_MOVES; ++k) {
      total.tried[k] += st.tried[k];
      total.accepted[k] += st.accepted[k];
      total.improved[k] += st.improved[k];
    }
    total.compound += st.compound;
    total.compound_accepted += st.compound_accepted;
    total.compound_flips += st.compound_flips;
  };

  // Optional initial weights of hard units by kind, e.g. --hw-kind CA4G=20,CA2=5.
  std::vector<int> kind_w(m.units.size(), 1);
  bool kind_weights = false;
  if (a.has("hw-kind")) {
    std::stringstream ss(a.get("hw-kind", ""));
    std::string item;
    while (std::getline(ss, item, ',')) {
      auto eq = item.find('=');
      std::string k = item.substr(0, eq);
      int w = std::stoi(item.substr(eq + 1));
      for (size_t u = 0; u < m.units.size(); ++u) {
        const Unit& un = m.units[u];
        std::string kn = ctype_name(un.type);
        if (un.type == CType::CA4) kn += un.every ? "E" : "G";
        if (kn == k || std::string(ctype_name(un.type)) == k) kind_w[u] = w;
      }
    }
    kind_weights = true;
    pf.use_dynw = true;
    pf.best_weighted = a.num("f-best-weighted", 0) != 0;
  }
  // --f-venue-only 1: the feasibility phase considers only the hard constraints that depend
  // on the home/away pattern alone (weight 1; the others weight 0) and stops when they are all
  // satisfied. Its result is the starting point of the pattern-preserving CP-SAT search.
  // --f-other-w V gives weight V to the other hard constraints and --f-venue-only W weight W
  // to the venue constraints (then the run stops only when everything is satisfied).
  if (a.num("f-venue-only", 0) != 0) {
    const int wv = (int)a.num("f-venue-only", 1), wo = (int)a.num("f-other-w", 0);
    const uint32_t all = in.n >= 32 ? 0xffffffffU : ((1U << in.n) - 1);
    for (size_t u = 0; u < m.units.size(); ++u) {
      const Unit& un = m.units[u];
      bool vo = false;
      switch (un.type) {
        case CType::CA1:
        case CType::BR1:
        case CType::BR2:
        case CType::FA2:
          vo = true;
          break;
        case CType::CA2:
        case CType::CA3:
        case CType::CA4:
          vo = un.T2 == all && un.mode != HMode::HA;
          break;
        default:
          vo = false;
      }
      kind_w[u] = vo ? wv : wo;
    }
    kind_weights = true;
    pf.use_dynw = true;
    pf.best_weighted = true;
  }
  auto set_kind_weights = [&] {
    if (kind_weights) m.dynw = kind_w;
    else m.reset_weights();
  };

  // Phase 1: feasibility.
  int tries = 0;
  double t_feasible = -1;
  if (a.has("init")) {
    Schedule s0 = read_solution(a.get("init", ""), in);
    m.set_schedule(s0);
    consider(m.sch, m.hard, m.soft);
  }
  // With kind weights (--f-venue-only), the runs are compared by their static weighted hard
  // cost and the loop stops when it is 0; --f-out receives the best of all runs.
  const bool keyed = kind_weights;
  if (keyed) m.keyw = kind_w;
  long best_key = -1, best_key_hard = 0;
  Schedule best_keyed;
  while (best_hard != 0 && best_key != 0 && tries < f_tries && !out_of_time()) {
    ++tries;
    if (!(a.has("init") && tries == 1))
      m.set_schedule(a.get("start", "lowbreak") == "random" ? random_initial(in, rng) : low_break_initial(in, rng));
    pf.time_limit = remaining();
    set_kind_weights();
    SAResult r = simulated_annealing(m, pf, rng);
    m.reset_weights();
    add_stats(r.stats);
    // re-evaluate the best of the run with the true objective
    Model tmp(in);
    tmp.set_schedule(r.best);
    consider(r.best, tmp.hard, tmp.soft);
    std::fprintf(stderr, "feasibility try %d: hard=%ld soft=%ld (%ld iters)\n", tries, tmp.hard, tmp.soft, r.stats.iters);
    if (keyed) {
      tmp.keyw = kind_w;
      long key = tmp.key_hard();
      std::fprintf(stderr, "  weighted hard=%ld\n", key);
      if (best_key < 0 || key < best_key || (key == best_key && tmp.hard < best_key_hard)) {
        best_key = key;
        best_key_hard = tmp.hard;
        best_keyed = r.best;
      }
    }
    // --f-out FILE: the best schedule of the feasibility runs (by weighted cost with kind weights,
    // otherwise of the last run), whatever its plain cost
    if (a.has("f-out")) {
      const Schedule& fo = keyed ? best_keyed : r.best;
      Model t2(in);
      t2.set_schedule(fo);
      write_solution(a.get("f-out", ""), in, fo, "itc-sa feasibility", t2.hard, t2.soft);
    }
  }
  if (best_hard == 0) t_feasible = std::chrono::duration<double>(clock::now() - start).count();

  // Phase 2: optimisation from the best solution, `rounds` annealing runs (each restarts from
  // the best solution found so far).
  // --t0 auto / --t1 auto: temperatures as multiples (--t0-mult, --t1-mult) of the median
  // cost increase of the worsening random moves from the starting solution.
  if (a.get("t0", "") == "auto" || a.get("t1", "") == "auto") {
    m.set_schedule(best);
    double med = worsening_quantile(m, po, rng, 20000, 0.5);
    if (med <= 0) med = 1;
    if (a.get("t0", "") == "auto") po.t0 = a.num("t0-mult", 1.0) * med;
    if (a.get("t1", "") == "auto") po.t1 = a.num("t1-mult", 0.01) * med;
    std::fprintf(stderr, "temperatures: median worsening %.3g, t0 %.4g, t1 %.4g\n", med, po.t0, po.t1);
  }
  for (int r = 0; r < rounds && !out_of_time(); ++r) {
    m.set_schedule(best);
    po.time_limit = remaining();
    if (time_limit > 0 && rounds > 1) po.time_limit = remaining() / (rounds - r);
    SAResult res = simulated_annealing(m, po, rng);
    add_stats(res.stats);
    consider(res.best, res.best_hard, res.best_soft);
    std::fprintf(stderr, "optimisation round %d: best hard=%ld soft=%ld (%ld restarts, %ld/%ld repairs)\n", r + 1,
                 best_hard, best_soft, res.restarts, res.repairs_ok, res.repairs);
  }
  double wall = std::chrono::duration<double>(clock::now() - start).count();

  // Final check with the reference evaluator.
  Evaluation ev = evaluate(in, best);
  if (!ev.structure.empty() || ev.infeasibility != best_hard || ev.objective != best_soft) {
    std::fprintf(stderr, "INTERNAL ERROR: reference evaluation %ld/%ld (%s) differs from search %ld/%ld\n",
                 ev.infeasibility, ev.objective, ev.structure.c_str(), best_hard, best_soft);
    return 3;
  }
  std::string out = a.get("out", "");
  if (!out.empty()) write_solution(out, in, best, "itc-sa seed " + std::to_string(seed), ev.infeasibility, ev.objective);

  // One JSON line with everything needed to reproduce and report the run.
  std::ostringstream js;
  js << "{\"instance\":\"" << json_escape(in.name) << "\",\"file\":\"" << json_escape(in.path) << "\""
     << ",\"commit\":\"" << ITC_GIT_COMMIT << "\",\"seed\":" << seed << ",\"time_limit\":" << time_limit
     << ",\"params\":{";
  bool first = true;
  for (auto& [k, v] : a.opt) {
    if (k == "out" || k == "log") continue;
    js << (first ? "" : ",") << "\"" << json_escape(k) << "\":\"" << json_escape(v) << "\"";
    first = false;
  }
  js << "},\"feas_tries\":" << tries << ",\"t_feasible\":" << t_feasible << ",\"done_iters\":" << total.iters
     << ",\"wall\":" << wall << ",\"cpu\":" << cpu_seconds() << ",\"host\":\"" << json_escape(hostname())
     << "\",\"cpu_model\":\"" << json_escape(cpu_model()) << "\",\"cores\":" << std::thread::hardware_concurrency()
     << ",\"feasible\":" << (ev.infeasibility == 0 ? "true" : "false") << ",\"infeasibility\":" << ev.infeasibility
     << ",\"objective\":" << ev.objective << ",\"moves\":{";
  for (int k = 0; k < NUM_MOVES; ++k)
    js << (k ? "," : "") << "\"" << move_name(k) << "\":[" << total.tried[k] << "," << total.accepted[k] << ","
       << total.improved[k] << "]";
  js << "},\"compound\":[" << total.compound << "," << total.compound_accepted << "," << total.compound_flips << "]";
  js << ",\"out\":\"" << json_escape(out) << "\"}";
  std::cout << js.str() << std::endl;
  return 0;
}

int cmd_bench(const Args& a) {
  Instance in = Instance::read(a.pos.at(0));
  Rng rng((uint64_t)a.num("seed", 1));
  Model m(in);
  m.set_schedule(random_initial(in, rng));
  long N = (long)a.num("moves", 100000);
  std::vector<Cell> cells;
  for (int k = 0; k < NUM_MOVES; ++k) {
    long done = 0, touched = 0, ncells = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (long i = 0; i < N; ++i) {
      int t1 = rng.below(in.n), t2 = rng.below(in.n), s1 = rng.below(in.S), s2 = rng.below(in.S);
      if (in.phased) s2 = (s1 < in.half() ? 0 : in.half()) + rng.below(in.half());
      bool ok = false;
      switch (k) {
        case SWAP_HOMES: ok = mv_swap_homes(m.sch, t1, t2, cells); break;
        case SWAP_ROUNDS: ok = mv_swap_rounds(in, m.sch, s1, s2, cells); break;
        case SWAP_TEAMS: ok = mv_swap_teams(m.sch, t1, t2, cells); break;
        case PARTIAL_SWAP_ROUNDS: ok = mv_partial_swap_rounds(in, m.sch, t1, s1, s2, cells); break;
        case PARTIAL_SWAP_TEAMS: ok = mv_partial_swap_teams(in, m.sch, t1, t2, s1, cells); break;
      }
      if (!ok) continue;
      long dh, ds;
      m.try_move(cells, dh, ds);
      touched += m.touched_units();
      ncells += (long)cells.size();
      m.rollback();
      ++done;
    }
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%-18s valid %6ld/%ld  %.2f us/move  %.1f units/move  %.1f cells/move\n", move_name(k), done, N,
                1e6 * sec / std::max(1L, done), (double)touched / std::max(1L, done), (double)ncells / std::max(1L, done));
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: itc {eval|solve|selftest} ...\n";
    return 2;
  }
  std::string cmd = argv[1];
  Args a = parse_args(argc, argv, 2);
  try {
    if (cmd == "eval") return cmd_eval(a);
    if (cmd == "solve") return cmd_solve(a);
    if (cmd == "selftest") return cmd_selftest(a);
    if (cmd == "bench") return cmd_bench(a);
    std::cerr << "unknown command " << cmd << "\n";
    return 2;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
