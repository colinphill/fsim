-- fsim: top=bf_uvvm_protected_string_private_variable(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A private variable of a protected type may be of a STRING subtype (IEEE
-- 1076-2008 5.6.3): it is initialized from its declaration and read and
-- assigned by the methods, here of a protected type of a generic package
-- instance (4.9). UVVM generic_sb_pkg: variable priv_scope :
-- string(1 to C_LOG_SCOPE_WIDTH) := (1 to 4 => "?_SB", others => NUL) and
-- priv_scope := pad_string(scope, NUL, C_LOG_SCOPE_WIDTH); an aggregate assigned in a
-- method (priv_scope := (others => NUL)) takes the variable's index range (9.3.3.3).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_psv_generic is
  generic (type t_elem; constant C_W : natural);
  type t_sb is protected
    procedure set_scope(constant scope : in string);
    procedure clear_scope;
    impure function get_scope return string;
  end protected;
end package;
package body bf_uvvm_psv_generic is
  function pad_string(val : string; char : character; width : natural) return string is
    constant C_VAL_NORMALISED : string(1 to val'length) := val;
    variable v_result : string(1 to maximum(1, width));
  begin
    if width = 0 then return "";
    elsif width <= C_VAL_NORMALISED'length then return C_VAL_NORMALISED(1 to width);
    else
      v_result := (others => char);
      v_result(1 to C_VAL_NORMALISED'length) := C_VAL_NORMALISED;
    end if;
    return v_result;
  end function;
  type t_sb is protected body
    variable priv_scope : string(1 to C_W) := (1 to 4 => "?_SB", others => NUL);
    procedure set_scope(constant scope : in string) is
    begin
      priv_scope := pad_string(scope, NUL, C_W);
    end procedure;
    procedure clear_scope is
    begin
      priv_scope := (others => NUL);
    end procedure;
    impure function get_scope return string is
    begin
      return priv_scope;
    end function;
  end protected body;
end package body;
package bf_uvvm_psv_instance is new work.bf_uvvm_psv_generic generic map (t_elem => integer, C_W => 8);
use work.bf_uvvm_psv_instance.all;
entity bf_uvvm_protected_string_private_variable is
end entity;
architecture t of bf_uvvm_protected_string_private_variable is
  shared variable sb : t_sb;
begin
  process
    variable s : string(1 to 8);
  begin
    s := sb.get_scope;
    assert s(1 to 4) = "?_SB" and s(5) = NUL report "FAIL initial" severity failure;
    sb.set_scope("ABC");
    s := sb.get_scope;
    assert s(1 to 3) = "ABC" and s(4) = NUL report "FAIL" severity failure;
    sb.set_scope("ABCDEFGHIJ");
    assert sb.get_scope = "ABCDEFGH" report "FAIL truncated" severity failure;
    sb.clear_scope;
    assert sb.get_scope = (1 to 8 => NUL) report "FAIL cleared" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
