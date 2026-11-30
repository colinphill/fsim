-- fsim: top=vhdl_protected_body_local_package_20261128(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.6.3: a protected type body declarative item may be a
-- package declaration or a package body (4.7, 4.8); the package has its own
-- nested declarative region and its declarations are visible by selection
-- inside the body (12.3, 8.3). A method of the protected type reads the
-- package's constant and calls the package's function, so after two calls
-- of add(5) the counter holds 2 * (5 + 10) = 30 and scale returns 30 * 3.
-- Vivado xsim 2025.2.1 rejects a package in a protected type body; the
-- values are those the LRM rules above give.
entity vhdl_protected_body_local_package_20261128 is
end entity;

architecture sim of vhdl_protected_body_local_package_20261128 is
  type counter_t is protected
    procedure add(v : integer);
    impure function scaled return integer;
  end protected;
  type counter_t is protected body
    package lp is
      constant offset : integer := 10;
      function triple(v : integer) return integer;
    end package;
    package body lp is
      function triple(v : integer) return integer is
      begin
        return v * 3;
      end function;
    end package body;
    variable total : integer := 0;
    procedure add(v : integer) is
    begin
      total := total + v + lp.offset;
    end procedure;
    impure function scaled return integer is
    begin
      return lp.triple(total);
    end function;
  end protected body;
  shared variable counter : counter_t;
begin
  process
  begin
    counter.add(5);
    counter.add(5);
    assert counter.scaled = 90 report "FAIL: scaled" severity failure;
    report "scaled=" & integer'image(counter.scaled);
    report "PASS";
    wait;
  end process;
end architecture;
