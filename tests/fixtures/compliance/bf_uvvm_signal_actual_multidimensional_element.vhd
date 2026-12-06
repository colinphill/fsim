-- fsim: top=bf_uvvm_signal_actual_multidimensional_element(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.3, 6.5.7.1, 8.4, 6.6.2: the actual of a signal-class
-- formal is a static signal name, so an element of a two-dimensional signal
-- with static indices qualifies, written directly or through an alias of
-- that element; the procedure drives and reads only that element. The UVVM
-- VVC shape: `alias vvc_transaction_info_trigger : std_logic is
-- global_uart_vvc_transaction_trigger(GC_CHANNEL, GC_INSTANCE_IDX)` passed
-- to set_global_vvc_transaction_info's signal formal.
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_md_signal_pkg is
  type t_channel is (RX, TX);
  type t_trigger_array is array (t_channel range <>, natural range <>) of std_logic;
  signal triggers : t_trigger_array(RX to TX, 0 to 2) := (others => (others => 'L'));
  procedure pulse(signal trigger : inout std_logic; variable before : out std_logic);
end package;

package body bf_uvvm_md_signal_pkg is
  procedure pulse(signal trigger : inout std_logic; variable before : out std_logic) is
  begin
    before := trigger;
    trigger <= '1';
    wait for 0 ns;
    trigger <= 'Z';
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_md_signal_pkg.all;
entity bf_uvvm_md_signal_vvc is
  generic (GC_CHANNEL : t_channel; GC_INSTANCE_IDX : natural);
end entity;

architecture t of bf_uvvm_md_signal_vvc is
  alias trigger : std_logic is triggers(GC_CHANNEL, GC_INSTANCE_IDX);
begin
  process
    variable before : std_logic;
  begin
    wait for GC_INSTANCE_IDX * 1 ns;
    pulse(trigger, before);
    assert before = 'L' report "FAIL vvc read before" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_md_signal_pkg.all;
entity bf_uvvm_signal_actual_multidimensional_element is
end entity;

architecture t of bf_uvvm_signal_actual_multidimensional_element is
  type t_bit_matrix is array (natural range <>, natural range <>) of bit;
  signal m : t_bit_matrix(0 to 1, 0 to 2) := (others => (others => '0'));
  procedure set(signal x : inout bit) is
  begin
    x <= not x;
  end procedure;
begin
  u0 : entity work.bf_uvvm_md_signal_vvc generic map (GC_CHANNEL => TX, GC_INSTANCE_IDX => 2);
  u1 : entity work.bf_uvvm_md_signal_vvc generic map (GC_CHANNEL => RX, GC_INSTANCE_IDX => 1);
  process
    variable rose : boolean := false;
  begin
    set(m(1, 2));
    wait for 0 ns;
    assert m(1, 2) = '1' and m(0, 2) = '0' and m(1, 1) = '0' report "FAIL direct element" severity failure;
    wait until triggers(RX, 1) = '1' for 5 ns;
    assert triggers(RX, 1) = '1' and triggers(TX, 2) = 'L' report "FAIL u1 pulse" severity failure;
    wait until triggers(TX, 2) = '1' for 5 ns;
    assert triggers(TX, 2) = '1' and triggers(RX, 1) = 'Z' report "FAIL u0 pulse" severity failure;
    wait for 1 ns;
    assert triggers(TX, 2) = 'Z' and triggers(RX, 0) = 'L' and triggers(TX, 1) = 'L'
      report "FAIL untouched triggers" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
