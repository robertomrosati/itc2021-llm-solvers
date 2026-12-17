"""CP-SAT model of an ITC2021 instance, shared by the feasibility and the optimisation code.

Variables
  x[i, j, s]  team i plays at home against j in slot s
  p[i, j, s]  i < j: the pair meets in slot s, whatever the venue (x[i, j, s] + x[j, i, s])
  h[t, s]     team t plays at home in slot s
  y[i, j]     i < j, phased instances with orient=True: i is at home in the first-half meeting
  break vars  created on demand for BR1/BR2: same venue in s-1 and s (any, home or away)
With venues_only=True there are only h and the break variables: the model has the constraints
that depend on the venue patterns alone (tools/features.py) and conditions on h that the venue
pattern of every timetable satisfying the other hard constraints satisfies (_venue_relaxation).

Every constraint becomes "counters" (a linear expression with bounds lo/hi and a penalty) or
one of the two special forms (FA2, SE1), with the deviation semantics of the official manual,
the same as tools/check.py. Hard constraints are posted as constraints (hard="constraint") or as
deviation variables summed in `hard_cost` (hard="slack"); soft constraints are summed in
`soft_cost` when soft=True. With x fixed, minimising either sum gives exactly the cost that
check.py computes (tools/test_cpsat_model.py checks this).

Redundant constraints, all implied by the model, are switched on by name in `redundant`:
  slot_home  n/2 teams at home in every slot
  team_home  n-1 home games for every team
  groups     for each group G of a CA2/CA4 constraint with teams1 == teams2: |G|(|G|-1)/2
             internal games per half (phased) or per season, and at most |G|/2 per slot
"""
import os
import sys

from ortools.sat.python import cp_model

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check  # noqa: E402
import features  # noqa: E402

REDUNDANT = ("slot_home", "team_home", "groups")


class Model:
    def __init__(self, inst, hard="constraint", soft=False, redundant=(), orient=False, venues_only=False):
        assert hard in ("constraint", "slack")
        unknown = set(redundant) - set(REDUNDANT)
        assert not unknown, unknown
        self.inst = inst
        self.n, self.S, self.phased = inst["n"], inst["S"], inst["phased"]
        self.hard_mode, self.with_soft = hard, soft
        self.m = cp_model.CpModel()
        n, S, m = self.n, self.S, self.m
        T = range(n)
        self.y = {}
        self._brk = {}
        self.terms = []  # (constraint index, hard, penalty, deviation variable)
        self.unsupported = set()
        if venues_only:
            self.x, self.p = {}, {}
            self.h = {(t, s): m.new_bool_var(f"h{t}_{s}") for t in T for s in range(S)}
            self._venue_relaxation()
            for k, el in enumerate(inst["cons"]):
                if features.dependency(el, n) == "pattern":
                    self._con = k
                    self._compile(el)
            self.hard_cost = cp_model.LinearExpr.weighted_sum([d for _, hd, _, d in self.terms if hd],
                                                              [w for _, hd, w, _ in self.terms if hd])
            self.soft_cost = 0
            return
        self.x = {(i, j, s): m.new_bool_var(f"x{i}_{j}_{s}") for i in T for j in T if i != j for s in range(S)}
        self.p = {(i, j, s): m.new_bool_var(f"p{i}_{j}_{s}") for i in T for j in T if i < j for s in range(S)}
        self.h = {(t, s): m.new_bool_var(f"h{t}_{s}") for t in T for s in range(S)}
        x, p, h = self.x, self.p, self.h
        for i in T:
            for j in T:
                if i != j:
                    m.add_exactly_one(x[i, j, s] for s in range(S))
        for t in T:
            for s in range(S):
                m.add_exactly_one([x[t, j, s] for j in T if j != t] + [x[j, t, s] for j in T if j != t])
                m.add(h[t, s] == sum(x[t, j, s] for j in T if j != t))
        for (i, j, s), v in p.items():
            m.add(v == x[i, j, s] + x[j, i, s])
        if self.phased:
            half = S // 2
            for i in T:
                for j in T:
                    if i < j:
                        m.add_exactly_one(p[i, j, s] for s in range(half))
            if orient:
                for i in T:
                    for j in T:
                        if i < j:
                            yv = self.y[i, j] = m.new_bool_var(f"y{i}_{j}")
                            for s in range(S):
                                first = s < half
                                # x[i,j,s] = p and (i home in first half) == first
                                m.add_implication(x[i, j, s], yv if first else yv.negated())
                                m.add_implication(x[j, i, s], yv.negated() if first else yv)
        for k, el in enumerate(inst["cons"]):
            self._con = k
            self._compile(el)
        if "slot_home" in redundant:
            for s in range(S):
                m.add(sum(h[t, s] for t in T) == n // 2)
        if "team_home" in redundant:
            for t in T:
                m.add(sum(h[t, s] for s in range(S)) == n - 1)
        if "groups" in redundant:
            self._group_cuts()
        self.hard_cost = cp_model.LinearExpr.weighted_sum([d for _, hd, _, d in self.terms if hd],
                                                          [w for _, hd, w, _ in self.terms if hd])
        self.soft_cost = cp_model.LinearExpr.weighted_sum([d for _, hd, _, d in self.terms if not hd],
                                                          [w for _, hd, w, _ in self.terms if not hd])

    # ----- helpers on the timetable variables

    def pair(self, i, j, s):
        return self.p[min(i, j), max(i, j), s]

    def games_of(self, t, opps, slots, mode):
        """Literals of the games of t against opps in slots, with t's venue in mode (H, A, HA)."""
        n = self.n
        opps = set(opps) - {t}
        if len(opps) == n - 1:  # all opponents: the count depends on the venue pattern only
            return None
        out = []
        for s in slots:
            for j in opps:
                if mode == "HA":
                    out.append(self.pair(t, j, s))
                    continue
                if mode == "H":
                    out.append(self.x[t, j, s])
                if mode == "A":
                    out.append(self.x[j, t, s])
        return out

    def venue_count(self, t, slots, mode):
        """Number of slots in which t plays with venue mode (H, A or HA = any)."""
        if mode == "H":
            return sum(self.h[t, s] for s in slots)
        if mode == "A":
            return sum(1 - self.h[t, s] for s in slots)
        return len(slots)

    def count_vs(self, t, opps, slots, mode):
        lits = self.games_of(t, opps, slots, mode)
        return self.venue_count(t, slots, mode) if lits is None else sum(lits)

    def brk(self, t, s, mode="HA"):
        """Break of team t at slot s >= 1 (same venue in s-1 and s); mode H/A restricts the venue."""
        key = (t, s, mode)
        if key not in self._brk:
            m, a, c = self.m, self.h[t, s - 1], self.h[t, s]
            b = m.new_bool_var(f"b{mode}{t}_{s}")
            # the convex hull of each definition as linear inequalities, so that the LP
            # relaxation sees the breaks (a bool_xor is only propagated, never linearised,
            # and with it CP-SAT does not find venue patterns within tight break bounds)
            if mode == "HA":  # b = (a == c)
                m.add(b >= a + c - 1)
                m.add(b >= 1 - a - c)
                m.add(b <= 1 + a - c)
                m.add(b <= 1 - a + c)
            elif mode == "H":  # b = a and c
                m.add(b <= a)
                m.add(b <= c)
                m.add(b >= a + c - 1)
            else:  # b = not a and not c
                m.add(b <= 1 - a)
                m.add(b <= 1 - c)
                m.add(b >= 1 - a - c)
            self._brk[key] = b
        return self._brk[key]

    # ----- constraints

    def _counter(self, expr, lo, hi, el, ub):
        """Post lo <= expr <= hi (None = unbounded) as a constraint or as a deviation."""
        hard = el.get("type") == "HARD"
        if not hard and not self.with_soft:
            return
        pen = int(el.get("penalty", "1"))
        if isinstance(expr, int):  # e.g. a count over all opponents in HA mode
            dev = (lo - expr if lo is not None and expr < lo else 0) + (expr - hi if hi is not None and expr > hi else 0)
            if dev == 0:
                return
            if hard and self.hard_mode == "constraint":
                self.m.add_bool_or([])  # infeasible by construction
                return
            expr = self.m.new_constant(expr)
        if hard and self.hard_mode == "constraint":
            if lo is not None:
                self.m.add(expr >= lo)
            if hi is not None:
                self.m.add(expr <= hi)
            return
        d = self.m.new_int_var(0, max(ub, 0), "dev")
        if lo is not None:
            self.m.add(d >= lo - expr)
        if hi is not None:
            self.m.add(d >= expr - hi)
        self.terms.append((self._con, hard, pen, d))

    def _compile(self, el):
        tag, ints, S = el.tag, check.ints, self.S
        if tag == "CA1":
            slots = ints(el.get("slots"))
            for t in ints(el.get("teams")):
                self._counter(self.venue_count(t, slots, el.get("mode")), None, int(el.get("max")), el, len(slots))
        elif tag == "CA2":
            slots, T2 = ints(el.get("slots")), ints(el.get("teams2"))
            for t in ints(el.get("teams1")):
                self._counter(self.count_vs(t, T2, slots, el.get("mode1")), None, int(el.get("max")), el, len(slots))
        elif tag == "CA3":
            k, T2 = int(el.get("intp")), ints(el.get("teams2"))
            for t in ints(el.get("teams1")):
                for w in range(S - k + 1):
                    self._counter(self.count_vs(t, T2, range(w, w + k), el.get("mode1")), None, int(el.get("max")),
                                  el, k)
        elif tag == "CA4":
            T1, T2, mode = set(ints(el.get("teams1"))), set(ints(el.get("teams2"))), el.get("mode1")
            slots = ints(el.get("slots"))
            groups = [slots] if el.get("mode2") == "GLOBAL" else [[s] for s in slots]
            for g in groups:
                expr, ub = self._ca4_expr(T1, T2, mode, g)
                self._counter(expr, None, int(el.get("max")), el, ub)
        elif tag == "GA1":
            slots = ints(el.get("slots"))
            lits = [self.x[i, j, s] for (i, j) in check.meetings(el.get("meetings")) for s in slots]
            self._counter(sum(lits), int(el.get("min")), int(el.get("max")), el, len(lits))
        elif tag == "BR1":
            slots = [s for s in ints(el.get("slots")) if s >= 1]
            for t in ints(el.get("teams")):
                self._counter(sum(self.brk(t, s, el.get("mode2")) for s in slots), None, int(el.get("intp")), el,
                              len(slots))
        elif tag == "BR2":
            slots = [s for s in ints(el.get("slots")) if s >= 1]
            teams = ints(el.get("teams"))
            self._counter(sum(self.brk(t, s) for t in teams for s in slots), None, int(el.get("intp")), el,
                          len(slots) * len(teams))
        elif tag == "FA2":
            self._fa2(el)
        elif tag == "SE1":
            self._se1(el)
        else:
            self.unsupported.add(tag)

    def _ca4_expr(self, T1, T2, mode, slots):
        n = self.n
        if T2 == set(range(n)) and mode in ("H", "A"):
            # every game of a T1 team with venue `mode` counts once
            return sum(self.venue_count(t, slots, mode) for t in T1), len(T1) * len(slots)
        ordered = set()
        for i in T1:
            for j in T2:
                if i == j:
                    continue
                if mode in ("H", "HA"):
                    ordered.add((i, j))
                if mode in ("A", "HA"):
                    ordered.add((j, i))
        lits = []
        for (i, j) in ordered:
            if (j, i) in ordered:
                if i < j:  # both venues count: the meeting itself
                    lits += [self.p[i, j, s] for s in slots]
            else:
                lits += [self.x[i, j, s] for s in slots]
        return sum(lits), min(len(lits), len(slots) * n // 2)

    def _fa2(self, el):
        hard = el.get("type") == "HARD"
        if not hard and not self.with_soft:
            return
        k, S = int(el.get("intp")), self.S
        teams, slots = check.ints(el.get("teams")), check.ints(el.get("slots"))
        cum = {t: [] for t in teams}
        for t in teams:
            acc = 0
            for s in range(S):
                acc = acc + self.h[t, s]
                cum[t].append(acc)
        for a in range(len(teams)):
            for b in range(a + 1, len(teams)):
                ta, tb = teams[a], teams[b]
                diffs = [cum[ta][s] - cum[tb][s] for s in slots]
                if hard and self.hard_mode == "constraint":
                    for d in diffs:
                        self.m.add(d <= k)
                        self.m.add(d >= -k)
                    continue
                dev = self.m.new_int_var(0, S, "dev")
                for d in diffs:
                    self.m.add(dev >= d - k)
                    self.m.add(dev >= -d - k)
                self.terms.append((self._con, hard, int(el.get("penalty", "1")), dev))

    def _se1(self, el):
        hard = el.get("type") == "HARD"
        if not hard and not self.with_soft:
            return
        mn, S = int(el.get("min")), self.S
        teams = check.ints(el.get("teams"))
        for a in range(len(teams)):
            for b in range(a + 1, len(teams)):
                i, j = teams[a], teams[b]
                if hard and self.hard_mode == "constraint":
                    # both meetings inside a window of mn + 1 slots leave fewer than mn slots between them
                    for w in range(S - mn):
                        self.m.add(sum(self.pair(i, j, s) for s in range(w, w + mn + 1)) <= 1)
                    continue
                pos_ij = sum(s * self.x[i, j, s] for s in range(S))
                pos_ji = sum(s * self.x[j, i, s] for s in range(S))
                gap = self.m.new_int_var(1, S - 1, "gap")
                self.m.add_abs_equality(gap, pos_ij - pos_ji)
                dev = self.m.new_int_var(0, mn + 1, "dev")
                self.m.add(dev >= mn + 1 - gap)
                self.terms.append((self._con, hard, int(el.get("penalty", "1")), dev))

    def _group_cuts(self):
        """Implied counts of the internal games of the team groups used by CA2/CA4."""
        groups = set()
        for el in self.inst["cons"]:
            if el.tag in ("CA2", "CA4"):
                T1, T2 = frozenset(check.ints(el.get("teams1"))), frozenset(check.ints(el.get("teams2")))
                if T1 == T2 and 3 <= len(T1) < self.n:
                    groups.add(T1)
        S = self.S
        periods = [range(S // 2), range(S // 2, S)] if self.phased else [range(S)]
        per_period = 1 if self.phased else 2
        for G in sorted(groups, key=sorted):
            g = sorted(G)
            pairs = [(g[a], g[b]) for a in range(len(g)) for b in range(a + 1, len(g))]
            for slots in periods:
                self.m.add(sum(self.p[i, j, s] for (i, j) in pairs for s in slots) == per_period * len(pairs))
            for s in range(S):
                self.m.add(sum(self.p[i, j, s] for (i, j) in pairs) <= len(g) // 2)

    def _venue_relaxation(self):
        """Conditions on h alone that hold for the venues of every feasible timetable.

        n/2 teams at home in every slot and n-1 home games per team; every pair has a slot in
        which i is at home and j away and one with the venues reversed, one in each half on
        phased instances; for each group G of a CA4 constraint with teams1 == teams2, the
        internal meetings of a slot, at most min(home, away teams of G), add up to the
        |G|(|G|-1)/2 meetings of a half (phased) or twice that (season), and the hard CA4
        constraints on G bound them in their slots; the games that a hard GA1 requires
        (min > 0) need their venues in enough of its slots, with one game per team and slot.
        """
        n, S, m, h = self.n, self.S, self.m, self.h
        T = range(n)
        half = S // 2
        for s in range(S):
            m.add(sum(h[t, s] for t in T) == n // 2)
        for t in T:
            m.add(sum(h[t, s] for s in range(S)) == n - 1)
        for i in T:
            for j in range(i + 1, n):
                a, c = {}, {}  # a[s] <= (i home, j away), c[s] <= (j home, i away)
                for s in range(S):
                    a[s], c[s] = m.new_bool_var(""), m.new_bool_var("")
                    m.add(a[s] <= h[i, s])
                    m.add(a[s] <= 1 - h[j, s])
                    m.add(c[s] <= h[j, s])
                    m.add(c[s] <= 1 - h[i, s])
                if self.phased:
                    u = m.new_bool_var("")  # i at home in the first-half meeting
                    m.add(sum(a[s] for s in range(half)) >= u)
                    m.add(sum(c[s] for s in range(half, S)) >= u)
                    m.add(sum(c[s] for s in range(half)) >= 1 - u)
                    m.add(sum(a[s] for s in range(half, S)) >= 1 - u)
                else:
                    m.add(sum(a.values()) >= 1)
                    m.add(sum(c.values()) >= 1)
        periods = [range(half), range(half, S)] if self.phased else [range(S)]
        per_period = 1 if self.phased else 2
        meet = {}
        for el in self.inst["cons"]:
            if el.tag != "CA4":
                continue
            G = frozenset(check.ints(el.get("teams1")))
            if G != frozenset(check.ints(el.get("teams2"))) or not 2 <= len(G) < n:
                continue
            if G not in meet:
                g = len(G)
                meet[G] = {s: m.new_int_var(0, g // 2, "") for s in range(S)}
                for s in range(S):
                    home = sum(h[t, s] for t in G)
                    m.add(meet[G][s] <= home)
                    m.add(meet[G][s] <= g - home)
                for slots in periods:
                    m.add(sum(meet[G][s] for s in slots) == per_period * g * (g - 1) // 2)
            if el.get("type") == "HARD":
                slots = check.ints(el.get("slots"))
                groups = [slots] if el.get("mode2") == "GLOBAL" else [[s] for s in slots]
                for sl in groups:
                    m.add(sum(meet[G][s] for s in sl) <= int(el.get("max")))
        for el in self.inst["cons"]:
            if el.tag != "GA1" or el.get("type") != "HARD" or int(el.get("min")) <= 0:
                continue
            games = {}
            for (i, j) in set(check.meetings(el.get("meetings"))):
                for s in check.ints(el.get("slots")):
                    g = games[i, j, s] = m.new_bool_var("")
                    m.add(g <= h[i, s])
                    m.add(g <= 1 - h[j, s])
            m.add(sum(games.values()) >= int(el.get("min")))
            for (i, j) in set(check.meetings(el.get("meetings"))):
                m.add(sum(g for (a, b, _), g in games.items() if (a, b) == (i, j)) <= 1)
            for t in T:
                for s in check.ints(el.get("slots")):
                    m.add(sum(g for (a, b, u), g in games.items() if u == s and t in (a, b)) <= 1)

    def periods(self):
        """Slot sets in which every pair meets a fixed number of times: halves or season."""
        S = self.S
        return ([range(S // 2), range(S // 2, S)], 1) if self.phased else ([range(S)], 2)

    def subset_cut(self, T, slots, need):
        """Venues-only model: the teams T can play at most min(home, away) internal games
        per slot, and need `need` internal games in `slots`."""
        m, h, g = self.m, self.h, len(T)
        meet = []
        for s in slots:
            v = m.new_int_var(0, g // 2, "")
            home = sum(h[t, s] for t in T)
            m.add(v <= home)
            m.add(v <= g - home)
            meet.append(v)
        m.add(sum(meet) >= need)

    # ----- solving helpers

    def minimize(self, hard_weight=1, soft_weight=1):
        self.m.minimize(hard_weight * self.hard_cost + soft_weight * self.soft_cost)

    def hint(self, games, model=None):
        """Solution hint from a timetable given as (home, away, slot) triples."""
        model = model or self.m
        at = {(i, j): s for i, j, s in games}
        model.clear_hints()
        for (i, j, s), v in self.x.items():
            model.add_hint(v, at[i, j] == s)

    def fixed_copy(self, games, free):
        """Copy of the model where every game not in `free` (a set of (home, away)) keeps its slot.

        The free games can only take the slots left open by the fixed ones. Returns a CpModel
        whose variables have the same proto indices as this model's.
        """
        c = self.m.clone()
        at = {(i, j): s for i, j, s in games}
        for (i, j), s0 in at.items():
            if (i, j) in free:
                continue
            for s in range(self.S):
                d = c.proto.variables[self.x[i, j, s].index].domain
                d[0] = d[1] = 1 if s == s0 else 0
        return c

    def decode(self, solver):
        return sorted(((i, j, s) for (i, j, s), v in self.x.items() if solver.boolean_value(v)), key=lambda g: (g[2], g[0]))


def write_solution(path, inst, games, name, infeasibility, objective):
    with open(path, "w") as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<Solution>\n  <MetaData>\n')
        f.write(f"    <InstanceName>{inst['name']}</InstanceName>\n    <SolutionName>{name}</SolutionName>\n")
        f.write(f'    <ObjectiveValue infeasibility="{infeasibility}" objective="{objective}"/>\n')
        f.write("  </MetaData>\n  <Games>\n")
        for i, j, s in sorted(games, key=lambda g: (g[2], g[0])):
            f.write(f'    <ScheduledMatch home="{i}" away="{j}" slot="{s}"/>\n')
        f.write("  </Games>\n</Solution>\n")
