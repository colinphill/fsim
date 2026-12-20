-- fsim-expect: FSIM-FE-VHDECL-001 std=2008 lines=11-30
-- fsim-expect: FSIM-FE-VHDECL-001 std=2008 lines=33-51
-- fsim-expect: FSIM-FE-VHDECL-004 std=2008 lines=54-76
-- fsim-expect: FSIM-FE-VHDECL-004 std=2008 lines=79-107
-- fsim-expect: FSIM-FE-VHDECL-004 std=2008 lines=110-124
-- fsim-expect: FSIM-FE-VHDECL-005 std=2008 lines=127-143
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 6 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== e5_architecture_nested_package_deferred_constant ====
-- IEEE 1076-2008 4.8: a deferred constant of a package declared in an
-- architecture has its full declaration in that package's body, in the same
-- declarative part; here the body omits it.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3256).
entity e5_architecture_nested_package_deferred_constant is
end entity;

architecture a of e5_architecture_nested_package_deferred_constant is
  package inner is
    constant c : integer;
  end package inner;
  package body inner is
  end package body inner;
begin
  process
  begin
    report integer'image(inner.c);
    wait;
  end process;
end architecture;

-- ==== e5_nested_package_deferred_constant ====
-- IEEE 1076-2008 4.8: a deferred constant of a package declared in a package
-- body has its full declaration in that package's body; here the nested
-- body omits it. The body is the one analysis linked to the package.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3256).
package e5_nested_package_deferred_constant is
  procedure x;
end package;

package body e5_nested_package_deferred_constant is
  package inner_c2 is
    constant c : integer;
  end package inner_c2;
  package body inner_c2 is
  end package body inner_c2;
  procedure x is
  begin
    report integer'image(inner_c2.c);
  end procedure;
end package body;

-- ==== e5_nested_package_subprogram_body_missing ====
-- IEEE 1076-2008 4.8, 4.10: each subprogram a package declares has a
-- conforming body in its package body; the body of a package declared in a
-- package body omits the body of OTHER.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3724).
package e5_nested_package_subprogram_body_missing is
  procedure x;
end package;

package body e5_nested_package_subprogram_body_missing is
  package inner_c4 is
    procedure run;
    procedure other;
  end package inner_c4;
  package body inner_c4 is
    procedure run is
    begin
    end procedure;
  end package body inner_c4;
  procedure x is
  begin
    inner_c4.run;
  end procedure;
end package body;

-- ==== k5_conforming_body_alias_subtype ====
-- IEEE 1076-2019 4.10: a subprogram body conforms to its declaration only
-- when both specifications are the same sequence of lexical elements
-- (apart from a numeric literal of the same value and a simple name
-- replaced by an expanded name of the same declaration). The bodies of the
-- uninstantiated subprograms below write their parameter and result
-- subtypes through an alias of the subtype (6.6.2) and through a subtype
-- declared as that subtype (6.3): the same subtype, but different lexical
-- elements, so neither body conforms and the package body is rejected
-- when it is analyzed.
package k5_cb_pkg is
  subtype word is integer range 0 to 1000;
  subtype same_word is word;
  alias word_alias is word;
  function bump generic (type T) parameter (x : T; n : word) return word;
  procedure store generic (type T)
    parameter (x : in T; n : in word; variable r : out word);
end package;
package body k5_cb_pkg is
  function bump generic (type T) parameter (x : T; n : word_alias)
    return same_word is
  begin
    return n + 1;
  end function;
  procedure store generic (type T)
    parameter (x : in T; n : in same_word; variable r : out word_alias) is
  begin
    r := n * 2;
  end procedure;
end package body;

-- ==== k5_conforming_body_subtype_respelled ====
-- IEEE 1076-2019 4.10: the body of a package subprogram whose parameter is
-- written through a subtype declared as the declaration's subtype (6.3)
-- has a different sequence of lexical elements, so it does not conform;
-- the package subprogram then has no body (4.7).
package k5_cr_pkg is
  subtype word is integer range 0 to 1000;
  subtype same_word is word;
  function twice (n : word) return word;
end package;
package body k5_cr_pkg is
  function twice (n : same_word) return word is
  begin
    return n * 2;
  end function;
end package body;

-- ==== k5_protected_method_no_body ====
-- IEEE 1076-2019 5.6.2, 5.6.3, 4.10: each subprogram a protected type
-- declaration declares has a conforming body in the protected type body;
-- ADD's body takes BOOLEAN, the declaration INTEGER.
entity k5_protected_method_no_body is
end entity;
architecture rtl of k5_protected_method_no_body is
  type counter is protected
    procedure add(value : integer);
  end protected counter;
  type counter is protected body
    procedure add(value : boolean) is
    begin
      null;
    end procedure;
  end protected body counter;
begin
end architecture;
