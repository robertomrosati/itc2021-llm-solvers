#pragma once

#include <algorithm>
#include <numeric>

namespace itc {

template <class Rng>
Schedule random_initial(const Instance& in, Rng& rng) {
  const int n = in.n, R = n - 1;
  std::vector<int> perm(n);
  std::iota(perm.begin(), perm.end(), 0);
  std::shuffle(perm.begin(), perm.end(), rng);
  std::vector<int> order1(R), order2(R);
  std::iota(order1.begin(), order1.end(), 0);
  std::iota(order2.begin(), order2.end(), 0);
  std::shuffle(order1.begin(), order1.end(), rng);
  std::shuffle(order2.begin(), order2.end(), rng);
  std::vector<Game> g;
  for (int r = 0; r < R; ++r) {
    std::vector<std::pair<int, int>> pairs;
    pairs.push_back({r, R});
    for (int k = 1; k < n / 2; ++k) pairs.push_back({(r + k) % R, (r - k + R) % R});
    for (auto [a, b] : pairs) {
      int x = perm[a], y = perm[b];
      if (rng() & 1) std::swap(x, y);
      g.push_back({x, y, order1[r]});
      g.push_back({y, x, R + order2[r]});
    }
  }
  return Schedule::from_games(n, in.S, g);
}

template <class Rng>
Schedule low_break_initial(const Instance& in, Rng& rng) {
  const int n = in.n, R = n - 1;
  std::vector<int> perm(n);
  std::iota(perm.begin(), perm.end(), 0);
  std::shuffle(perm.begin(), perm.end(), rng);
  const int rot = (int)(rng() % (uint64_t)R);
  const bool flip = rng() & 1;
  std::vector<Game> g;
  for (int r = 0; r < R; ++r) {
    int slot = (r + rot) % R;
    for (int k = 0; k < n / 2; ++k) {
      int a, b;
      bool a_home;
      if (k == 0) {
        a = R;
        b = r;
        a_home = (r % 2 == 0);
      } else {
        a = (r + k) % R;
        b = (r - k + R) % R;
        a_home = (k % 2 == 1);
      }
      if (flip) a_home = !a_home;
      int x = perm[a], y = perm[b];
      if (!a_home) std::swap(x, y);
      g.push_back({x, y, slot});
      g.push_back({y, x, R + slot});
    }
  }
  return Schedule::from_games(n, in.S, g);
}

}  // namespace itc
