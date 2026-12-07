-- fsim: top=bf_uvvm_alias_signal_attributes(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2: an object alias denotes the named object, with or
-- without a subtype indication, so an alias of a signal or of a signal's
-- element is a signal and takes the signal attributes (16.2.4) of the
-- aliased name. The UVVM shape is a process alias of a package signal
-- element (`alias sbi_vvc_transaction_info_trigger : std_logic is
-- global_sbi_vvc_transaction_trigger(C_SBI_VVC)`, then
-- `sbi_vvc_transaction_info_trigger'event`, uvvm_demo_th). Found
-- F-BF-ALIAS-SUBTYPE-SIGNAL-ATTR (typing: an alias with a subtype, or of a
-- simple name, was no signal) and F-BF-ALIAS-ELEMENT-SIGNAL-ATTR (lowering:
-- an attribute of an element alias). nvc 1.23.1 PASS; Vivado xsim 2025.2.1
-- PASS.
library ieee;
use ieee.std_logic_1164.all;
package bf_uvvm_alias_attr_pkg is
  type t_trig_array is array (natural range <>) of std_logic;
  signal global_trig : t_trig_array(0 to 3) := (others => '0');
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_alias_attr_pkg.all;
entity bf_uvvm_alias_signal_attributes is
end entity;

architecture t of bf_uvvm_alias_signal_attributes is
  signal s : bit := '0';
  signal v : bit_vector(3 downto 0) := "0000";
  alias s_sub : bit is s;
  alias v_sub : bit_vector(3 downto 0) is v;
  alias v2 is v(2);
begin
  checker : process
    alias s_plain is s;
    alias v2_sub : bit is v(2);
    alias trig : std_logic is global_trig(2);
    variable n : natural := 0;
  begin
    wait on s;
    assert s_sub'event and s_plain'event report "FAIL whole-signal alias 'EVENT" severity failure;
    assert not v_sub'event report "FAIL vector alias 'EVENT" severity failure;
    assert s_sub'last_value = '0' report "FAIL alias 'LAST_VALUE" severity failure;
    wait on v;
    assert v2'event and v2_sub'event and v_sub'event report "FAIL element alias 'EVENT" severity failure;
    assert v2'last_value = '0' and v2_sub'active report "FAIL element alias attributes" severity failure;
    for k in 1 to 3 loop
      wait until trig = '1' or global_trig(1) = '1';
      if trig'event then
        n := n + 1;
      end if;
    end loop;
    assert n = 2 report "FAIL package element alias 'EVENT: " & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
  driver : process
  begin
    wait for 1 ns; s <= '1';
    wait for 1 ns; v(2) <= '1';
    wait for 1 ns; global_trig(2) <= '1';
    wait for 1 ns; global_trig(2) <= '0';
    wait for 1 ns; global_trig(1) <= '1';
    wait for 1 ns; global_trig(2) <= '1';
    wait;
  end process;
end architecture;
