-- fsim: top=bf_vhdl_alias_subprogram_constant_index_warning(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An element alias whose index is a constant of the subprogram initialized
-- from a generic, a deferred constant or a pure function call: not a static
-- name (IEEE 1076-2008 9.4.3: the constant is elaborated with each call),
-- accepted with FSIM-ELAB-VHALIAS-006 as other simulators accept it.
package bf_vhdl_alias_subprogram_constant_index_warning_pkg is
  constant deferred : integer;
  function id(x : integer) return integer;
end package;
package body bf_vhdl_alias_subprogram_constant_index_warning_pkg is
  constant deferred : integer := 1;
  function id(x : integer) return integer is begin return x; end;
end package body;

use work.bf_vhdl_alias_subprogram_constant_index_warning_pkg.all;
entity bf_vhdl_alias_subprogram_constant_index_warning is
  generic (G : integer := 3);
end;
architecture sim of bf_vhdl_alias_subprogram_constant_index_warning is
  constant from_generic : integer := G + 1;
  function by_generic(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := G;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  function by_deferred(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := deferred;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  function by_architecture(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := from_generic;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  -- A constant initialized from another such constant (9.4.3).
  function by_chain(v : bit_vector(7 downto 0)) return bit is
    constant c0 : integer := G;
    constant c : integer := c0 + 1;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  function by_call(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := id(7);
    alias x : bit is v(c);
  begin
    return x;
  end function;
begin
  process
    variable v : bit_vector(7 downto 0) := "10010110";
  begin
    assert by_generic(v) = '0' report "by_generic" severity failure;
    assert by_deferred(v) = '1' report "by_deferred" severity failure;
    assert by_architecture(v) = '1' report "by_architecture" severity failure;
    assert by_call(v) = '1' report "by_call" severity failure;
    assert by_chain(v) = '1' report "by_chain" severity failure;
    report "PASS";
    wait;
  end process;
end;
