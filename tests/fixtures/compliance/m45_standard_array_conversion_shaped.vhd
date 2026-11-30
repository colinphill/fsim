-- fsim: top=m45_standard_array_conversion_shaped(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: a type conversion between closely related array
-- types; to an unconstrained target the result has the operand's bounds.
-- Here the targets are the STD.STANDARD types BIT_VECTOR and STRING (16.3)
-- and the operands are objects whose length is known only when the
-- subprogram runs; the STRING result has the operand's bounds; and a slice
-- of a STRING formal converts to another array of CHARACTER. F-K-V180: fsim read `bit_vector(u)` as a call naming no
-- visible function (FSIM-ELAB-VHNAME-001) because analysis stores a
-- STANDARD type mark as its STANDARD row, not as a declaration. The lengths
-- come from a signal, so no tool folds them. Confirmed on Vivado xsim
-- 2025.2.1.
entity m45_standard_array_conversion_shaped is
end entity;
architecture a of m45_standard_array_conversion_shaped is
  type bits is array (natural range <>) of bit;
  type chars is array (positive range <>) of character;
  signal four : integer := 0;
  function to_bv(x : integer) return bit_vector is
    variable u : bits(0 to x - 1) := (others => '0');
  begin
    u(0) := '1';
    u(x - 1) := '1';
    return bit_vector(u);
  end function;
  procedure to_text(x : integer; r : out string) is
    variable c : chars(1 to x) := (others => 'a');
  begin
    c(x) := 'z';
    r := string(c);
  end procedure;
  function text_of(x : integer) return string is
    variable c : chars(x to x + 3) := (others => 'q');
  begin
    c(x + 3) := 'z';
    return string(c);
  end function;
  function last_of(x : integer; t : string) return character is
    variable c : chars(1 to x);
  begin
    c := chars(t(2 to x + 1));
    return c(x);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
    variable s : string(1 to 4);
    variable ok : boolean := true;
  begin
    wait for 2 ns;
    v := to_bv(four);
    if v /= "1001" then
      report "bit_vector conversion " & to_string(v) severity error;
      ok := false;
    end if;
    to_text(four, s);
    if s /= "aaaz" then
      report "string conversion " & s severity error;
      ok := false;
    end if;
    if text_of(four) /= "qqqz" or text_of(four)'left /= 4
      or text_of(four)'right /= 7 then
      report "string conversion result " & text_of(four) & " "
        & integer'image(text_of(four)'left) & " to "
        & integer'image(text_of(four)'right) severity error;
      ok := false;
    end if;
    if last_of(3, "pqrs") /= 's' then
      report "character array conversion of a STRING slice" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
