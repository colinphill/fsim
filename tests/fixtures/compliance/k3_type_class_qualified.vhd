-- fsim: top=k3_type_class_qualified(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.5, 16.12: a qualified expression whose type mark is
-- STD.REFLECTION's TYPE_CLASS (a type the compiler serves, with no
-- declaration of its own) states that its operand is of that type; its
-- value is the operand's (CLASS_PHYSICAL, position 3, 5.2.2.1).
use std.reflection.all;
entity k3_type_class_qualified is
end entity;

architecture a of k3_type_class_qualified is
begin
  process
    variable tc : type_class := class_physical;
    variable copy : type_class := class_enumeration;
  begin
    copy := type_class'(tc);
    assert copy = class_physical
      report "type_class'(tc) assigned" severity failure;
    assert type_class'(tc) = class_physical
      report "type_class'(tc) compared" severity failure;
    assert type_class'pos(type_class'(tc)) = 3
      report "type_class'pos(type_class'(tc))" severity failure;
    assert type_class'(class_array) = class_array
      report "type_class'(class_array)" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
