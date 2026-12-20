-- SPDX-License-Identifier: Apache-2.0
-- Disconnection specifications are objects of class disconnectSpec (IEEE
-- 1076-2019 7.4, 19.9, Figures 32 and 33): vhpiSpecs of a region lists them,
-- vhpiType is the type the specification names, vhpiTimeExpr its delay,
-- vhpiSignals the signals it names and vhpiAll / vhpiOthers the `all` or
-- `others` it is written with.
entity top is
end entity;

architecture t of top is
  -- A guarded signal is of a resolved subtype (IEEE 1076-2008 6.4.2.3).
  type integers is array (natural range <>) of integer;
  function wired_or (values : bit_vector) return bit is
  begin
    return or values;
  end function;
  function total (values : integers) return integer is
    variable result : integer := 0;
  begin
    for i in values'range loop
      result := result + values(i);
    end loop;
    return result;
  end function;
  subtype shared_bit is wired_or bit;
  subtype shared_integer is total integer;
  signal b1, b2 : shared_bit bus;
  signal n : shared_integer bus;
  disconnect b1, b2 : shared_bit after 5 ns;
  disconnect others : shared_integer after 7 ns;
begin
end architecture;
