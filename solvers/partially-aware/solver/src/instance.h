// ITC2021 instance in RobinX format, as described in the official manual
// "ITC2021 - Sports Timetabling Problem Description and File Format".
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace itc {

enum class Kind { CA1, CA2, CA3, CA4, GA1, BR1, BR2, FA2, SE1 };

const char* kind_name(Kind k);

struct Constraint {
    Kind kind;
    bool hard = false;
    int penalty = 1;
    std::vector<int> teams;   // CA1, BR1, BR2, FA2, SE1
    std::vector<int> teams1;  // CA2, CA3, CA4
    std::vector<int> teams2;  // CA2, CA3, CA4
    std::vector<int> slots;   // empty for CA3 (all windows) and SE1
    std::vector<std::pair<int, int>> meetings;  // GA1, (home, away)
    int min = 0;
    int max = 0;
    int intp = 0;
    std::string mode;   // CA1 (H/A), FA2 (H)
    std::string mode1;  // CA2-CA4 (H/A/HA), SE1 (SLOTS), BR1 (LEQ)
    std::string mode2;  // CA2/CA4 (GLOBAL/EVERY), CA3 (SLOTS), BR1 (H/A/HA), BR2 (LEQ)
    int index = 0;      // position in the file, used in reports
};

struct Instance {
    std::string name;
    int n = 0;  // teams
    int S = 0;  // slots = 2(n-1)
    bool phased = false;
    std::vector<Constraint> cons;
};

Instance load_instance(const std::string& path);

}  // namespace itc
