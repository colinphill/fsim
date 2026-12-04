-- fsim: top=be_r5_vhdl_null_concatenation(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.5, 9.3.2, 15.8: a null string or bit string literal
-- as either operand of "&" yields the other operand, also as a subprogram
-- actual, an allocator value or a constant's initial value whose subtype
-- takes its bounds from it (gate BE R5, next-gate-found entry 64).
entity be_r5_vhdl_null_concatenation is end entity;
architecture a of be_r5_vhdl_null_concatenation is
  type bv_ptr is access bit_vector;
  type s_ptr is access string;
  function len(x : string) return integer is begin return x'length; end;
  function blen(x : bit_vector) return integer is begin return x'length; end;
begin
  process
    variable s : string(1 to 3) := "abc";
    variable b : bit_vector(3 downto 0) := "1010";
    variable c : bit_vector(3 downto 0);
    variable p : bv_ptr;
    variable q : s_ptr;
    constant k : bit_vector := b & "";
    constant k2 : bit_vector := "" & b;
    constant k3 : string := s & "";
    constant k4 : bit_vector := b & x"";
    variable ok : boolean := true;
  begin
    ok := ok and ("" & s) = "abc" and len("" & s) = 3;
    ok := ok and (s & "") = "abc" and len(s & "") = 3;
    ok := ok and blen(b & x"") = 4 and blen(x"" & b) = 4;
    p := new bit_vector'(x"");
    q := new string'("");
    ok := ok and p.all'length = 0 and q.all'length = 0;
    ok := ok and len("") = 0 and blen(b"") = 0;
    c := b & "";
    ok := ok and c = "1010";
    ok := ok and k'length = 4 and k = "1010" and k2'length = 4 and k2 = "1010"
      and k3'length = 3 and k3 = "abc" and k4'length = 4 and k4 = "1010";
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
