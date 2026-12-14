-- fsim: top=bf_uvvm_record_resolved_homograph(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.6, 16.7: a record subtype resolved by a user function
-- named `resolved` resolves with that function, although
-- IEEE.STD_LOGIC_1164.RESOLVED (STD_ULOGIC_VECTOR -> STD_ULOGIC) is visible
-- under the same designator: only a function of the record type can resolve
-- it. A driver that has not been assigned yet contributes the signal's
-- initial value (14.7.3.2). UVVM td_target_support_pkg: `subtype
-- t_vvc_target_record is resolved t_vvc_target_record_unresolved;` resolved
-- bit by bit by the STD_LOGIC table gave vvc_instance_idx X..X1
-- (F-BF-UVVM-DEMO-INTEGER-X).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1 does not run it (XSIM
-- 43-3239: no resolution function returning a composite).
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_record_resolved_homograph_pkg is
  type t_channel is (NA, RX, TX);
  type t_target_unresolved is record
    trigger  : std_logic;
    name     : string(1 to 4);
    idx      : integer;
    channel  : t_channel;
  end record;
  constant C_DEFAULT : t_target_unresolved :=
    (trigger => 'L', name => "????", idx => -1, channel => NA);
  type t_target_drivers is array (natural range <>) of t_target_unresolved;
  function resolved(drivers : t_target_drivers) return t_target_unresolved;
  subtype t_target is resolved t_target_unresolved;
  procedure select_target(signal target : inout t_target; idx : integer);
end package;

package body bf_uvvm_record_resolved_homograph_pkg is
  -- The driver whose index is set wins; none: the first driver's value.
  function resolved(drivers : t_target_drivers) return t_target_unresolved is
    variable result : t_target_unresolved := drivers(drivers'low);
  begin
    for i in drivers'range loop
      if drivers(i).idx /= -1 then
        result := drivers(i);
      end if;
    end loop;
    return result;
  end function;

  procedure select_target(signal target : inout t_target; idx : integer) is
  begin
    target.idx <= idx;
    target.channel <= RX;
    wait for 0 ns;
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_record_resolved_homograph_pkg.all;

entity bf_uvvm_record_resolved_homograph is
end entity;

architecture test of bf_uvvm_record_resolved_homograph is
  signal target : t_target := C_DEFAULT;
  -- STD_LOGIC keeps the native RESOLVED table.
  signal wire : std_logic := 'Z';
begin
  -- A second driver that assigns only later: until then it contributes the
  -- initial value.
  later : process
  begin
    wait for 100 ns;
    select_target(target, 2);
    wait;
  end process;

  wire_low : process
  begin
    wire <= 'L';
    wait;
  end process;

  main : process
  begin
    wire <= '1';
    select_target(target, 1);
    assert target.idx = 1
      report "FAIL record resolution: idx " & integer'image(target.idx)
      severity failure;
    assert target.channel = RX report "FAIL record resolution: channel"
      severity failure;
    assert target.trigger = 'L' report "FAIL record resolution: trigger"
      severity failure;
    assert wire = '1' report "FAIL std_logic resolution" severity failure;
    wait for 200 ns;
    -- Both drivers set an index: the later one in driver order wins.
    assert target.idx = 1 or target.idx = 2
      report "FAIL record resolution after the second driver"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
