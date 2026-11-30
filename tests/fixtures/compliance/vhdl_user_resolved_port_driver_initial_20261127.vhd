-- fsim: top=vhdl_user_resolved_port_driver_initial_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.7.2, 6.5.2, 14.7.3.2, 14.7.5.2: a driver starts at the
-- default value of its own signal, so a driver inside an instance whose out
-- or inout formal is associated with a user-resolved actual starts at the
-- formal's default; the actual starts at its resolution function applied to
-- its sources' driving values. A resolved formal is a source of its actual
-- whose driving value reaches the actual in the same simulation cycle.
-- s_res: resolved formal (q : out rint := 0); s_read: an out formal its
-- entity reads; s_out / s_inout: unresolved out and inout formals with
-- default 0 sharing the actual; s_nest: an out formal (default 7) whose only
-- source is a nested instance's out formal (default 0). Each actual starts
-- at 0, takes 3 in the first delta and 4 at 1 ns (Vivado xsim 2025.2.1
-- agrees; fsim used to start them at INTEGER'LEFT, and the v4 engine lost
-- the 1 ns value of s_res).
package vhdl_user_resolved_port_driver_initial_pkg is
  type int_vector is array (natural range <>) of integer;
  function sum (v : int_vector) return integer;
  subtype rint is sum integer;
end package;

package body vhdl_user_resolved_port_driver_initial_pkg is
  function sum (v : int_vector) return integer is
    variable s : integer := 0;
  begin
    for i in v'range loop
      s := s + v(i);
    end loop;
    return s;
  end function;
end package body;

use work.vhdl_user_resolved_port_driver_initial_pkg.all;
entity vhdl_urpdi_res is
  port (q : out rint := 0);
end entity;
architecture a of vhdl_urpdi_res is
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
end architecture;

entity vhdl_urpdi_read is
  port (q : out integer := 0);
end entity;
architecture a of vhdl_urpdi_read is
  signal seen : integer := -1;
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
  seen <= q;
end architecture;

entity vhdl_urpdi_out is
  port (q : out integer := 0);
end entity;
architecture a of vhdl_urpdi_out is
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
end architecture;

entity vhdl_urpdi_inout is
  port (q : inout integer := 0);
end entity;
architecture a of vhdl_urpdi_inout is
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
end architecture;

entity vhdl_urpdi_mid is
  port (p : out integer := 7);
end entity;
architecture a of vhdl_urpdi_mid is
begin
  inner : entity work.vhdl_urpdi_out port map (q => p);
end architecture;

use work.vhdl_user_resolved_port_driver_initial_pkg.all;
entity vhdl_user_resolved_port_driver_initial_20261127 is
end entity;

architecture sim of vhdl_user_resolved_port_driver_initial_20261127 is
  signal s_res, s_read, s_out, s_inout, s_nest : rint;
  signal done : boolean_vector(0 to 4) := (others => false);
begin
  u_res : entity work.vhdl_urpdi_res port map (q => s_res);
  u_read : entity work.vhdl_urpdi_read port map (q => s_read);
  u_out : entity work.vhdl_urpdi_out port map (q => s_out);
  u_inout : entity work.vhdl_urpdi_inout port map (q => s_inout);
  u_nest : entity work.vhdl_urpdi_mid port map (p => s_nest);

  checks : for k in 0 to 4 generate
    process
      impure function value return integer is
      begin
        case k is
          when 0 => return s_res;
          when 1 => return s_read;
          when 2 => return s_out;
          when 3 => return s_inout;
          when others => return s_nest;
        end case;
      end function;
    begin
      assert value = 0
        report "FAIL: actual " & integer'image(k) & " starts at "
          & integer'image(value) severity failure;
      wait on s_res, s_read, s_out, s_inout, s_nest until value /= 0;
      assert now = 0 ns and value = 3
        report "FAIL: actual " & integer'image(k) & " first value "
          & integer'image(value) & " at " & time'image(now) severity failure;
      wait on s_res, s_read, s_out, s_inout, s_nest until value /= 3;
      assert now = 1 ns and value = 4
        report "FAIL: actual " & integer'image(k) & " second value "
          & integer'image(value) & " at " & time'image(now) severity failure;
      done(k) <= true;
      wait;
    end process;
  end generate;

  process
  begin
    wait until done = (done'range => true) for 2 ns;
    assert done = (done'range => true) report "FAIL: not every actual changed"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
