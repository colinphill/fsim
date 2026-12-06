-- fsim: top=bf_uvvm_static_index_outside_range_unevaluated(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An index outside the index range of its prefix is an error only when the
-- name is evaluated (IEEE 1076-2008 8.4). Here a subprogram is called with
-- the actual NO_ALERT, whose position lies below the range NOTE to ERROR of
-- the indexed arrays, and indexes them only under `if l /= NO_ALERT`: of a
-- formal, of a record formal and of an object an access value designates,
-- with one-bit (BOOLEAN) and wider (NATURAL) elements. UVVM
-- hierarchy_linked_list_pkg alert: v_current_ptr.element_data
-- .alert_level_print(alert_level).
-- nvc 1.23.1: PASS. Vivado xsim 2025.2.1: xelab aborts (std::logic_error).
entity bf_uvvm_static_index_outside_range_unevaluated is end entity;
architecture t of bf_uvvm_static_index_outside_range_unevaluated is
  type t_level is (NO_ALERT, NOTE, WARNING, ERROR);
  type t_print is array (NOTE to t_level'right) of boolean;
  type t_counts is array (NOTE to t_level'right) of natural;
  type t_rec is record
    name : string;
    print : t_print;
    counts : t_counts;
  end record;
  type t_ptr is access t_rec;
  function shown(l : t_level; p : t_print) return boolean is
  begin
    if l /= NO_ALERT then
      return p(l);
    end if;
    return false;
  end function;
  function shown_rec(l : t_level; r : t_rec) return boolean is
  begin
    if l /= NO_ALERT then
      return r.print(l);
    end if;
    return false;
  end function;
  procedure shown_ptr(l : t_level; variable p : inout t_ptr; b : out boolean; n : out natural) is
  begin
    b := false;
    n := 99;
    if l /= NO_ALERT then
      b := p.print(l);
      n := p.counts(l);
      p.counts(l) := p.counts(l) + 1;
    end if;
  end procedure;
begin
  process
    variable p : t_print := (false, true, true);
    variable r : t_rec(name(1 to 3)) := ("abc", (true, false, true), (others => 0));
    variable a : t_ptr := new t_rec'("abcd", (true, true, false), (4, 5, 6));
    variable b : boolean;
    variable n : natural;
  begin
    assert shown(ERROR, p) and not shown(NOTE, p) and not shown(NO_ALERT, p)
      report "FAIL plain" severity failure;
    assert shown_rec(ERROR, r) and not shown_rec(WARNING, r) and not shown_rec(NO_ALERT, r)
      report "FAIL record" severity failure;
    shown_ptr(WARNING, a, b, n);
    assert b and n = 5 report "FAIL access warning" severity failure;
    shown_ptr(ERROR, a, b, n);
    assert not b and n = 6 report "FAIL access error" severity failure;
    shown_ptr(NO_ALERT, a, b, n);
    assert not b and n = 99 and a.counts = (4, 6, 7) report "FAIL access no_alert" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
