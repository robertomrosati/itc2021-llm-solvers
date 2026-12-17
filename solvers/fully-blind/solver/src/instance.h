// ITC2021 problem instance (RobinX subset described in OrganizationITC2021_V7.pdf).
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace itc {

constexpr int kMaxTeams = 32;  // team masks are uint32_t
constexpr int kMaxSlots = 64;  // slot masks are uint64_t

enum class CType : uint8_t { CA1, CA2, CA3, CA4, GA1, BR1, BR2, FA2, SE1 };
const char* ctype_name(CType t);

// Home/away mode of a constraint.
enum class HMode : uint8_t { H, A, HA };

// One constraint as written in the instance file.
struct Constraint {
  CType type;
  bool hard = false;
  int penalty = 1;
  int min = 0;
  int max = 0;           // max, or intp for BR1/BR2/FA2/CA3 window length is in intp
  int intp = 0;          // CA3 window length; BR1/BR2/FA2 limit
  HMode mode = HMode::HA;  // CA1 mode, CA2/CA3/CA4 mode1, BR1 mode2
  bool every = false;      // CA4 mode2 == EVERY
  std::vector<int> teams1;  // teams (CA1, BR1, BR2, FA2, SE1) or teams1
  std::vector<int> teams2;
  std::vector<int> slots;
  std::vector<std::pair<int, int>> meetings;  // GA1 (home, away)
  int index = 0;           // position among all constraints of the file
  std::string xml;         // the original element, for reports
};

struct Instance {
  std::string name;   // InstanceName from metadata
  std::string path;   // file it was read from
  int n = 0;          // teams
  int S = 0;          // slots = 2(n-1)
  bool phased = false;
  std::vector<Constraint> cons;

  static Instance read(const std::string& path);
  int half() const { return S / 2; }  // slots [0, half) form the first half when phased
};

}  // namespace itc
