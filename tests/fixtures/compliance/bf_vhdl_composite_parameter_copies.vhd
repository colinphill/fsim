-- fsim: top=bf_vhdl_composite_parameter_copies(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1: array and record parameters of mode in and inout
-- of a variable class, as fsim passes them without a copy into the caller's
-- frame (closure audit item 1): an inout result reaches the actual on return
-- and repeated calls over a large array give the values of the calls. (A
-- design whose result depends on copy or reference, such as one variable
-- passed as both an inout and an in actual, is erroneous: not tested.)
entity bf_vhdl_composite_parameter_copies is
end entity;

architecture sim of bf_vhdl_composite_parameter_copies is
  type rec_t is record
    cnt  : integer;
    data : bit_vector(31 downto 0);
    name : string(1 to 8);
  end record;
  type arr_t is array (0 to 99) of rec_t;

  function total(a : arr_t) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := t + a(i).cnt;
    end loop;
    return t;
  end function;

  procedure bump(variable a : inout arr_t; i : in natural) is
  begin
    a(i).cnt := a(i).cnt + 1;
    a(i).name := "bumped  ";
  end procedure;

  procedure set_record(variable r : inout rec_t) is
  begin
    r.cnt := r.cnt * 2;
    r.data := x"DEADBEEF";
  end procedure;
begin
  process
    variable v : arr_t;
    variable r : rec_t;
    variable sum : integer := 0;
  begin
    for i in v'range loop
      v(i).cnt := i;
      v(i).data := (others => '0');
      v(i).name := "initial ";
    end loop;
    for k in 1 to 500 loop
      bump(v, k mod 100);
      sum := sum + total(v) mod 997;
    end loop;
    assert v(7).cnt = 12 report "bump count " & integer'image(v(7).cnt) severity failure;
    assert v(7).name = "bumped  " report "bump name" severity failure;
    assert total(v) = 4950 + 500 report "total " & integer'image(total(v)) severity failure;
    bump(v, 0);
    assert v(0).cnt = 6 report "inout result " & integer'image(v(0).cnt) severity failure;
    r.cnt := 21;
    r.data := (others => '0');
    r.name := "record  ";
    set_record(r);
    assert r.cnt = 42 and r.data = x"DEADBEEF" and r.name = "record  " report "record inout" severity failure;
    assert sum = 141648 report "sum " & integer'image(sum) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
