-- fsim: top=bf_uvvm_runtime_bounds_variable_initializer(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.4.2.4, 14.4.2.5: a variable of a fully
-- constrained array subtype whose bounds are evaluated when its declaration
-- is elaborated (here from a record element of a constant formal whose
-- actual is a variable) has those bounds; its initial value is assigned to
-- it element by element (10.6.2.1), and its elements are indexed by its own
-- index range. The UVVM uart_bfm_pkg shape: `variable v_data_value :
-- std_logic_vector(config.num_data_bits - 1 downto 0) := ...` read as
-- `tx <= v_data_value(j)` in `for j in v'low to v'high`.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 rejects it at static elaboration
-- (VRFC 10-666: it sizes v from one call's actual although CONFIG's actual
-- is a variable).
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_runtime_bounds_variable_initializer is
end entity;

architecture t of bf_uvvm_runtime_bounds_variable_initializer is
  type t_cfg is record
    num_data_bits : natural range 1 to 8;
    first : natural;
  end record;
  signal tx : std_logic := '0';
  signal seen : std_logic_vector(0 to 7) := (others => '0');

  procedure transmit(constant data : in std_logic_vector; signal tx : inout std_logic;
                     signal seen : inout std_logic_vector; constant config : in t_cfg) is
    variable v : std_logic_vector(config.num_data_bits - 1 downto 0) := data;
    variable w : std_logic_vector(config.first to config.first + config.num_data_bits - 1) := data;
  begin
    assert v'left = config.num_data_bits - 1 and v'right = 0 report "FAIL v range" severity failure;
    assert w'left = config.first and w'length = config.num_data_bits report "FAIL w range" severity failure;
    for j in v'low to v'high loop
      tx <= v(j);
      wait for 1 ns;
      seen(j) <= tx;
    end loop;
    assert w(config.first) = data(data'left) report "FAIL w left element" severity failure;
    w(config.first + 1) := not w(config.first + 1);
    assert w(config.first + 1) /= data(data'left + 1) report "FAIL w write" severity failure;
  end procedure;
begin
  process
    variable cfg : t_cfg := (5, 3);
  begin
    transmit("10110", tx, seen, cfg);
    wait for 1 ns;
    assert seen(0 to 4) = "01101" report "FAIL bits 5" severity failure;
    cfg := (8, 0);
    transmit(x"c5", tx, seen, cfg);
    wait for 1 ns;
    assert seen = "10100011" report "FAIL bits 8" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
