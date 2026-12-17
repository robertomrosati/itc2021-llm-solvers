#include "solution.h"

#include <algorithm>
#include <fstream>
#include <numeric>
#include <stdexcept>
#include <tuple>

#include "xml.h"

namespace itc {

std::vector<int> random_timetable(int n, std::mt19937_64& rng) {
    const int R = n - 1;
    std::vector<int> label(n), order(R), order2(R);
    std::iota(label.begin(), label.end(), 0);
    std::iota(order.begin(), order.end(), 0);
    std::iota(order2.begin(), order2.end(), 0);
    std::shuffle(label.begin(), label.end(), rng);
    std::shuffle(order.begin(), order.end(), rng);
    std::shuffle(order2.begin(), order2.end(), rng);
    std::vector<int> slot_of(n * n, -1);
    std::bernoulli_distribution coin(0.5);
    for (int r = 0; r < R; ++r) {
        std::vector<std::pair<int, int>> pairs;
        pairs.emplace_back(n - 1, r);
        for (int k = 1; k < n / 2; ++k) pairs.emplace_back((r + k) % R, (r - k + R) % R);
        for (auto [a, b] : pairs) {
            int i = label[a], j = label[b];
            if (coin(rng)) std::swap(i, j);
            slot_of[i * n + j] = order[r];
            slot_of[j * n + i] = R + order2[r];
        }
    }
    return slot_of;
}

std::vector<int> read_solution(const std::string& path, int n, int S) {
    auto doc = parse_xml(read_file(path));
    const XmlNode* games = doc->find("Games");
    if (!games) throw std::runtime_error("no <Games> in " + path);
    std::vector<int> slot_of(n * n, -1);
    for (const auto& g : games->children) {
        if (g->tag != "ScheduledMatch") continue;
        const std::string *h = g->attr("home"), *a = g->attr("away"), *s = g->attr("slot");
        if (!h || !a || !s) throw std::runtime_error("ScheduledMatch without home/away/slot");
        int i = std::stoi(*h), j = std::stoi(*a), t = std::stoi(*s);
        if (i < 0 || i >= n || j < 0 || j >= n || i == j || t < 0 || t >= S)
            throw std::runtime_error("ScheduledMatch out of range");
        if (slot_of[i * n + j] != -1) throw std::runtime_error("game scheduled twice");
        slot_of[i * n + j] = t;
    }
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if (i != j && slot_of[i * n + j] < 0) throw std::runtime_error("missing game in " + path);
    return slot_of;
}

void write_solution(const std::string& path, const Instance& inst, const std::vector<int>& slot_of, long infeasibility,
                    long objective, const std::string& solution_name) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path);
    const int n = inst.n;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Solution>\n  <MetaData>\n";
    out << "    <InstanceName>" << inst.name << "</InstanceName>\n";
    out << "    <SolutionName>" << solution_name << "</SolutionName>\n";
    out << "    <ObjectiveValue infeasibility=\"" << infeasibility << "\" objective=\"" << objective << "\"/>\n";
    out << "  </MetaData>\n  <Games>\n";
    std::vector<std::tuple<int, int, int>> games;
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if (i != j) games.emplace_back(slot_of[i * n + j], i, j);
    std::sort(games.begin(), games.end());
    for (auto [s, i, j] : games)
        out << "    <ScheduledMatch home=\"" << i << "\" away=\"" << j << "\" slot=\"" << s << "\"/>\n";
    out << "  </Games>\n</Solution>\n";
}

}  // namespace itc
