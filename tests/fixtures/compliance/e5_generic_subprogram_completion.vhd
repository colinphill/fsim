-- fsim: top=e5_generic_subprogram_completion(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.1, 4.8, 4.10, 12.3: each uninstantiated subprogram
-- declaration is completed by the generic subprogram body of its
-- declarative part (or of its package body) whose generic list and
-- specification conform, as analysis links them: a package's template and
-- its package body's, a package body's own declaration and body, two
-- overloaded templates of an architecture declared ahead of their bodies,
-- and a template of a package declared in the architecture.
-- Vivado xsim 2025.2.1 analyzes it without error (xvhdl); xelab does not
-- elaborate generic subprograms (XSIM 43-4187), so the printed values are
-- derived from the LRM: count + inner.one = 4.
package e5_generic_subprogram_completion_pkg is
  function pick generic (type tt) parameter (x : tt) return tt;
  function count return integer;
end package;

package body e5_generic_subprogram_completion_pkg is
  procedure put generic (type tt) parameter (x : tt; variable y : out tt);
  procedure put generic (type tt) parameter (x : tt; variable y : out tt) is
  begin
    y := x;
  end procedure;
  function pick generic (type tt) parameter (x : tt) return tt is
  begin
    return x;
  end function;
  function count return integer is
  begin
    return 3;
  end function;
end package body;

use work.e5_generic_subprogram_completion_pkg.all;

entity e5_generic_subprogram_completion is
end entity;

architecture test of e5_generic_subprogram_completion is
  function pick generic (type tt) parameter (x : tt) return tt;
  function pick generic (type tt) parameter (x, y : tt) return tt;
  function pick generic (type tt) parameter (x, y : tt) return tt is
  begin
    return y;
  end function;
  function pick generic (type tt) parameter (x : tt) return tt is
  begin
    return x;
  end function;
  package inner is
    function twice generic (type tt) parameter (x : tt) return tt;
    function one return integer;
  end package;
  package body inner is
    function twice generic (type tt) parameter (x : tt) return tt is
    begin
      return x;
    end function;
    function one return integer is
    begin
      return 1;
    end function;
  end package body;
begin
  process
  begin
    report "count + inner.one = " & integer'image(count + inner.one);
    assert count + inner.one = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
