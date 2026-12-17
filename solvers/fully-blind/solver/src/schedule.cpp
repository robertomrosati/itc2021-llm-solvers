#include "schedule.h"

#include <fstream>
#include <stdexcept>

#include "xml.h"

namespace itc {

void Schedule::rebuild_slot_of() {
  std::fill(slot_of.begin(), slot_of.end(), (int8_t)-1);
  for (int t = 0; t < n; ++t)
    for (int s = 0; s < S; ++s)
      if (h(t, s) && o(t, s) >= 0) slot_of[t * n + o(t, s)] = (int8_t)s;
}

std::vector<Game> Schedule::games() const {
  std::vector<Game> g;
  for (int s = 0; s < S; ++s)
    for (int t = 0; t < n; ++t)
      if (h(t, s)) g.push_back({t, o(t, s), s});
  return g;
}

Schedule Schedule::from_games(int n, int S, const std::vector<Game>& g) {
  Schedule sc(n, S);
  for (auto& x : g) {
    if (x.home < 0 || x.home >= n || x.away < 0 || x.away >= n || x.slot < 0 || x.slot >= S || x.home == x.away)
      throw std::runtime_error("game out of range");
    if (sc.o(x.home, x.slot) != -1 || sc.o(x.away, x.slot) != -1)
      throw std::runtime_error("a team plays twice in slot " + std::to_string(x.slot));
    sc.set(x.home, x.slot, x.away, true);
    sc.set(x.away, x.slot, x.home, false);
  }
  for (int t = 0; t < n; ++t)
    for (int s = 0; s < S; ++s)
      if (sc.o(t, s) == -1) throw std::runtime_error("team " + std::to_string(t) + " idle in slot " + std::to_string(s));
  return sc;
}

std::string Schedule::structural_error(const Instance& in) const {
  if (n != in.n || S != in.S) return "size mismatch";
  std::vector<int> cnt(n * n, 0);
  for (int s = 0; s < S; ++s)
    for (int t = 0; t < n; ++t) {
      int p = o(t, s);
      if (p < 0 || p >= n || p == t) return "bad opponent";
      if (o(p, s) != t) return "inconsistent pairing in slot " + std::to_string(s);
      if (h(t, s) == h(p, s)) return "inconsistent venue in slot " + std::to_string(s);
      if (h(t, s)) {
        cnt[t * n + p]++;
        if (slot(t, p) != s) return "slot_of out of date";
      }
    }
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j)
      if (i != j && cnt[i * n + j] != 1) return "pair " + std::to_string(i) + "-" + std::to_string(j) + " not exactly once";
  if (in.phased) {
    int hf = in.half();
    for (int i = 0; i < n; ++i)
      for (int j = i + 1; j < n; ++j)
        if ((slot(i, j) < hf) == (slot(j, i) < hf)) return "phase violated by pair " + std::to_string(i) + "-" + std::to_string(j);
  }
  return "";
}

void write_solution(const std::string& path, const Instance& in, const Schedule& s, const std::string& solution_name,
                    long infeasibility, long objective) {
  std::ofstream out(path);
  if (!out) throw std::runtime_error("cannot write " + path);
  std::string inst = in.path;
  auto p = inst.find_last_of('/');
  if (p != std::string::npos) inst = inst.substr(p + 1);
  out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
  out << "<Solution>\n";
  out << "  <MetaData>\n";
  out << "    <InstanceName>" << inst << "</InstanceName>\n";
  out << "    <SolutionName>" << solution_name << "</SolutionName>\n";
  out << "    <ObjectiveValue infeasibility=\"" << infeasibility << "\" objective=\"" << objective << "\"/>\n";
  out << "  </MetaData>\n";
  out << "  <Games>\n";
  for (auto& g : s.games())
    out << "    <ScheduledMatch home=\"" << g.home << "\" away=\"" << g.away << "\" slot=\"" << g.slot << "\"/>\n";
  out << "  </Games>\n";
  out << "</Solution>\n";
}

Schedule read_solution(const std::string& path, const Instance& in) {
  auto root = xml::parse_file(path);
  const xml::Node* gs = root->child("Games");
  if (!gs) throw std::runtime_error(path + ": no <Games>");
  std::vector<Game> g;
  for (auto& c : gs->children) {
    if (c->name != "ScheduledMatch" && c->name != "Game") continue;
    g.push_back({std::stoi(c->attr("home")), std::stoi(c->attr("away")), std::stoi(c->attr("slot"))});
  }
  return Schedule::from_games(in.n, in.S, g);
}

}  // namespace itc
