-- SPDX-License-Identifier: Apache-2.0
--
-- REPLAN R3 step 4d-2: delayed, transport, rejection and waveform
-- assignments, and dynamic-index element assignments, to a shared program's
-- signal formals (IEEE 1076-2008 10.5.2.1, 10.5.2.2): each edits the
-- projected output waveform of the invoking process's driver of the actual
-- (a procedure executes in the calling process), so a later zero-delay
-- assignment of the process to the same actual edits that waveform too.
-- Reports verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package ctx_pk is
  procedure pulse(signal t : inout std_logic; constant d : time);
  procedure train(signal t : out std_logic);
  procedure glitch(signal t : out bit);
  procedure setb(signal v : inout std_logic_vector; constant i : natural; constant b : std_logic);
  procedure nested(signal t : inout std_logic; constant d : time);
end package;
package body ctx_pk is
  procedure pulse(signal t : inout std_logic; constant d : time) is
  begin
    t <= '1';
    wait for 0 ns;
    t <= transport '0' after d;
  end procedure;
  procedure train(signal t : out std_logic) is
  begin
    t <= '1', '0' after 1 ns, '1' after 2 ns, '0' after 3 ns;
  end procedure;
  procedure glitch(signal t : out bit) is
  begin
    t <= reject 2 ns inertial '1' after 3 ns;
  end procedure;
  procedure setb(signal v : inout std_logic_vector; constant i : natural; constant b : std_logic) is
  begin
    v(i) <= b after 1 ns;
  end procedure;
  procedure nested(signal t : inout std_logic; constant d : time) is
  begin
    pulse(t, d);
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.ctx_pk.all;
entity tb is end entity;
architecture a of tb is
  signal a, b, c, r : std_logic := '0';
  signal g : bit := '0';
  signal va, vb : std_logic_vector(7 downto 0) := (others => '0');
  signal ea, eb, ec, eg, er : natural := 0;
begin
  pa : process begin
    for k in 1 to 5 loop
      pulse(a, 3 ns);
      wait for 10 ns;
    end loop;
    for k in 0 to 7 loop
      setb(va, k, '1');
      wait for 2 ns;
    end loop;
    train(c);
    wait for 1500 ps;
    -- A zero-delay assignment of the process edits the waveform the
    -- program's assignment left: the transactions after now are deleted.
    c <= 'L';
    nested(r, 4 ns);
    wait;
  end process;
  pb : process begin
    wait for 5 ns;
    for k in 1 to 5 loop
      nested(b, 2 ns);
      wait for 10 ns;
    end loop;
    glitch(g);
    wait for 1 ns;
    glitch(g);
    wait for 10 ns;
    for k in 7 downto 2 loop
      setb(vb, k, '1');
    end loop;
    wait for 3 ns;
    setb(vb, 3, '0');
    nested(r, 1 ns);
    wait;
  end process;
  ca : process (a) begin if a'event then ea <= ea + 1; end if; end process;
  cb : process (b) begin if b'event then eb <= eb + 1; end if; end process;
  cc : process (c) begin if c'event then ec <= ec + 1; end if; end process;
  cg : process (g) begin if g'event then eg <= eg + 1; end if; end process;
  cr : process (r) begin if r'event then er <= er + 1; end if; end process;
  fin : process begin
    wait for 200 ns;
    report "ctx ea=" & integer'image(ea);
    report "ctx eb=" & integer'image(eb);
    report "ctx ec=" & integer'image(ec);
    report "ctx c=" & integer'image(std_logic'pos(c));
    report "ctx eg=" & integer'image(eg);
    report "ctx g=" & integer'image(bit'pos(g));
    report "ctx er=" & integer'image(er);
    report "ctx r=" & integer'image(std_logic'pos(r));
    report "ctx va=" & to_string(va);
    report "ctx vb=" & to_string(vb);
    wait;
  end process;
end architecture;
