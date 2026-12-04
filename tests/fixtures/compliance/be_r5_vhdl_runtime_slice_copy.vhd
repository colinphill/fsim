-- fsim: top=be_r5_vhdl_runtime_slice_copy(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5, 10.5.2.2, 10.6.2.1: slices whose lengths are known
-- only at run time are assigned element by element, matched by position: an
-- element of an array of vectors at a run-time index (`m(i)(w - 1 downto
-- 0) := t(i)(w - 1 downto 0)`, Xilinx simprim X_RAMB16BWE), a signal slice
-- (`mem(h downto l) <= di(d_w - 1 downto 0)`, X_FIFO16), and an unconstrained
-- formal whose actual is an ascending or descending run-time slice (gate BE
-- R5, F-BE-R5-SLICE-COPY and F-BE-R5-DYNSLICE-SHAPED).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_runtime_slice_copy is end entity;
architecture a of be_r5_vhdl_runtime_slice_copy is
  type wide_t is array (3 downto 0) of std_logic_vector(7 downto 0);
  type narrow_t is array (3 downto 0) of std_logic_vector(3 downto 0);
  function narrow(n : integer; w : integer; t : wide_t) return narrow_t is
    variable m : narrow_t := (others => (others => '0'));
  begin
    for i in 0 to n - 1 loop
      m(i)(w - 1 downto 0) := t(i)(w - 1 downto 0);
    end loop;
    return m;
  end function;
  procedure write_ram(di : in std_logic_vector;
                      m : inout std_logic_vector) is
  begin
    m(di'length - 1 downto 0) := di;
  end procedure;
  signal mem : std_logic_vector(31 downto 0) := (others => 'X');
  signal di : std_logic_vector(15 downto 0) := x"C3A5";
  signal d_w : integer := 8;
begin
  process
    variable t : wide_t := (x"A5", x"3C", x"0F", x"96");
    variable m : narrow_t;
    variable ram : wide_t := (others => (others => '0'));
    variable dia : std_logic_vector(15 downto 0) := x"12A5";
    variable asc : std_logic_vector(0 to 15) := x"12A5";
    variable n : integer := 4;
    variable w : integer := 4;
    variable i : integer := 2;
    variable wr : integer := 0;
  begin
    m := narrow(n, w, t);
    assert m(3) = "0101" and m(2) = "1100" and m(1) = "1111" and m(0) = "0110"
      report "element prefix copy" severity failure;
    w := 8;
    write_ram(dia(w - 1 downto 0), ram(i));
    assert ram(2) = "10100101" report "descending formal copy" severity failure;
    i := 1;
    write_ram(asc(0 to w - 1), ram(i));
    assert ram(1) = "00010010" report "ascending formal copy" severity failure;
    w := 4;
    i := 3;
    write_ram(dia(w - 1 downto 0), ram(i));
    assert ram(3) = "00000101" report "partial formal copy" severity failure;
    wait for 1 ns;
    for k in 0 to 2 loop
      mem(((wr * d_w) + (d_w - 1)) downto (wr * d_w)) <= di((d_w - 1) downto 0);
      wr := wr + 1;
      wait for 1 ns;
    end loop;
    assert mem = "XXXXXXXX101001011010010110100101"
      report "signal slice copy" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
