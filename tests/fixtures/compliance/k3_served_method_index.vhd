-- fsim: top=k3_served_method_index(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.4, 4.2.2.1, 16.12: `rs.simple_name(1)` calls the
-- parameterless STD.REFLECTION method SIMPLE_NAME and indexes its STRING
-- result (the function call without actuals, then the indexed name), since
-- the method has no formal parameter the actual could associate with.
use std.reflection.all;
entity k3_served_method_index is
end entity;

architecture a of k3_served_method_index is
  type pair_t is record
    first  : integer;
    second : bit;
  end record;
begin
  process
    variable st : subtype_mirror;
    variable rs : record_subtype_mirror;
    variable c  : character;
  begin
    st := pair_t'reflect;
    rs := st.to_record;
    c := rs.simple_name(1);
    assert c = 'p' report "simple_name(1)" severity failure;
    assert rs.simple_name(6) = 't' report "simple_name(6)" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
