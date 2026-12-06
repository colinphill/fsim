-- SPDX-License-Identifier: Apache-2.0
--
-- A package procedure driving its signal formal of mode out (IEEE 1076-2008
-- 4.2.2.3, 10.5.2.1): the driver is the calling process's on the actual of
-- each call (REPLAN R3 slice B). x and y have one shape; the constant
-- actuals still key the programs apart (two programs until REPLAN R4).
-- Reports verified on nvc 1.23.1.
package op is
  procedure drive(signal s : out bit_vector; constant v : in bit_vector);
end package;
package body op is
  procedure drive(signal s : out bit_vector; constant v : in bit_vector) is
  begin
    s <= v;
  end procedure;
end package body;
use work.op.all;
entity tb is end entity;
architecture a of tb is
  signal x : bit_vector(3 downto 0);
  signal y : bit_vector(3 downto 0);
begin
  process
  begin
    drive(x, "1010");
    drive(y, "0110");
    wait for 1 ns;
    report "ctx x=" & integer'image(bit'pos(x(3)) * 8 + bit'pos(x(2)) * 4 + bit'pos(x(1)) * 2 + bit'pos(x(0)));
    report "ctx y=" & integer'image(bit'pos(y(3)) * 8 + bit'pos(y(2)) * 4 + bit'pos(y(1)) * 2 + bit'pos(y(0)));
    wait;
  end process;
end architecture;
