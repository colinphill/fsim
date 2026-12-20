-- fsim: top=bf_context_reference_standard_arrays(t) top=bf_uvvm_type_alias_literals(t) top=bf_uvvm_unit_name_other_compile(t) std=2008 before=vhdl2008_before_uvvm_prerequisite.vhd.in
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 3 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_context_reference_standard_arrays ====
-- A unit whose context clause references a context declaration analyzed in
-- an earlier compile (IEEE 1076-2008 13.4) still sees STD.STANDARD's array
-- types through the implicit `use STD.STANDARD.all` (13.2): access types
-- designating INTEGER_VECTOR and BIT_VECTOR (5.4), allocated with run-time
-- bounds, iterated over 'RANGE and 'REVERSE_RANGE (16.2.3). UVVM ti_protected_types_pkg: `type t_cmd_idx_list_ptr is access
-- integer_vector;` after `context uvvm_util.uvvm_util_context;`.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
context work.bf_context_reference_standard_arrays_ctx;
package bf_context_reference_standard_arrays_pkg is
  type t_ptr is access integer_vector;
  type t_bits_ptr is access bit_vector;
  impure function total(n : natural) return integer;
  impure function ones(n : natural) return natural;
end package;
package body bf_context_reference_standard_arrays_pkg is
  impure function total(n : natural) return integer is
    variable p : t_ptr := new integer_vector(0 to n - 1);
    variable s : integer := 0;
  begin
    for j in p'range loop
      p(j) := 10 * j;
    end loop;
    for i in p'range loop
      s := s + p(i);
    end loop;
    deallocate(p);
    return s;
  end function;
  impure function ones(n : natural) return natural is
    variable b : t_bits_ptr := new bit_vector(n - 1 downto 0);
    variable c : natural := 0;
  begin
    for i in b'range loop
      if i mod 2 = 0 then
        b(i) := '1';
      end if;
    end loop;
    for i in b'reverse_range loop
      if b(i) = '1' then
        c := c + 1;
      end if;
    end loop;
    return c;
  end function;
end package body;
use work.bf_context_reference_standard_arrays_pkg.all;
entity bf_context_reference_standard_arrays is
end entity;
architecture t of bf_context_reference_standard_arrays is
begin
  process
    variable n : natural := 4;
  begin
    assert total(n) = 60 report "FAIL total " & integer'image(total(n)) severity failure;
    assert ones(n + 1) = 3 report "FAIL ones " & integer'image(ones(n + 1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_type_alias_literals ====
-- IEEE 1076-2008 6.6.3: a nonobject alias whose name denotes an enumeration
-- (physical) type implicitly declares an alias of each literal (unit) and of
-- each predefined operation of the type, immediately after it. Here the
-- aliased types are declared in another source (UVVM vvc_cmd_pkg: `alias
-- t_operation is work.transaction_pkg.t_operation;`), and a unit that uses
-- only the alias's package sees the literals through it; AWAIT_DONE is also
-- a literal of another visible type, so the formal's type selects (12.5).
-- The companion source is compiled first, in its own compile.
-- nvc 1.23.1 passes all but the units: it does not declare the 6.6.3 d)
-- unit aliases (TICK, TOCK: "is not a physical unit"); without the t_span
-- lines it passes. Vivado xsim 2025.2.1 declares neither the d) unit nor the
-- e) operation aliases ("found '0' definitions of operator ="). fsim follows
-- the LRM (IEEE 1076-2008 6.6.3 c), d), e)).
package bf_uvvm_type_alias_literals_alias is
  alias t_op is work.bf_uvvm_type_alias_ops.t_op;
  alias t_span is work.bf_uvvm_type_alias_ops.t_span;
  -- Names after the alias in its own package see the implicit aliases.
  constant C_FIRST : t_op := WRITE_OP;
end package;

use work.bf_uvvm_type_alias_cmds.all;
use work.bf_uvvm_type_alias_literals_alias.all;
package bf_uvvm_type_alias_literals_user is
  procedure pos_of(constant o : in t_op; variable r : out integer);
end package;

package body bf_uvvm_type_alias_literals_user is
  procedure pos_of(constant o : in t_op; variable r : out integer) is
  begin
    r := t_op'pos(o);
  end procedure;
end package body;

use work.bf_uvvm_type_alias_cmds.all;
use work.bf_uvvm_type_alias_literals_alias.all;
use work.bf_uvvm_type_alias_literals_user.all;
entity bf_uvvm_type_alias_literals is
end entity;

architecture t of bf_uvvm_type_alias_literals is
begin
  process
    variable r    : integer;
    variable v    : t_op   := AWAIT_DONE;
    variable c    : t_cmd  := AWAIT_DONE;
    variable span : t_span := 3 tock;
  begin
    pos_of(AWAIT_DONE, r);
    assert r = 2 report "FAIL: overloaded literal by the formal" severity failure;
    assert v = AWAIT_DONE and v /= WRITE_OP and C_FIRST < v
      report "FAIL: literals and operations through the alias" severity failure;
    assert c = AWAIT_DONE report "FAIL: the other type's literal" severity failure;
    assert span = 30 tick and span > tock
      report "FAIL: units through the alias" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_unit_name_other_compile ====
-- IEEE 1076-2008 5.2.4.1: a physical literal's abstract literal is optional;
-- a unit name alone (`tock`) is the literal 1 tock (9.3.2). Here the physical
-- type is declared in a package compiled before, in another compile.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use work.bf_uvvm_unit_name_types.all;
entity bf_uvvm_unit_name_other_compile is
end entity;

architecture t of bf_uvvm_unit_name_other_compile is
  constant C_STEP : t_span := tack;
begin
  process
    variable span : t_span := 30 tick;
  begin
    assert span > tock report "FAIL: unit name as a value" severity failure;
    assert span = 3 * tock report "FAIL: unit name in an expression" severity failure;
    assert C_STEP = 10 tock and C_STEP / tock = 10
      report "FAIL: unit name in a constant" severity failure;
    span := tack;
    assert span = 100 tick report "FAIL: unit name assigned" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
