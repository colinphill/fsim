-- fsim: top=be_r5_vhdl_component_string_generic_default(a) top=be_r5_vhdl_null_element_slice(a) top=vhdl_operator_overloads(sim)
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 3 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be_r5_vhdl_component_string_generic_default ====
-- IEEE 1076-2008 6.5.6.2, 9.4.3, IEEE 1076.4-2000: a STRING generic left at
-- the component declaration's default ("*") gives the instance its index
-- range, and the VITAL HeaderMsg `InstancePath & "/DFFE"` stays a globally
-- static string (as the Altera cyclone_dffe component instances use it;
-- gate BE R5, b27 corpus regression F-BE-R5-STRING-SHAPE-ID).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
entity be_r5_string_generic_cell is
  generic (TimingChecksOn : boolean := true; InstancePath : string := "*";
           tsetup : VitalDelayType := 1 ns);
  port (d, clk : in std_ulogic; q : out std_ulogic := '0');
end entity;
architecture vital of be_r5_string_generic_cell is
begin
  process (d, clk)
    variable tviol : X01 := '0';
    variable tinfo : VitalTimingDataType;
  begin
    if TimingChecksOn then
      VitalSetupHoldCheck(
        Violation => tviol, TimingData => tinfo,
        TestSignal => d, TestSignalName => "D",
        RefSignal => clk, RefSignalName => "CLK",
        SetupHigh => tsetup, SetupLow => tsetup,
        HoldHigh => 0 ns, HoldLow => 0 ns,
        CheckEnabled => true, RefTransition => '/',
        HeaderMsg => InstancePath & "/DFFE",
        XOn => true, MsgOn => true, MsgSeverity => WARNING);
    end if;
    if rising_edge(clk) then
      q <= d;
    end if;
  end process;
end architecture;
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
entity be_r5_vhdl_component_string_generic_default is end entity;
architecture a of be_r5_vhdl_component_string_generic_default is
  component be_r5_string_generic_cell
    generic (TimingChecksOn : boolean := true; InstancePath : string := "*";
             tsetup : VitalDelayType := 1 ns);
    port (d, clk : in std_ulogic; q : out std_ulogic := '0');
  end component;
  signal d, clk, q1, q2 : std_ulogic := '0';
begin
  u1 : be_r5_string_generic_cell port map (d => d, clk => clk, q => q1);
  u2 : be_r5_string_generic_cell
    generic map (InstancePath => "top/u2")
    port map (d => d, clk => clk, q => q2);
  process
  begin
    d <= '1';
    wait for 5 ns;
    clk <= '1';
    wait for 5 ns;
    assert q1 = '1' and q2 = '1' report "q" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_null_element_slice ====
-- IEEE 1076-2008 5.3.2.2, 8.5: a slice of a null array element (the element
-- subtype `std_logic_vector(DW - 1 downto 0)` with DW = 0, as Xilinx simprim
-- X_RAMB16BWE has under its default DATA_WIDTH generics) is an error only
-- when it is evaluated; a branch never taken (`INIT_FILE /= "NONE"`)
-- elaborates and runs (gate BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1
-- print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_slice is
  generic (INIT_FILE : string := "NONE"; DW : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_slice is
  constant ww : integer := DW;
  type tmp_t is array (3 downto 0) of std_logic_vector(ww - 1 downto 0);
  type arr_t is array (3 downto 0) of std_logic_vector(0 downto 0);
  function init(n : integer; w : integer; t : tmp_t) return arr_t is
    variable m : arr_t := (others => (others => '0'));
  begin
    if INIT_FILE = "NONE" then
      m := (others => (others => '1'));
    else
      for i in 0 to n - 1 loop
        m(i)(w - 1 downto 0) := t(i)(w - 1 downto 0);
      end loop;
    end if;
    return m;
  end function;
begin
  process
    variable t : tmp_t;
    variable m : arr_t;
  begin
    m := init(4, 1, t);
    assert m = (arr_t'range => "1") report "init" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_operator_overloads ====
-- IEEE 1076-2008 9.2.4-9.2.8: predefined adding, multiplying, remainder and
-- exponentiation operators on numeric operands, and visible overloads of
-- those operators for other types (these must not be rejected at analysis).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package operator_overloads_pkg is
  type color is (red, green, blue);
  type pair is record
    a, b : integer;
  end record;
  function "+" (l, r : color) return color;
  function "+" (l, r : pair) return pair;
  function "-" (r : pair) return pair;
end package;

package body operator_overloads_pkg is
  function "+" (l, r : color) return color is
  begin
    if l = r then
      return l;
    elsif l = red or r = red then
      return blue;
    else
      return red;
    end if;
  end function;

  function "+" (l, r : pair) return pair is
  begin
    return (l.a + r.a, l.b + r.b);
  end function;

  function "-" (r : pair) return pair is
  begin
    return (-r.a, -r.b);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.operator_overloads_pkg.all;

entity vhdl_operator_overloads is
end entity;

architecture sim of vhdl_operator_overloads is
  type small is range 0 to 100;
  type ratio is range -1.0 to 1.0;
  -- 9.3.6, 9.5: 2.5 * 2 is universal_real, not a convertible operand.
  constant scaled : real := real(2.5 * 2);

  function "-" (l, r : character) return integer is
  begin
    return character'pos(l) - character'pos(r);
  end function;
begin
  process
    variable c : color := green;
    variable p : pair := (1, 2);
    variable k : integer;
    variable s : small := 17;
    variable q : ratio := 0.5;
    variable t : time := 10 ns;
    variable u : unsigned(7 downto 0) := to_unsigned(5, 8);
    variable failures : natural := 0;
  begin
    c := c + blue;
    if c /= red then failures := failures + 1; end if;
    p := p + p;
    if p.a /= 2 or p.b /= 4 then failures := failures + 1; end if;
    p := -p;
    if p.a /= -2 then failures := failures + 1; end if;
    k := 'c' - 'a';
    if k /= 2 then failures := failures + 1; end if;
    s := s mod 5 + s rem 3;
    if s /= 4 then failures := failures + 1; end if;
    q := q * q;
    if q /= 0.25 then failures := failures + 1; end if;
    if scaled /= 5.0 then failures := failures + 1; end if;
    t := t * 3 + 2.0 * t / 4;
    if t /= 35 ns then failures := failures + 1; end if;
    k := t / 5 ns;
    if k /= 7 then failures := failures + 1; end if;
    t := abs (-t);
    if t /= 35 ns then failures := failures + 1; end if;
    k := 2 ** 10 + (-7) mod 3;
    if k /= 1026 then failures := failures + 1; end if;
    if 2.0 ** 3 /= 8.0 then failures := failures + 1; end if;
    u := u + 1;
    if to_integer(u) /= 6 then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;
