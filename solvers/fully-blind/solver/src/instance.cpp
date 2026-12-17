#include "instance.h"

#include <algorithm>
#include <map>
#include <sstream>
#include <stdexcept>

#include "xml.h"

namespace itc {

const char* ctype_name(CType t) {
  switch (t) {
    case CType::CA1: return "CA1";
    case CType::CA2: return "CA2";
    case CType::CA3: return "CA3";
    case CType::CA4: return "CA4";
    case CType::GA1: return "GA1";
    case CType::BR1: return "BR1";
    case CType::BR2: return "BR2";
    case CType::FA2: return "FA2";
    case CType::SE1: return "SE1";
  }
  return "?";
}

namespace {

std::vector<int> int_list(const std::string& s) {
  // Lists use ';' as separator; the spec example also shows ',' for teams, accept both.
  std::vector<int> r;
  std::string cur;
  for (char c : s + ";") {
    if (c == ';' || c == ',') {
      cur = xml::trim(cur);
      if (!cur.empty()) r.push_back(std::stoi(cur));
      cur.clear();
    } else {
      cur += c;
    }
  }
  return r;
}

std::vector<std::pair<int, int>> meeting_list(const std::string& s) {
  std::vector<std::pair<int, int>> r;
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, ';')) {
    item = xml::trim(item);
    if (item.empty()) continue;
    auto c = item.find(',');
    if (c == std::string::npos) throw std::runtime_error("bad meeting '" + item + "'");
    r.emplace_back(std::stoi(item.substr(0, c)), std::stoi(item.substr(c + 1)));
  }
  return r;
}

HMode hmode(const std::string& s) {
  if (s == "H") return HMode::H;
  if (s == "A") return HMode::A;
  if (s == "HA") return HMode::HA;
  throw std::runtime_error("unknown home/away mode '" + s + "'");
}

std::string describe(const xml::Node& n) {
  std::string r = "<" + n.name;
  for (auto& [k, v] : n.attrs) r += " " + k + "=\"" + v + "\"";
  return r + "/>";
}

int to_int(const xml::Node& n, const std::string& a, int def) {
  return n.has(a) ? std::stoi(n.attr(a)) : def;
}

}  // namespace

Instance Instance::read(const std::string& path) {
  auto root = xml::parse_file(path);
  if (root->name != "Instance") throw std::runtime_error(path + ": root element is not <Instance>");
  Instance in;
  in.path = path;
  if (auto md = root->child("MetaData"))
    if (auto nm = md->child("InstanceName")) in.name = nm->text;

  const xml::Node* res = root->child("Resources");
  if (!res) throw std::runtime_error("no <Resources>");
  if (auto teams = res->child("Teams")) in.n = (int)teams->all("team").size();
  if (auto slots = res->child("Slots")) in.S = (int)slots->all("slot").size();
  if (in.n < 2 || in.n % 2 != 0) throw std::runtime_error("number of teams must be even and >= 2");
  if (in.n > kMaxTeams || in.S > kMaxSlots) throw std::runtime_error("instance too large");
  if (in.S != 2 * (in.n - 1)) throw std::runtime_error("not a compact double round robin");

  if (auto st = root->child("Structure"))
    if (auto f = st->child("Format")) {
      if (auto rr = f->child("numberRoundRobin"))
        if (xml::trim(rr->text) != "2") throw std::runtime_error("only 2RR supported");
      if (auto gm = f->child("gameMode")) in.phased = xml::trim(gm->text) == "P";
    }

  const xml::Node* cs = root->child("Constraints");
  if (!cs) throw std::runtime_error("no <Constraints>");
  static const std::map<std::string, CType> types = {
      {"CA1", CType::CA1}, {"CA2", CType::CA2}, {"CA3", CType::CA3},
      {"CA4", CType::CA4}, {"GA1", CType::GA1}, {"BR1", CType::BR1},
      {"BR2", CType::BR2}, {"FA2", CType::FA2}, {"SE1", CType::SE1}};
  int idx = 0;
  for (auto& group : cs->children) {
    for (auto& e : group->children) {
      auto it = types.find(e->name);
      if (it == types.end()) throw std::runtime_error("unsupported constraint <" + e->name + ">");
      Constraint c;
      c.type = it->second;
      c.index = idx++;
      c.xml = describe(*e);
      c.hard = e->attr("type") == "HARD";
      c.penalty = to_int(*e, "penalty", 1);
      c.min = to_int(*e, "min", 0);
      c.max = to_int(*e, "max", 0);
      c.intp = to_int(*e, "intp", 0);
      switch (c.type) {
        case CType::CA1:
          c.mode = hmode(e->attr("mode"));
          c.teams1 = int_list(e->attr("teams"));
          c.slots = int_list(e->attr("slots"));
          break;
        case CType::CA2:
        case CType::CA4:
          c.mode = hmode(e->attr("mode1"));
          c.teams1 = int_list(e->attr("teams1"));
          c.teams2 = int_list(e->attr("teams2"));
          c.slots = int_list(e->attr("slots"));
          c.every = e->attr_or("mode2", "GLOBAL") == "EVERY";
          if (c.type == CType::CA2 && c.every) throw std::runtime_error("CA2 with mode2=EVERY not supported");
          break;
        case CType::CA3:
          c.mode = hmode(e->attr("mode1"));
          c.teams1 = int_list(e->attr("teams1"));
          c.teams2 = int_list(e->attr("teams2"));
          if (e->attr_or("mode2", "SLOTS") != "SLOTS") throw std::runtime_error("CA3 mode2 must be SLOTS");
          break;
        case CType::GA1:
          c.meetings = meeting_list(e->attr("meetings"));
          c.slots = int_list(e->attr("slots"));
          break;
        case CType::BR1:
          // V6+ instance files: mode1="LEQ", mode2 = H/A/HA. Older: homeMode.
          c.mode = hmode(e->has("mode2") ? e->attr("mode2") : e->attr("homeMode"));
          c.teams1 = int_list(e->attr("teams"));
          c.slots = int_list(e->attr("slots"));
          break;
        case CType::BR2:
          c.teams1 = int_list(e->attr("teams"));
          c.slots = int_list(e->attr("slots"));
          break;
        case CType::FA2:
          c.teams1 = int_list(e->attr("teams"));
          c.slots = int_list(e->attr("slots"));
          break;
        case CType::SE1:
          c.teams1 = int_list(e->attr("teams"));
          break;
      }
      auto check = [&](const std::vector<int>& v, int lim) {
        for (int x : v)
          if (x < 0 || x >= lim) throw std::runtime_error("index out of range in " + c.xml);
      };
      check(c.teams1, in.n);
      check(c.teams2, in.n);
      check(c.slots, in.S);
      for (auto& [h, a] : c.meetings) {
        if (h < 0 || h >= in.n || a < 0 || a >= in.n || h == a) throw std::runtime_error("bad meeting in " + c.xml);
      }
      in.cons.push_back(std::move(c));
    }
  }
  return in;
}

}  // namespace itc
