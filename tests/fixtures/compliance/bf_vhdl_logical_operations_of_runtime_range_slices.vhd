-- fsim: top=bf_vhdl_logical_operations_of_runtime_range_slices(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Logical operations of slices by a formal's range have those slices' length
-- and elements (9.2.2, 8.5), compared with other such slices (9.2.3); an
-- integer-array constant initialized by an element concatenated with a
-- qualified aggregate has its value's index range (9.2.5).
entity bf_vhdl_logical_operations_of_runtime_range_slices is
end entity;

architecture sim of bf_vhdl_logical_operations_of_runtime_range_slices is
  type T is array (natural range <>) of integer;
  subtype EL is integer;
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant ku : T := EL'(55) & T'((1, 2, 3, 4, 5, 6, 7, 8));
  constant kl : T := 55 & T'((1, 2, 3, 4));
  constant cn : T(3 to 2) := (others => 55);
begin
  process
    variable w8 : bit_vector(1 to 8) := "01110010";
    variable w24 : bit_vector(2 to 4);
    variable v24 : T(2 to 4);
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(g : bit_vector; y : bit_vector; x : T) is
    begin
      check((b8(y'range) and g(y'range)) = "011", "and value");
      check((b8(y'range) and g(y'range)) = (b8(y'range) and g(y'range)), "and = and");
      check((b8(y'range) or g(y'range)) /= b8(y'range), "or /= slice");
      check((not b8(y'range)) = "100", "not value");
      check((b8(y'range) xor g(y'range)) = "100", "xor value");
      check(ku'length = 9 and ku'left = 0, "ku bounds");
      check(kl'length = 5 and kl'right = 4, "kl bounds");
      check(ku(x'range) /= cn, "int slice /= null");
      check(not (cn = ku(x'range)), "null = int slice");
      check(ku(x'range) = (2, 3, 4), "int slice value");
    end procedure;
  begin
    u(w8, w24, v24);
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;
