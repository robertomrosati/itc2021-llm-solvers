#include "instance.h"

#include <sstream>
#include <stdexcept>

#include "xml.h"

namespace itc {

const char* kind_name(Kind k) {
    switch (k) {
        case Kind::CA1: return "CA1";
        case Kind::CA2: return "CA2";
        case Kind::CA3: return "CA3";
        case Kind::CA4: return "CA4";
        case Kind::GA1: return "GA1";
        case Kind::BR1: return "BR1";
        case Kind::BR2: return "BR2";
        case Kind::FA2: return "FA2";
        case Kind::SE1: return "SE1";
    }
    return "?";
}

namespace {

std::vector<int> parse_list(const std::string* s) {
    std::vector<int> out;
    if (!s) return out;
    std::string tok;
    for (char c : *s) {
        if (c == ';' || c == ',' || c == ' ') {
            if (!tok.empty()) out.push_back(std::stoi(tok));
            tok.clear();
        } else {
            tok += c;
        }
    }
    if (!tok.empty()) out.push_back(std::stoi(tok));
    return out;
}

std::vector<std::pair<int, int>> parse_meetings(const std::string* s) {
    std::vector<std::pair<int, int>> out;
    if (!s) return out;
    std::stringstream ss(*s);
    std::string item;
    while (std::getline(ss, item, ';')) {
        if (item.find_first_not_of(" ") == std::string::npos) continue;
        size_t comma = item.find(',');
        if (comma == std::string::npos) throw std::runtime_error("bad meeting '" + item + "'");
        out.emplace_back(std::stoi(item.substr(0, comma)), std::stoi(item.substr(comma + 1)));
    }
    return out;
}

int int_attr(const XmlNode& node, const char* key, int def) {
    const std::string* v = node.attr(key);
    return v ? std::stoi(*v) : def;
}

std::string str_attr(const XmlNode& node, const char* key) {
    const std::string* v = node.attr(key);
    return v ? *v : std::string();
}

bool kind_from_tag(const std::string& tag, Kind& k) {
    static const std::pair<const char*, Kind> table[] = {
        {"CA1", Kind::CA1}, {"CA2", Kind::CA2}, {"CA3", Kind::CA3}, {"CA4", Kind::CA4}, {"GA1", Kind::GA1},
        {"BR1", Kind::BR1}, {"BR2", Kind::BR2}, {"FA2", Kind::FA2}, {"SE1", Kind::SE1}};
    for (const auto& e : table)
        if (tag == e.first) {
            k = e.second;
            return true;
        }
    return false;
}

void collect(const XmlNode& node, Instance& inst) {
    Kind k;
    if (kind_from_tag(node.tag, k)) {
        Constraint c;
        c.kind = k;
        const std::string type = str_attr(node, "type");
        if (type != "HARD" && type != "SOFT") throw std::runtime_error("constraint without type HARD/SOFT");
        c.hard = type == "HARD";
        c.penalty = int_attr(node, "penalty", 1);
        c.teams = parse_list(node.attr("teams"));
        c.teams1 = parse_list(node.attr("teams1"));
        c.teams2 = parse_list(node.attr("teams2"));
        c.slots = parse_list(node.attr("slots"));
        c.meetings = parse_meetings(node.attr("meetings"));
        c.min = int_attr(node, "min", 0);
        c.max = int_attr(node, "max", 0);
        c.intp = int_attr(node, "intp", 0);
        c.mode = str_attr(node, "mode");
        c.mode1 = str_attr(node, "mode1");
        c.mode2 = str_attr(node, "mode2");
        for (const char* g : {"teamGroups", "teamGroups1", "teamGroups2", "slotGroups"}) {
            const std::string* v = node.attr(g);
            if (v && !v->empty()) throw std::runtime_error("team/slot groups are not supported");
        }
        c.index = static_cast<int>(inst.cons.size());
        inst.cons.push_back(std::move(c));
        return;
    }
    for (const auto& ch : node.children) collect(*ch, inst);
}

}  // namespace

Instance load_instance(const std::string& path) {
    auto doc = parse_xml(read_file(path));
    const XmlNode* root = doc->child("Instance");
    if (!root) throw std::runtime_error("no <Instance> element in " + path);
    Instance inst;
    if (const XmlNode* nm = root->find("InstanceName")) inst.name = nm->text;
    const XmlNode* teams = root->find("Teams");
    const XmlNode* slots = root->find("Slots");
    if (!teams || !slots) throw std::runtime_error("missing Teams or Slots");
    for (const auto& c : teams->children)
        if (c->tag == "team") ++inst.n;
    for (const auto& c : slots->children)
        if (c->tag == "slot") ++inst.S;
    if (inst.n % 2 != 0 || inst.S != 2 * (inst.n - 1))
        throw std::runtime_error("only compact double round-robin with an even number of teams is supported");
    const XmlNode* fmt = root->find("Format");
    if (fmt) {
        const XmlNode* rr = fmt->child("numberRoundRobin");
        if (rr && rr->text != "2") throw std::runtime_error("only double round-robin is supported");
        const XmlNode* gm = fmt->child("gameMode");
        inst.phased = gm && gm->text == "P";
    }
    if (const XmlNode* cons = root->child("Constraints")) collect(*cons, inst);
    for (const auto& c : inst.cons) {
        for (int t : c.teams)
            if (t < 0 || t >= inst.n) throw std::runtime_error("team id out of range");
        for (int t : c.teams1)
            if (t < 0 || t >= inst.n) throw std::runtime_error("team id out of range");
        for (int t : c.teams2)
            if (t < 0 || t >= inst.n) throw std::runtime_error("team id out of range");
        for (int s : c.slots)
            if (s < 0 || s >= inst.S) throw std::runtime_error("slot id out of range");
        for (auto [i, j] : c.meetings)
            if (i < 0 || i >= inst.n || j < 0 || j >= inst.n) throw std::runtime_error("meeting out of range");
    }
    return inst;
}

}  // namespace itc
