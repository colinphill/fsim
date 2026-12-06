-- fsim: top=bf_uvvm_record_signal_formal_elements(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A signal formal of a record type with unconstrained elements takes the
-- element constraints of its actual (IEEE 1076-2008 4.2.2.3, 6.5.6.3,
-- 5.3.3): assignments to the formal's elements drive those elements of the
-- actual. UVVM sbi_bfm_pkg: signal sbi_if : inout t_sbi_if, with
-- t_sbi_if(addr(..), wdata(..), rdata(..)) in the test bench.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_uvvm_record_signal_formal_elements_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
  end record;
  procedure wd(signal sif : inout t_if);
  procedure wd_via(signal wdata : inout std_logic_vector);
  procedure wv(signal sif : inout t_if);
end package;
package body bf_uvvm_record_signal_formal_elements_pkg is
  procedure wd(signal sif : inout t_if) is
  begin
    sif.wdata <= x"A5";
    sif.cs <= '1';
    sif.addr <= (sif.addr'range => '1');
    wait for 1 ns;
  end procedure;
  procedure wd_via(signal wdata : inout std_logic_vector) is
  begin
    wdata <= x"3C";
    wait for 1 ns;
  end procedure;
  procedure wv(signal sif : inout t_if) is
  begin
    wd_via(sif.wdata);
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_record_signal_formal_elements_pkg.all;
entity bf_uvvm_record_signal_formal_elements is
end entity;
architecture t of bf_uvvm_record_signal_formal_elements is
  signal sif : t_if(addr(3 downto 0), wdata(7 downto 0));
begin
  process
  begin
    wd(sif);
    assert sif.wdata = x"A5" report "FAIL wdata " & to_hstring(sif.wdata) severity failure;
    assert sif.cs = '1' report "FAIL cs" severity failure;
    assert sif.addr = "1111" report "FAIL addr " & to_hstring(sif.addr) severity failure;
    wv(sif);
    assert sif.wdata = x"3C" report "FAIL via " & to_hstring(sif.wdata) severity failure;
    assert sif.cs = '1' and sif.addr = "1111" report "FAIL kept" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
