-- fsim: top=m45_vhdl_constant_initializer_reports(t) top=m45_vhdl_elaboration_memo_reports(t) top=e2_audit_fixed_arith_4f(test) top=e2_audit_fixed_misc_14(audit) top=e2_audit_fixed_misc_16(audit) top=e2_audit_fixed_misc_22(audit) top=vhdl_fixed_null_truncation_reports_20261128(sim) top=e2_audit_float_13(t) top=e2_audit_float_3(t) top=m44_numeric_zero_divisor(t) top=be_vhdl_psl_next_at_run_end(a) top=be_vhdl_psl_sere_at_run_end(a) top=m44_psl_typed_leaves(a) top=m44_psl_vunit_binding(a) top=m45_psl_directive_attempts(a) top=m45_psl_strong_operators(a) top=e2_audit_vital_25(t) top=e3_vital_state_table_length(t) top=e3_vital_state_table_symbol(t) top=e3_vital_truth_table_symbol(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== m45_vhdl_constant_initializer_reports ====
-- IEEE 1076-2008 14.4.2.1, 14.4.2.5, 10.3, 10.4: the value of a constant is
-- computed once, when its declaration is elaborated, and a report statement
-- or a failed assertion in a function that computes it (or an index bound)
-- reports then, as it would at run time; reads of the constant see that
-- value and do not run the function again (F-K-V183: fsim dropped these
-- reports, and re-ran a scalar constant's call for each read). Each
-- instance prints one note per constant and per bound, and the W = 4
-- instance its warning, as the .expected-errors file beside this fixture
-- lists (count-exact). Vivado xsim 2025.2.1 gives the same values (PASS)
-- but prints none of the initializers' reports, at xelab or at run time (a
-- deviation from 10.3, 10.4: the reports are part of the evaluation).
library ieee;
use ieee.std_logic_1164.all;

entity m45_vhdl_constant_initializer_reports_c is
  generic (W : natural := 8);
  port (o : out integer);
end entity;

architecture a of m45_vhdl_constant_initializer_reports_c is
  function make_mask(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    report "constant reports: make_mask ran" severity note;
    assert n /= 4 report "constant reports: make_mask n is four" severity warning;
    return r;
  end function;
  function twice(n : natural) return integer is
  begin
    report "constant reports: twice ran" severity note;
    return n * 2;
  end function;
  function last(n : natural) return natural is
  begin
    report "constant reports: last ran" severity note;
    return n - 1;
  end function;
  constant MASK : std_logic_vector(W - 1 downto 0) := make_mask(W);
  constant TWO_W : integer := twice(W);
  type arr_t is array (0 to last(W)) of bit;
  signal s : integer := TWO_W;
begin
  p1 : process
  begin
    assert MASK = (W - 1 downto 0 => '1') report "FAIL: MASK" severity failure;
    assert TWO_W = 2 * W report "FAIL: TWO_W p1" severity failure;
    wait;
  end process;
  p2 : process
    variable sum : integer := 0;
  begin
    for i in 1 to 3 loop
      sum := sum + TWO_W;
    end loop;
    assert sum = 6 * W and s = 2 * W report "FAIL: TWO_W p2" severity failure;
    assert arr_t'high = W - 1 report "FAIL: arr_t" severity failure;
    o <= sum;
    wait;
  end process;
end architecture;

entity m45_vhdl_constant_initializer_reports is
end entity;

architecture t of m45_vhdl_constant_initializer_reports is
  signal o8, o4 : integer;
begin
  u8 : entity work.m45_vhdl_constant_initializer_reports_c
    generic map (W => 8) port map (o => o8);
  u4 : entity work.m45_vhdl_constant_initializer_reports_c
    generic map (W => 4) port map (o => o4);
  process
  begin
    wait for 1 ns;
    assert o8 = 48 and o4 = 24 report "FAIL: outputs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_vhdl_elaboration_memo_reports ====
-- IEEE 1076-2008 14.4.2.5, 10.3, 10.4: a signal's initial value is
-- evaluated when its declaration is elaborated, once per instance, and a
-- report statement or a failed assertion in that evaluation reports as it
-- would at run time. Two instances with the same generic values evaluate
-- the same initializer (F-K-V174P: fsim keeps the value and its reports
-- and issues the reports again for the second instance): each instance
-- prints its own note, and both W = 4 instances their warning, as the
-- .expected-errors file beside this fixture lists (count-exact). Vivado
-- xsim 2025.2.1 gives the same values (PASS) but prints none of the
-- initializers' reports, at xelab or at run time (a deviation from 10.3,
-- 10.4: the reports are part of the evaluation).
library ieee;
use ieee.std_logic_1164.all;

entity m45_vhdl_elaboration_memo_reports_c is
  generic (W : natural := 8);
  port (o : out std_logic_vector(W - 1 downto 0));
end entity;

architecture a of m45_vhdl_elaboration_memo_reports_c is
  type rom_t is array (0 to 3) of std_logic_vector(W - 1 downto 0);
  function init_rom return rom_t is
    variable r : rom_t := (others => (others => '0'));
  begin
    for i in 0 to 3 loop
      r(i) := (others => '1');
      r(i)(0) := '0';
    end loop;
    report "elaboration memo: init_rom evaluated" severity note;
    assert W /= 4 report "elaboration memo: init_rom W is four"
      severity warning;
    return r;
  end function;
  signal rom : rom_t := init_rom;
begin
  o <= rom(2);
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity m45_vhdl_elaboration_memo_reports is
end entity;

architecture t of m45_vhdl_elaboration_memo_reports is
  signal a, b : std_logic_vector(7 downto 0);
  signal c, d : std_logic_vector(3 downto 0);
begin
  u1 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 8)
    port map (o => a);
  u2 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 8)
    port map (o => b);
  u3 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 4)
    port map (o => c);
  u4 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 4)
    port map (o => d);
  process
  begin
    wait for 1 ns;
    assert a = "11111110" and b = "11111110"
      report "FAIL: W = 8 rom" severity failure;
    assert c = "1110" and d = "1110"
      report "FAIL: W = 4 rom" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_arith_4f ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (division / rem / mod by zero: the body reports (severity error) and returns saturate(result range)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_4f is
end entity;

architecture test of e2_audit_fixed_arith_4f is
    function hiu (x : ufixed) return integer is begin return x'high; end function;
    function lou (x : ufixed) return integer is begin return x'low; end function;
    function his (x : sfixed) return integer is begin return x'high; end function;
    function los (x : sfixed) return integer is begin return x'low; end function;
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable ua : ufixed(3 downto -2);
        variable uz : ufixed(2 downto -3);
        variable sa : sfixed(3 downto -2);
        variable sz : sfixed(2 downto -3);
        variable sb : sfixed(2 downto -1);
        variable r106 : ufixed(6 downto -5);
        variable r107 : ufixed(2 downto -3);
        variable r108 : ufixed(2 downto -3);
        variable r109 : sfixed(7 downto -4);
    begin
        ua := "010110";  -- 5.5
        uz := "000000";  -- 0.0
        sa := "101010";  -- -5.5
        sz := "000000";  -- 0.0
        sb := "0110";  -- 3.0
        -- ua / uz: body :617-621 rslv = 0: report error, result := saturate(result'high, result'low) (all ones) -> 111111111111 = 127.96875, range (6 downto -5)
        r106 := ua / uz;
        check(std_logic_vector(r106) = "111111111111" and hiu(ua / uz) = 6 and lou(ua / uz) = -5, "ua / uz got " & to_string(r106));
        -- ua rem uz: body :764-768 remainder(ufixed) by zero: report error, saturate (all ones); result (min(a,c) downto min(b,d)) -> 111111 = 7.875, range (2 downto -3)
        r107 := ua rem uz;
        check(std_logic_vector(r107) = "111111", "ua rem uz got " & to_string(r107));
        -- ua mod uz: body :841-852 modulo = remainder: by zero saturates -> 111111 = 7.875, range (2 downto -3)
        r108 := ua mod uz;
        check(std_logic_vector(r108) = "111111", "ua mod uz got " & to_string(r108));
        -- sa / sz: body :659-663 rslv = 0: report error, saturate (0111...1) -> 011111111111 = 127.9375, range (7 downto -4)
        r109 := sa / sz;
        check(std_logic_vector(r109) = "011111111111" and his(sa / sz) = 7 and los(sa / sz) = -4, "sa / sz got " & to_string(r109));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_misc_14 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching ordering operators ?< ?<= ?> ?>=
-- (body :1830-1912, :1956-2038) with the numeric_std ordering. Expected values are derived from the cited text,
-- ufixed operands only. never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_14 is
end entity;

architecture audit of e2_audit_fixed_misc_14 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c60_a : ufixed(3 downto -2) := "011010";
    constant c60_b : ufixed(1 downto -1) := "110";
    variable c60_u : std_ulogic;
    constant c61_a : ufixed(3 downto -2) := "011010";
    constant c61_b : ufixed(1 downto -1) := "110";
    variable c61_u : std_ulogic;
    constant c62_a : ufixed(3 downto -2) := "011010";
    constant c62_b : ufixed(1 downto -1) := "110";
    variable c62_u : std_ulogic;
    constant c63_a : ufixed(3 downto -2) := "011010";
    constant c63_b : ufixed(1 downto -1) := "110";
    variable c63_u : std_ulogic;
    constant c64_a : ufixed(3 downto -2) := "000110";
    constant c64_b : ufixed(0 downto -1) := "11";
    variable c64_u : std_ulogic;
    constant c65_a : ufixed(3 downto -2) := "000110";
    constant c65_b : ufixed(0 downto -1) := "11";
    variable c65_u : std_ulogic;
    constant c66_a : ufixed(3 downto -2) := "000110";
    constant c66_b : ufixed(0 downto -1) := "11";
    variable c66_u : std_ulogic;
    constant c67_a : ufixed(3 downto -2) := "000110";
    constant c67_b : ufixed(0 downto -1) := "11";
    variable c67_u : std_ulogic;
    constant c68_a : ufixed(3 downto 0) := "1000";
    constant c68_b : ufixed(3 downto 0) := "0111";
    variable c68_u : std_ulogic;
    constant c69_a : ufixed(3 downto 0) := "1000";
    constant c69_b : ufixed(3 downto 0) := "0111";
    variable c69_u : std_ulogic;
    constant c70_a : ufixed(3 downto 0) := "1000";
    constant c70_b : ufixed(3 downto 0) := "0111";
    variable c70_u : std_ulogic;
    constant c71_a : ufixed(3 downto 0) := "1000";
    constant c71_b : ufixed(3 downto 0) := "0111";
    variable c71_u : std_ulogic;
    constant c72_a : ufixed(-1 downto -3) := "101";
    constant c72_b : ufixed(-2 downto -4) := "101";
    variable c72_u : std_ulogic;
    constant c73_a : ufixed(-1 downto -3) := "101";
    constant c73_b : ufixed(-2 downto -4) := "101";
    variable c73_u : std_ulogic;
    constant c74_a : ufixed(-1 downto -3) := "101";
    constant c74_b : ufixed(-2 downto -4) := "101";
    variable c74_u : std_ulogic;
    constant c75_a : ufixed(-1 downto -3) := "101";
    constant c75_b : ufixed(-2 downto -4) := "101";
    variable c75_u : std_ulogic;
    constant c76_a : ufixed(3 downto 0) := "01X1";
    constant c76_b : ufixed(3 downto 0) := "0101";
    variable c76_u : std_ulogic;
    constant c77_a : ufixed(3 downto 0) := "01X1";
    constant c77_b : ufixed(3 downto 0) := "0101";
    variable c77_u : std_ulogic;
    constant c78_a : ufixed(3 downto 0) := "01X1";
    constant c78_b : ufixed(3 downto 0) := "0101";
    variable c78_u : std_ulogic;
    constant c79_a : ufixed(3 downto 0) := "01X1";
    constant c79_b : ufixed(3 downto 0) := "0101";
    variable c79_u : std_ulogic;
    constant c80_a : ufixed(3 downto 0) := "0101";
    constant c80_b : ufixed(3 downto 0) := "01Z1";
    variable c80_u : std_ulogic;
    constant c81_a : ufixed(3 downto 0) := "0101";
    constant c81_b : ufixed(3 downto 0) := "01Z1";
    variable c81_u : std_ulogic;
    constant c82_a : ufixed(3 downto 0) := "0101";
    constant c82_b : ufixed(3 downto 0) := "01Z1";
    variable c82_u : std_ulogic;
    constant c83_a : ufixed(3 downto 0) := "0101";
    constant c83_b : ufixed(3 downto 0) := "01Z1";
    variable c83_u : std_ulogic;
    constant c84_a : ufixed(3 downto 0) := "U101";
    constant c84_b : ufixed(3 downto 0) := "0101";
    variable c84_u : std_ulogic;
    constant c85_a : ufixed(3 downto 0) := "U101";
    constant c85_b : ufixed(3 downto 0) := "0101";
    variable c85_u : std_ulogic;
    constant c86_a : ufixed(3 downto 0) := "U101";
    constant c86_b : ufixed(3 downto 0) := "0101";
    variable c86_u : std_ulogic;
    constant c87_a : ufixed(3 downto 0) := "U101";
    constant c87_b : ufixed(3 downto 0) := "0101";
    variable c87_u : std_ulogic;
    constant c88_a : ufixed(3 downto 0) := "01-1";
    constant c88_b : ufixed(3 downto 0) := "0101";
    variable c88_u : std_ulogic;
    procedure chk (got, want : boolean; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & boolean'image(got) severity error;
    end procedure;
    procedure chkv (got, want : std_ulogic_vector; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & to_string(got) & " want " & to_string(want) severity error;
    end procedure;
    procedure chki (got, want : integer; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & integer'image(got) severity error;
    end procedure;
    procedure chku (got, want : std_ulogic; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & std_ulogic'image(got) severity error;
    end procedure;
    procedure chks (got, want : string; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & got severity error;
    end procedure;
  begin
    -- case 60: ufixed(3 downto -2)="011010" ?< ufixed(1 downto -1)="110" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c60_u := c60_a ?< c60_b;
    chku(c60_u, '0', "case 60 ufixed first pair ?<");
    -- case 61: ufixed(3 downto -2)="011010" ?<= ufixed(1 downto -1)="110" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c61_u := c61_a ?<= c61_b;
    chku(c61_u, '0', "case 61 ufixed first pair ?<=");
    -- case 62: ufixed(3 downto -2)="011010" ?> ufixed(1 downto -1)="110" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c62_u := c62_a ?> c62_b;
    chku(c62_u, '1', "case 62 ufixed first pair ?>");
    -- case 63: ufixed(3 downto -2)="011010" ?>= ufixed(1 downto -1)="110" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3
    c63_u := c63_a ?>= c63_b;
    chku(c63_u, '1', "case 63 ufixed first pair ?>=");
    -- case 64: ufixed(3 downto -2)="000110" ?< ufixed(0 downto -1)="11" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c64_u := c64_a ?< c64_b;
    chku(c64_u, '0', "case 64 ufixed second pair ?<");
    -- case 65: ufixed(3 downto -2)="000110" ?<= ufixed(0 downto -1)="11" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c65_u := c65_a ?<= c65_b;
    chku(c65_u, '1', "case 65 ufixed second pair ?<=");
    -- case 66: ufixed(3 downto -2)="000110" ?> ufixed(0 downto -1)="11" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c66_u := c66_a ?> c66_b;
    chku(c66_u, '0', "case 66 ufixed second pair ?>");
    -- case 67: ufixed(3 downto -2)="000110" ?>= ufixed(0 downto -1)="11" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 3/2
    c67_u := c67_a ?>= c67_b;
    chku(c67_u, '1', "case 67 ufixed second pair ?>=");
    -- case 68: ufixed(3 downto 0)="1000" ?< ufixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c68_u := c68_a ?< c68_b;
    chku(c68_u, '0', "case 68 ufixed high bit ?<");
    -- case 69: ufixed(3 downto 0)="1000" ?<= ufixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c69_u := c69_a ?<= c69_b;
    chku(c69_u, '0', "case 69 ufixed high bit ?<=");
    -- case 70: ufixed(3 downto 0)="1000" ?> ufixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c70_u := c70_a ?> c70_b;
    chku(c70_u, '1', "case 70 ufixed high bit ?>");
    -- case 71: ufixed(3 downto 0)="1000" ?>= ufixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 8 and 7
    c71_u := c71_a ?>= c71_b;
    chku(c71_u, '1', "case 71 ufixed high bit ?>=");
    -- case 72: ufixed(-1 downto -3)="101" ?< ufixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c72_u := c72_a ?< c72_b;
    chku(c72_u, '0', "case 72 ufixed negative index only ?<");
    -- case 73: ufixed(-1 downto -3)="101" ?<= ufixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c73_u := c73_a ?<= c73_b;
    chku(c73_u, '0', "case 73 ufixed negative index only ?<=");
    -- case 74: ufixed(-1 downto -3)="101" ?> ufixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c74_u := c74_a ?> c74_b;
    chku(c74_u, '1', "case 74 ufixed negative index only ?>");
    -- case 75: ufixed(-1 downto -3)="101" ?>= ufixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 5/8 and 5/16
    c75_u := c75_a ?>= c75_b;
    chku(c75_u, '1', "case 75 ufixed negative index only ?>=");
    -- case 76: ufixed(3 downto 0)="01X1" ?< ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c76_u := c76_a ?< c76_b;
    chku(c76_u, 'X', "case 76 ufixed X in left ?<");
    -- case 77: ufixed(3 downto 0)="01X1" ?<= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c77_u := c77_a ?<= c77_b;
    chku(c77_u, 'X', "case 77 ufixed X in left ?<=");
    -- case 78: ufixed(3 downto 0)="01X1" ?> ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c78_u := c78_a ?> c78_b;
    chku(c78_u, 'X', "case 78 ufixed X in left ?>");
    -- case 79: ufixed(3 downto 0)="01X1" ?>= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c79_u := c79_a ?>= c79_b;
    chku(c79_u, 'X', "case 79 ufixed X in left ?>=");
    -- case 80: ufixed(3 downto 0)="0101" ?< ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c80_u := c80_a ?< c80_b;
    chku(c80_u, 'X', "case 80 ufixed Z in right ?<");
    -- case 81: ufixed(3 downto 0)="0101" ?<= ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c81_u := c81_a ?<= c81_b;
    chku(c81_u, 'X', "case 81 ufixed Z in right ?<=");
    -- case 82: ufixed(3 downto 0)="0101" ?> ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c82_u := c82_a ?> c82_b;
    chku(c82_u, 'X', "case 82 ufixed Z in right ?>");
    -- case 83: ufixed(3 downto 0)="0101" ?>= ufixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c83_u := c83_a ?>= c83_b;
    chku(c83_u, 'X', "case 83 ufixed Z in right ?>=");
    -- case 84: ufixed(3 downto 0)="U101" ?< ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c84_u := c84_a ?< c84_b;
    chku(c84_u, 'X', "case 84 ufixed U in left ?<");
    -- case 85: ufixed(3 downto 0)="U101" ?<= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c85_u := c85_a ?<= c85_b;
    chku(c85_u, 'X', "case 85 ufixed U in left ?<=");
    -- case 86: ufixed(3 downto 0)="U101" ?> ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c86_u := c86_a ?> c86_b;
    chku(c86_u, 'X', "case 86 ufixed U in left ?>");
    -- case 87: ufixed(3 downto 0)="U101" ?>= ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c87_u := c87_a ?>= c87_b;
    chku(c87_u, 'X', "case 87 ufixed U in left ?>=");
    -- case 88: ufixed(3 downto 0)="01-1" ?> ufixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; '-' in a compare string reports an error and returns X (numeric_std-body :2232-2243); body severity error
    c88_u := c88_a ?> c88_b;
    chku(c88_u, 'X', "case 88 ufixed dash operand ?>");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_16 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching ordering operators ?< ?<= ?> ?>=
-- (body :1830-1912, :1956-2038) with the numeric_std ordering. Expected values are derived from the cited text,
-- sfixed operands only. never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_16 is
end entity;

architecture audit of e2_audit_fixed_misc_16 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c89_a : sfixed(3 downto -2) := "011010";
    constant c89_b : sfixed(1 downto -1) := "011";
    variable c89_u : std_ulogic;
    constant c90_a : sfixed(3 downto -2) := "011010";
    constant c90_b : sfixed(1 downto -1) := "011";
    variable c90_u : std_ulogic;
    constant c91_a : sfixed(3 downto -2) := "011010";
    constant c91_b : sfixed(1 downto -1) := "011";
    variable c91_u : std_ulogic;
    constant c92_a : sfixed(3 downto -2) := "011010";
    constant c92_b : sfixed(1 downto -1) := "011";
    variable c92_u : std_ulogic;
    constant c93_a : sfixed(3 downto -2) := "000110";
    constant c93_b : sfixed(0 downto -1) := "01";
    variable c93_u : std_ulogic;
    constant c94_a : sfixed(3 downto -2) := "000110";
    constant c94_b : sfixed(0 downto -1) := "01";
    variable c94_u : std_ulogic;
    constant c95_a : sfixed(3 downto -2) := "000110";
    constant c95_b : sfixed(0 downto -1) := "01";
    variable c95_u : std_ulogic;
    constant c96_a : sfixed(3 downto -2) := "000110";
    constant c96_b : sfixed(0 downto -1) := "01";
    variable c96_u : std_ulogic;
    constant c97_a : sfixed(3 downto 0) := "1000";
    constant c97_b : sfixed(3 downto 0) := "0111";
    variable c97_u : std_ulogic;
    constant c98_a : sfixed(3 downto 0) := "1000";
    constant c98_b : sfixed(3 downto 0) := "0111";
    variable c98_u : std_ulogic;
    constant c99_a : sfixed(3 downto 0) := "1000";
    constant c99_b : sfixed(3 downto 0) := "0111";
    variable c99_u : std_ulogic;
    constant c100_a : sfixed(3 downto 0) := "1000";
    constant c100_b : sfixed(3 downto 0) := "0111";
    variable c100_u : std_ulogic;
    constant c101_a : sfixed(-1 downto -3) := "101";
    constant c101_b : sfixed(-2 downto -4) := "101";
    variable c101_u : std_ulogic;
    constant c102_a : sfixed(-1 downto -3) := "101";
    constant c102_b : sfixed(-2 downto -4) := "101";
    variable c102_u : std_ulogic;
    constant c103_a : sfixed(-1 downto -3) := "101";
    constant c103_b : sfixed(-2 downto -4) := "101";
    variable c103_u : std_ulogic;
    constant c104_a : sfixed(-1 downto -3) := "101";
    constant c104_b : sfixed(-2 downto -4) := "101";
    variable c104_u : std_ulogic;
    constant c105_a : sfixed(3 downto 0) := "01X1";
    constant c105_b : sfixed(3 downto 0) := "0101";
    variable c105_u : std_ulogic;
    constant c106_a : sfixed(3 downto 0) := "01X1";
    constant c106_b : sfixed(3 downto 0) := "0101";
    variable c106_u : std_ulogic;
    constant c107_a : sfixed(3 downto 0) := "01X1";
    constant c107_b : sfixed(3 downto 0) := "0101";
    variable c107_u : std_ulogic;
    constant c108_a : sfixed(3 downto 0) := "01X1";
    constant c108_b : sfixed(3 downto 0) := "0101";
    variable c108_u : std_ulogic;
    constant c109_a : sfixed(3 downto 0) := "0101";
    constant c109_b : sfixed(3 downto 0) := "01Z1";
    variable c109_u : std_ulogic;
    constant c110_a : sfixed(3 downto 0) := "0101";
    constant c110_b : sfixed(3 downto 0) := "01Z1";
    variable c110_u : std_ulogic;
    constant c111_a : sfixed(3 downto 0) := "0101";
    constant c111_b : sfixed(3 downto 0) := "01Z1";
    variable c111_u : std_ulogic;
    constant c112_a : sfixed(3 downto 0) := "0101";
    constant c112_b : sfixed(3 downto 0) := "01Z1";
    variable c112_u : std_ulogic;
    constant c113_a : sfixed(3 downto 0) := "U101";
    constant c113_b : sfixed(3 downto 0) := "0101";
    variable c113_u : std_ulogic;
    constant c114_a : sfixed(3 downto 0) := "U101";
    constant c114_b : sfixed(3 downto 0) := "0101";
    variable c114_u : std_ulogic;
    constant c115_a : sfixed(3 downto 0) := "U101";
    constant c115_b : sfixed(3 downto 0) := "0101";
    variable c115_u : std_ulogic;
    constant c116_a : sfixed(3 downto 0) := "U101";
    constant c116_b : sfixed(3 downto 0) := "0101";
    variable c116_u : std_ulogic;
    constant c117_a : sfixed(3 downto 0) := "01-1";
    constant c117_b : sfixed(3 downto 0) := "0101";
    variable c117_u : std_ulogic;
    procedure chk (got, want : boolean; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & boolean'image(got) severity error;
    end procedure;
    procedure chkv (got, want : std_ulogic_vector; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & to_string(got) & " want " & to_string(want) severity error;
    end procedure;
    procedure chki (got, want : integer; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & integer'image(got) severity error;
    end procedure;
    procedure chku (got, want : std_ulogic; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & std_ulogic'image(got) severity error;
    end procedure;
    procedure chks (got, want : string; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & got severity error;
    end procedure;
  begin
    -- case 89: sfixed(3 downto -2)="011010" ?< sfixed(1 downto -1)="011" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c89_u := c89_a ?< c89_b;
    chku(c89_u, '0', "case 89 sfixed first pair ?<");
    -- case 90: sfixed(3 downto -2)="011010" ?<= sfixed(1 downto -1)="011" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c90_u := c90_a ?<= c90_b;
    chku(c90_u, '0', "case 90 sfixed first pair ?<=");
    -- case 91: sfixed(3 downto -2)="011010" ?> sfixed(1 downto -1)="011" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c91_u := c91_a ?> c91_b;
    chku(c91_u, '1', "case 91 sfixed first pair ?>");
    -- case 92: sfixed(3 downto -2)="011010" ?>= sfixed(1 downto -1)="011" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 13/2 and 3/2
    c92_u := c92_a ?>= c92_b;
    chku(c92_u, '1', "case 92 sfixed first pair ?>=");
    -- case 93: sfixed(3 downto -2)="000110" ?< sfixed(0 downto -1)="01" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c93_u := c93_a ?< c93_b;
    chku(c93_u, '0', "case 93 sfixed second pair ?<");
    -- case 94: sfixed(3 downto -2)="000110" ?<= sfixed(0 downto -1)="01" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c94_u := c94_a ?<= c94_b;
    chku(c94_u, '0', "case 94 sfixed second pair ?<=");
    -- case 95: sfixed(3 downto -2)="000110" ?> sfixed(0 downto -1)="01" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c95_u := c95_a ?> c95_b;
    chku(c95_u, '1', "case 95 sfixed second pair ?>");
    -- case 96: sfixed(3 downto -2)="000110" ?>= sfixed(0 downto -1)="01" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values 3/2 and 1/2
    c96_u := c96_a ?>= c96_b;
    chku(c96_u, '1', "case 96 sfixed second pair ?>=");
    -- case 97: sfixed(3 downto 0)="1000" ?< sfixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c97_u := c97_a ?< c97_b;
    chku(c97_u, '1', "case 97 sfixed high bit ?<");
    -- case 98: sfixed(3 downto 0)="1000" ?<= sfixed(3 downto 0)="0111" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c98_u := c98_a ?<= c98_b;
    chku(c98_u, '1', "case 98 sfixed high bit ?<=");
    -- case 99: sfixed(3 downto 0)="1000" ?> sfixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c99_u := c99_a ?> c99_b;
    chku(c99_u, '0', "case 99 sfixed high bit ?>");
    -- case 100: sfixed(3 downto 0)="1000" ?>= sfixed(3 downto 0)="0111" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -8 and 7
    c100_u := c100_a ?>= c100_b;
    chku(c100_u, '0', "case 100 sfixed high bit ?>=");
    -- case 101: sfixed(-1 downto -3)="101" ?< sfixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c101_u := c101_a ?< c101_b;
    chku(c101_u, '1', "case 101 sfixed negative index only ?<");
    -- case 102: sfixed(-1 downto -3)="101" ?<= sfixed(-2 downto -4)="101" = '1'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c102_u := c102_a ?<= c102_b;
    chku(c102_u, '1', "case 102 sfixed negative index only ?<=");
    -- case 103: sfixed(-1 downto -3)="101" ?> sfixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c103_u := c103_a ?> c103_b;
    chku(c103_u, '0', "case 103 sfixed negative index only ?>");
    -- case 104: sfixed(-1 downto -3)="101" ?>= sfixed(-2 downto -4)="101" = '0'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; values -3/8 and -3/16
    c104_u := c104_a ?>= c104_b;
    chku(c104_u, '0', "case 104 sfixed negative index only ?>=");
    -- case 105: sfixed(3 downto 0)="01X1" ?< sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c105_u := c105_a ?< c105_b;
    chku(c105_u, 'X', "case 105 sfixed X in left ?<");
    -- case 106: sfixed(3 downto 0)="01X1" ?<= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c106_u := c106_a ?<= c106_b;
    chku(c106_u, 'X', "case 106 sfixed X in left ?<=");
    -- case 107: sfixed(3 downto 0)="01X1" ?> sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c107_u := c107_a ?> c107_b;
    chku(c107_u, 'X', "case 107 sfixed X in left ?>");
    -- case 108: sfixed(3 downto 0)="01X1" ?>= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c108_u := c108_a ?>= c108_b;
    chku(c108_u, 'X', "case 108 sfixed X in left ?>=");
    -- case 109: sfixed(3 downto 0)="0101" ?< sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c109_u := c109_a ?< c109_b;
    chku(c109_u, 'X', "case 109 sfixed Z in right ?<");
    -- case 110: sfixed(3 downto 0)="0101" ?<= sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c110_u := c110_a ?<= c110_b;
    chku(c110_u, 'X', "case 110 sfixed Z in right ?<=");
    -- case 111: sfixed(3 downto 0)="0101" ?> sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c111_u := c111_a ?> c111_b;
    chku(c111_u, 'X', "case 111 sfixed Z in right ?>");
    -- case 112: sfixed(3 downto 0)="0101" ?>= sfixed(3 downto 0)="01Z1" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c112_u := c112_a ?>= c112_b;
    chku(c112_u, 'X', "case 112 sfixed Z in right ?>=");
    -- case 113: sfixed(3 downto 0)="U101" ?< sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c113_u := c113_a ?< c113_b;
    chku(c113_u, 'X', "case 113 sfixed U in left ?<");
    -- case 114: sfixed(3 downto 0)="U101" ?<= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c114_u := c114_a ?<= c114_b;
    chku(c114_u, 'X', "case 114 sfixed U in left ?<=");
    -- case 115: sfixed(3 downto 0)="U101" ?> sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c115_u := c115_a ?> c115_b;
    chku(c115_u, 'X', "case 115 sfixed U in left ?>");
    -- case 116: sfixed(3 downto 0)="U101" ?>= sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; IS_X operand -> X (numeric_std-body :2246-2250)
    c116_u := c116_a ?>= c116_b;
    chku(c116_u, 'X', "case 116 sfixed U in left ?>=");
    -- case 117: sfixed(3 downto 0)="01-1" ?> sfixed(3 downto 0)="0101" = 'X'
    -- body :1830-1912 (ufixed) / :1956-2038 (sfixed): resize to common range then numeric_std ordering "?<" etc (numeric_std-body :2224-2400): X when either operand IS_X, else 1/0; '-' in a compare string reports an error and returns X (numeric_std-body :2232-2243); body severity error
    c117_u := c117_a ?> c117_b;
    chku(c117_u, 'X', "case 117 sfixed dash operand ?>");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_22 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: FROM_STRING / FROM_BSTRING / FROM_HSTRING /
-- FROM_OSTRING (and their aliases) (body :6092-6376) with READ/HREAD/OREAD. Expected values are derived from the body text
-- sfixed results only. cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_22 is
end entity;

architecture audit of e2_audit_fixed_misc_22 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    variable c23_r : sfixed(3 downto -2);
    variable c23_v : std_ulogic_vector(5 downto 0);
    variable c24_r : sfixed(3 downto -2);
    variable c24_v : std_ulogic_vector(5 downto 0);
    variable c25_r : sfixed(3 downto -2);
    variable c25_v : std_ulogic_vector(5 downto 0);
    variable c26_r : sfixed(3 downto -2);
    variable c26_v : std_ulogic_vector(5 downto 0);
    variable c27_r : sfixed(3 downto -2);
    variable c27_v : std_ulogic_vector(5 downto 0);
    variable c28_r : sfixed(3 downto -2);
    variable c28_v : std_ulogic_vector(5 downto 0);
    variable c29_r : sfixed(3 downto -2);
    variable c29_v : std_ulogic_vector(5 downto 0);
    variable c30_r : sfixed(1 downto -1);
    variable c30_v : std_ulogic_vector(2 downto 0);
    variable c31_r : sfixed(7 downto 4);
    variable c31_v : std_ulogic_vector(3 downto 0);
    variable c32_r : sfixed(3 downto -2);
    variable c32_v : std_ulogic_vector(5 downto 0);
    constant c32_s : sfixed(3 downto -2) := "000000";
    variable c33_r : sfixed(3 downto -2);
    variable c33_v : std_ulogic_vector(5 downto 0);
    variable c34_r : sfixed(4 downto -3);
    variable c34_v : std_ulogic_vector(7 downto 0);
    variable c35_r : sfixed(3 downto -4);
    variable c35_v : std_ulogic_vector(7 downto 0);
    variable c36_r : sfixed(5 downto -3);
    variable c36_v : std_ulogic_vector(8 downto 0);
    variable c37_r : sfixed(3 downto -2);
    variable c37_v : std_ulogic_vector(5 downto 0);
    variable c38_r : sfixed(3 downto -2);
    variable c38_v : std_ulogic_vector(5 downto 0);
    variable c39_r : sfixed(7 downto 0);
    variable c39_v : std_ulogic_vector(7 downto 0);
    variable c40_r : sfixed(3 downto -2);
    variable c40_v : std_ulogic_vector(5 downto 0);
    variable c41_r : sfixed(3 downto -2);
    variable c41_v : std_ulogic_vector(5 downto 0);
    variable c42_r : sfixed(3 downto -2);
    variable c42_v : std_ulogic_vector(5 downto 0);
    variable c43_r : sfixed(3 downto -2);
    variable c43_v : std_ulogic_vector(5 downto 0);
    constant c43_s : sfixed(3 downto -2) := "000000";
    variable c44_r : sfixed(3 downto -2);
    variable c44_v : std_ulogic_vector(5 downto 0);
    constant c44_s : sfixed(3 downto -2) := "000000";
    variable c45_r : sfixed(3 downto -2);
    variable c45_v : std_ulogic_vector(5 downto 0);
    variable c46_r : sfixed(3 downto -2);
    variable c46_v : std_ulogic_vector(5 downto 0);
    constant c47_z : sfixed(3 downto 0) := "0000";
    variable c47_q : boolean;
    variable c48_r : sfixed(5 downto 0);
    variable c48_v : std_ulogic_vector(5 downto 0);
    procedure chk (got, want : boolean; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & boolean'image(got) severity error;
    end procedure;
    procedure chkv (got, want : std_ulogic_vector; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & to_string(got) & " want " & to_string(want) severity error;
    end procedure;
    procedure chki (got, want : integer; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & integer'image(got) severity error;
    end procedure;
    procedure chku (got, want : std_ulogic; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & std_ulogic'image(got) severity error;
    end procedure;
    procedure chks (got, want : string; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & got severity error;
    end procedure;
  begin
    -- case 23: from_string("011010", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c23_r := from_string("011010", 3, -2);
    c23_v(5) := c23_r(3); c23_v(4) := c23_r(2); c23_v(3) := c23_r(1); c23_v(2) := c23_r(0); c23_v(1) := c23_r(-1); c23_v(0) := c23_r(-2);
    chkv(c23_v, "011010", "case 23 sfixed binary no point");
    -- case 24: from_string("0110.10", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c24_r := from_string("0110.10", 3, -2);
    c24_v(5) := c24_r(3); c24_v(4) := c24_r(2); c24_v(3) := c24_r(1); c24_v(2) := c24_r(0); c24_v(1) := c24_r(-1); c24_v(0) := c24_r(-2);
    chkv(c24_v, "011010", "case 24 sfixed binary with point");
    -- case 25: from_string("01_10.1_0", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c25_r := from_string("01_10.1_0", 3, -2);
    c25_v(5) := c25_r(3); c25_v(4) := c25_r(2); c25_v(3) := c25_r(1); c25_v(2) := c25_r(0); c25_v(1) := c25_r(-1); c25_v(0) := c25_r(-2);
    chkv(c25_v, "011010", "case 25 sfixed binary with underscores");
    -- case 26: from_string("01X0.Z1", 3, -2) = "01X0Z1" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c26_r := from_string("01X0.Z1", 3, -2);
    c26_v(5) := c26_r(3); c26_v(4) := c26_r(2); c26_v(3) := c26_r(1); c26_v(2) := c26_r(0); c26_v(1) := c26_r(-1); c26_v(0) := c26_r(-2);
    chkv(c26_v, "01X0Z1", "case 26 sfixed binary metavalues");
    -- case 27: from_string("0UW0.L-", 3, -2) = "0UW0L-" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c27_r := from_string("0UW0.L-", 3, -2);
    c27_v(5) := c27_r(3); c27_v(4) := c27_r(2); c27_v(3) := c27_r(1); c27_v(2) := c27_r(0); c27_v(1) := c27_r(-1); c27_v(0) := c27_r(-2);
    chkv(c27_v, "0UW0L-", "case 27 sfixed binary U W L dash");
    -- case 28: from_bstring("0110.10", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_bstring)
    c28_r := from_bstring("0110.10", 3, -2);
    c28_v(5) := c28_r(3); c28_v(4) := c28_r(2); c28_v(3) := c28_r(1); c28_v(2) := c28_r(0); c28_v(1) := c28_r(-1); c28_v(0) := c28_r(-2);
    chkv(c28_v, "011010", "case 28 sfixed from_bstring alias");
    -- case 29: from_binary_string("0110.10", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_binary_string)
    c29_r := from_binary_string("0110.10", 3, -2);
    c29_v(5) := c29_r(3); c29_v(4) := c29_r(2); c29_v(3) := c29_r(1); c29_v(2) := c29_r(0); c29_v(1) := c29_r(-1); c29_v(0) := c29_r(-2);
    chkv(c29_v, "011010", "case 29 sfixed from_binary_string alias");
    -- case 30: from_string("10.1", 1, -1) = "101" (sfixed(1 downto -1))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c30_r := from_string("10.1", 1, -1);
    c30_v(2) := c30_r(1); c30_v(1) := c30_r(0); c30_v(0) := c30_r(-1);
    chkv(c30_v, "101", "case 30 sfixed binary 2.1 short");
    -- case 31: from_string("1001", 7, 4) = "1001" (sfixed(7 downto 4))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c31_r := from_string("1001", 7, 4);
    c31_v(3) := c31_r(7); c31_v(2) := c31_r(6); c31_v(1) := c31_r(5); c31_v(0) := c31_r(4);
    chkv(c31_v, "1001", "case 31 sfixed binary positive low index");
    -- case 32: from_string("0110.10", c32_s) = "011010" (sfixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0; size_res form :6210-6216 / :6234-6240
    c32_r := from_string("0110.10", c32_s);
    c32_v(5) := c32_r(3); c32_v(4) := c32_r(2); c32_v(3) := c32_r(1); c32_v(2) := c32_r(0); c32_v(1) := c32_r(-1); c32_v(0) := c32_r(-2);
    chkv(c32_v, "011010", "case 32 sfixed size_res form");
    -- case 33: from_string("0110.10") = "011010" (sfixed(3 downto -2))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c33_r := from_string("0110.10");
    c33_v(5) := c33_r(3); c33_v(4) := c33_r(2); c33_v(3) := c33_r(1); c33_v(2) := c33_r(0); c33_v(1) := c33_r(-1); c33_v(0) := c33_r(-2);
    chkv(c33_v, "011010", "case 33 sfixed one-argument form bounds from the point");
    -- case 34: from_string("10110.011") = "10110011" (sfixed(4 downto -3))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c34_r := from_string("10110.011");
    c34_v(7) := c34_r(4); c34_v(6) := c34_r(3); c34_v(5) := c34_r(2); c34_v(4) := c34_r(1); c34_v(3) := c34_r(0); c34_v(2) := c34_r(-1); c34_v(1) := c34_r(-2); c34_v(0) := c34_r(-3);
    chkv(c34_v, "10110011", "case 34 sfixed one-argument form 5.3");
    -- case 35: from_hstring("6.8") = "01101000" (sfixed(3 downto -4))
    -- body :6338-6346 from_hstring(hstring) : bounds (3,-4) from calculate_string_boundry (l=0,r=-1 times 4)
    c35_r := from_hstring("6.8");
    c35_v(7) := c35_r(3); c35_v(6) := c35_r(2); c35_v(5) := c35_r(1); c35_v(4) := c35_r(0); c35_v(3) := c35_r(-1); c35_v(2) := c35_r(-2); c35_v(1) := c35_r(-3); c35_v(0) := c35_r(-4);
    chkv(c35_v, "01101000", "case 35 sfixed one-argument hstring");
    -- case 36: from_ostring("06.4") = "000110100" (sfixed(5 downto -3))
    -- body :6328-6336 from_ostring(ostring): bounds (1,-1) -> (5,-3)
    c36_r := from_ostring("06.4");
    c36_v(8) := c36_r(5); c36_v(7) := c36_r(4); c36_v(6) := c36_r(3); c36_v(5) := c36_r(2); c36_v(4) := c36_r(1); c36_v(3) := c36_r(0); c36_v(2) := c36_r(-1); c36_v(1) := c36_r(-2); c36_v(0) := c36_r(-3);
    chkv(c36_v, "000110100", "case 36 sfixed one-argument ostring");
    -- case 37: from_hstring("6.8", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c37_r := from_hstring("6.8", 3, -2);
    c37_v(5) := c37_r(3); c37_v(4) := c37_r(2); c37_v(3) := c37_r(1); c37_v(2) := c37_r(0); c37_v(1) := c37_r(-1); c37_v(0) := c37_r(-2);
    chkv(c37_v, "011010", "case 37 sfixed hex with point");
    -- case 38: from_hex_string("6.8", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped (alias from_hex_string)
    c38_r := from_hex_string("6.8", 3, -2);
    c38_v(5) := c38_r(3); c38_v(4) := c38_r(2); c38_v(3) := c38_r(1); c38_v(2) := c38_r(0); c38_v(1) := c38_r(-1); c38_v(0) := c38_r(-2);
    chkv(c38_v, "011010", "case 38 sfixed from_hex_string alias");
    -- case 39: from_hstring("1A", 7, 0) = "00011010" (sfixed(7 downto 0))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c39_r := from_hstring("1A", 7, 0);
    c39_v(7) := c39_r(7); c39_v(6) := c39_r(6); c39_v(5) := c39_r(5); c39_v(4) := c39_r(4); c39_v(3) := c39_r(3); c39_v(2) := c39_r(2); c39_v(1) := c39_r(1); c39_v(0) := c39_r(0);
    chkv(c39_v, "00011010", "case 39 sfixed hex no point");
    -- case 40: from_hstring("X.8", 3, -2) = "UUUUUU" (sfixed(3 downto -2)); verified on xsim against the vendored body
    -- sfixed HREAD :5835-5865: VALUE := all 'U' first; the sign check needs slv(VALUE'high-lbv) = '0' or '1', here 'X' -> GOOD false,
    -- VALUE stays all 'U'; from_hstring :6190-6207 reports "Bad string" (severity error) and returns it
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; Char2QuadBits 'X' -> XXXX
    c40_r := from_hstring("X.8", 3, -2);
    c40_v(5) := c40_r(3); c40_v(4) := c40_r(2); c40_v(3) := c40_r(1); c40_v(2) := c40_r(0); c40_v(1) := c40_r(-1); c40_v(0) := c40_r(-2);
    chkv(c40_v, "UUUUUU", "case 40 sfixed hex metavalue");
    -- case 41: from_ostring("06.4", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped
    c41_r := from_ostring("06.4", 3, -2);
    c41_v(5) := c41_r(3); c41_v(4) := c41_r(2); c41_v(3) := c41_r(1); c41_v(2) := c41_r(0); c41_v(1) := c41_r(-1); c41_v(0) := c41_r(-2);
    chkv(c41_v, "011010", "case 41 sfixed octal with point");
    -- case 42: from_octal_string("06.4", 3, -2) = "011010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped (alias from_octal_string)
    c42_r := from_octal_string("06.4", 3, -2);
    c42_v(5) := c42_r(3); c42_v(4) := c42_r(2); c42_v(3) := c42_r(1); c42_v(2) := c42_r(0); c42_v(1) := c42_r(-1); c42_v(0) := c42_r(-2);
    chkv(c42_v, "011010", "case 42 sfixed from_octal_string alias");
    -- case 43: from_hstring("6.8", c43_s) = "011010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; size_res form :6226-6232 / :6368-6376
    c43_r := from_hstring("6.8", c43_s);
    c43_v(5) := c43_r(3); c43_v(4) := c43_r(2); c43_v(3) := c43_r(1); c43_v(2) := c43_r(0); c43_v(1) := c43_r(-1); c43_v(0) := c43_r(-2);
    chkv(c43_v, "011010", "case 43 sfixed hstring size_res form");
    -- case 44: from_ostring("06.4", c44_s) = "011010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped; size_res form :6218-6224 / :6358-6366
    c44_r := from_ostring("06.4", c44_s);
    c44_v(5) := c44_r(3); c44_v(4) := c44_r(2); c44_v(3) := c44_r(1); c44_v(2) := c44_r(0); c44_v(1) := c44_r(-1); c44_v(0) := c44_r(-2);
    chkv(c44_v, "011010", "case 44 sfixed ostring size_res form");
    -- case 45: from_hstring("E.8", 3, -2) = "111010" (sfixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; sign bits of the extra bits agree (:5806-5810)
    c45_r := from_hstring("E.8", 3, -2);
    c45_v(5) := c45_r(3); c45_v(4) := c45_r(2); c45_v(3) := c45_r(1); c45_v(2) := c45_r(0); c45_v(1) := c45_r(-1); c45_v(0) := c45_r(-2);
    chkv(c45_v, "111010", "case 45 sfixed hex negative");
    -- case 46: from_ostring("76.4", 3, -2) = "111010" (sfixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped; "76.4" = 111110.100 sign extension of -1.5
    c46_r := from_ostring("76.4", 3, -2);
    c46_v(5) := c46_r(3); c46_v(4) := c46_r(2); c46_v(3) := c46_r(1); c46_v(2) := c46_r(0); c46_v(1) := c46_r(-1); c46_v(0) := c46_r(-2);
    chkv(c46_v, "111010", "case 46 sfixed octal negative");
    -- case 47: sfixed from_string("1110", 3, 0) = -2 is less than 0
    -- body :6152-6169 from_string(..., left, right) return UNRESOLVED_sfixed, whose "<" (:2271-2298) compares signed values: -2 < 0 is TRUE
    c47_q := (from_string("1110", 3, 0) < c47_z);
    chk(c47_q, true, "case 47 sfixed from_string(1110) < 0");
    -- case 48: sfixed resize(from_string("1110", 3, 0), 5, 0) = "111110"
    -- body :6152-6169 from_string returns sfixed -2; resize (:3395-3490, "sign extend" branch) gives 111110
    c48_r := resize(from_string("1110", 3, 0), 5, 0);
    c48_v(5) := c48_r(5); c48_v(4) := c48_r(4); c48_v(3) := c48_r(3); c48_v(2) := c48_r(2); c48_v(1) := c48_r(1); c48_v(0) := c48_r(0);
    chkv(c48_v, "111110", "case 48 sfixed resize(from_string(1110), 5, 0)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_fixed_null_truncation_reports_20261128 ====
-- IEEE 1076-2019 G.4 (fixed_generic_pkg body): a matching relational
-- operator with a null operand warns "null detected, returning X" and
-- returns 'X'; IS_X of a null array is FALSE (no element is a metavalue,
-- 16.7); TO_UFIXED and TO_SFIXED of a REAL or INTEGER beyond the result
-- range warn "vector truncated" and saturate (fixed_saturate, the
-- default). The warnings are listed in the .expected-errors file beside
-- this fixture. Vivado xsim 2025.2.1 prints the same values and warnings.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity vhdl_fixed_null_truncation_reports_20261128 is
end entity;

architecture sim of vhdl_fixed_null_truncation_reports_20261128 is
begin
  process
    variable a : ufixed(3 downto 0) := "0101";
    variable n : ufixed(-1 downto 0);
    variable sn : sfixed(-1 downto 0);
    variable sa : sfixed(3 downto 0) := "0101";
    variable z : std_logic_vector(1 to 0);
    variable u : ufixed(3 downto -2);
    variable s : sfixed(3 downto -2);
    variable r : real := 20.0;
    variable i : natural := 20;
  begin
    assert (a ?= n) = 'X' report "FAIL: a ?= null" severity failure;
    assert (n ?/= a) = 'X' report "FAIL: null ?/= a" severity failure;
    assert (sa ?< sn) = 'X' report "FAIL: sa ?< null" severity failure;
    assert not is_x(n) report "FAIL: is_x(null ufixed)" severity failure;
    assert not is_x(sn) report "FAIL: is_x(null sfixed)" severity failure;
    assert not is_x(z) report "FAIL: is_x(null slv)" severity failure;
    u := to_ufixed(20.0, 3, -2);
    assert to_string(u) = "1111.11" report "FAIL: to_ufixed(20.0)" severity failure;
    u := to_ufixed(r, u);
    assert to_string(u) = "1111.11" report "FAIL: to_ufixed(r, u)" severity failure;
    s := to_sfixed(20.0, 3, -2);
    assert to_string(s) = "0111.11" report "FAIL: to_sfixed(20.0)" severity failure;
    s := to_sfixed(-r, s);
    assert to_string(s) = "1000.00" report "FAIL: to_sfixed(-r, s)" severity failure;
    u := to_ufixed(i, 3, -2);
    assert to_string(u) = "1111.11" report "FAIL: to_ufixed(i)" severity failure;
    -- The operator converts its REAL operand to ufixed(a'range) first.
    assert to_string(a + r) = "10100.0" report "FAIL: a + r" severity failure;
    u := to_ufixed(2.3, 3, -2);
    assert to_string(u) = "0010.01" report "FAIL: to_ufixed(2.3)" severity failure;
    report "u=" & to_string(u) & " s=" & to_string(s);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e2_audit_float_13 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- natives that fsim lowers only for locally static operands (calls built from
-- to_float(INTEGER, 8, 23), zerofp/neg_zerofp/nanfp/qnanfp/pos_inffp/neg_inffp(8, 23),
-- add/subtract/multiply/divide): sqrt :1752, finite :4905, isnan :4919,
-- unordered :4888, is_negative :1825, to_slv :404, to_integer :3155 and the
-- named add/subtract/multiply/divide with special operands, against the package
-- body (float_generic_pkg-body.vhdl, ":<line>").
-- (part 1 of 2)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_13 is
end entity e2_audit_float_13;

architecture t of e2_audit_float_13 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
    variable bs : std_logic_vector(31 downto 0);
  begin
    -- ==== sqrt :1752-1823 (class cases :1773-1789; qnanfp for NaN and negative operands) ====
    -- sqrt(to_float(4, 8, 23))
    -- Newton iteration on 1.0*2**2 converges to 1.0 (+exponent 1) -> 2.0
    z := sqrt(to_float(4, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float13: sqrt(to_float(4, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- sqrt(to_float(9, 8, 23))
    -- 9 = 2.25*2**2 odd exponent -> sqrt(2.25)=1.5 -> 3.0
    z := sqrt(to_float(9, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float13: sqrt(to_float(9, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- sqrt(to_float(1, 8, 23))
    -- Newton fixed point 1.0
    z := sqrt(to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float13: sqrt(to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- sqrt(to_float(16, 8, 23))
    -- 4.0
    z := sqrt(to_float(16, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40800000" report "float13: sqrt(to_float(16, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40800000";
    -- sqrt(divide(to_float(1, 8, 23), to_float(4, 8, 23)))
    -- sqrt(0.25) = 0.5
    z := sqrt(divide(to_float(1, 8, 23), to_float(4, 8, 23)));
    b := std_ulogic_vector(z);
    assert b = x"3F000000" report "float13: sqrt(divide(to_float(1, 8, 23), to_float(4, 8, 23))) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F000000";
    -- sqrt(zerofp(8, 23))
    -- pos_zero -> zerofp (:1784-1786)
    z := sqrt(zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float13: sqrt(zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sqrt(neg_zerofp(8, 23))
    -- neg_zero -> neg_zerofp (:1787-1789)
    z := sqrt(neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: sqrt(neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- sqrt(pos_inffp(8, 23))
    -- pos_inf -> pos_inffp (:1781-1783)
    z := sqrt(pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: sqrt(pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- sqrt(neg_inffp(8, 23))
    -- neg_inf -> qnanfp (:1775-1780)
    z := sqrt(neg_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(neg_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt(nanfp(8, 23))
    -- nan -> qnanfp
    z := sqrt(nanfp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(nanfp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt(qnanfp(8, 23))
    -- quiet_nan -> qnanfp
    z := sqrt(qnanfp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(qnanfp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt(to_float(-4, 8, 23))
    -- neg_normal -> qnanfp (:1775-1780)
    z := sqrt(to_float(-4, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: sqrt(to_float(-4, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== named add/subtract/multiply/divide with static operands (same body as the operators) ====
    -- add(pos_inffp(8, 23), neg_inffp(8, 23))
    -- inf + -inf -> qnanfp (:757-763)
    z := add(pos_inffp(8, 23), neg_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: add(pos_inffp(8, 23), neg_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add(pos_inffp(8, 23), to_float(1, 8, 23))
    -- inf + x -> pos_inffp
    z := add(pos_inffp(8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: add(pos_inffp(8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- add(neg_zerofp(8, 23), neg_zerofp(8, 23))
    -- -0 + -0 -> -0 (:770-772)
    z := add(neg_zerofp(8, 23), neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: add(neg_zerofp(8, 23), neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- add(zerofp(8, 23), neg_zerofp(8, 23))
    -- +0 + -0 -> +0 (:857)
    z := add(zerofp(8, 23), neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float13: add(zerofp(8, 23), neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- add(nanfp(8, 23), to_float(1, 8, 23))
    -- nan operand -> qnanfp (:757-763)
    z := add(nanfp(8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: add(nanfp(8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add(to_float(16777216, 8, 23), to_float(1, 8, 23))
    -- 2**24 + 1: tie, fract_in 0 -> even
    z := add(to_float(16777216, 8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float13: add(to_float(16777216, 8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- add(to_float(16777216, 8, 23), to_float(3, 8, 23))
    -- 2**24 + 3: tie, fract_in 1 -> up (2**24+4)
    z := add(to_float(16777216, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float13: add(to_float(16777216, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- subtract(to_float(5, 8, 23), to_float(3, 8, 23))
    -- 2.0
    z := subtract(to_float(5, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float13: subtract(to_float(5, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- subtract(zerofp(8, 23), zerofp(8, 23))
    -- add(+0, -0) -> +0
    z := subtract(zerofp(8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float13: subtract(zerofp(8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- subtract(pos_inffp(8, 23), pos_inffp(8, 23))
    -- add(inf, -inf) -> qnanfp
    z := subtract(pos_inffp(8, 23), pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: subtract(pos_inffp(8, 23), pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- multiply(pos_inffp(8, 23), zerofp(8, 23))
    -- inf*0 -> qnanfp (:930-936)
    z := multiply(pos_inffp(8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: multiply(pos_inffp(8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- multiply(to_float(0, 8, 23), to_float(-5, 8, 23))
    -- 0 * -5 -> -0 (sign l xor r)
    z := multiply(to_float(0, 8, 23), to_float(-5, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: multiply(to_float(0, 8, 23), to_float(-5, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- multiply(neg_inffp(8, 23), to_float(-2, 8, 23))
    -- -inf * -2 -> +inf (:937-943)
    z := multiply(neg_inffp(8, 23), to_float(-2, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: multiply(neg_inffp(8, 23), to_float(-2, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- multiply(to_float(3, 8, 23), to_float(-7, 8, 23))
    -- -21.0
    z := multiply(to_float(3, 8, 23), to_float(-7, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"C1A80000" report "float13: multiply(to_float(3, 8, 23), to_float(-7, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"C1A80000";
    -- divide(zerofp(8, 23), zerofp(8, 23))
    -- 0/0 -> qnanfp (:1178-1183)
    z := divide(zerofp(8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: divide(zerofp(8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- divide(to_float(1, 8, 23), zerofp(8, 23))
    -- 1/0 -> +inf (:1185-1193, report severity error)
    z := divide(to_float(1, 8, 23), zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float13: divide(to_float(1, 8, 23), zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- divide(to_float(1, 8, 23), neg_zerofp(8, 23))
    -- 1/-0 -> -inf
    z := divide(to_float(1, 8, 23), neg_zerofp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float13: divide(to_float(1, 8, 23), neg_zerofp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- divide(pos_inffp(8, 23), pos_inffp(8, 23))
    -- inf/inf -> qnanfp (:1166-1171)
    z := divide(pos_inffp(8, 23), pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: divide(pos_inffp(8, 23), pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- divide(to_float(1, 8, 23), to_float(3, 8, 23))
    -- RNE of 1/3
    z := divide(to_float(1, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"3EAAAAAB" report "float13: divide(to_float(1, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"3EAAAAAB";
    -- divide(to_float(10, 8, 23), to_float(3, 8, 23))
    -- RNE of 10/3
    z := divide(to_float(10, 8, 23), to_float(3, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"40555555" report "float13: divide(to_float(10, 8, 23), to_float(3, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"40555555";
    -- divide(to_float(-5, 8, 23), pos_inffp(8, 23))
    -- -5/inf -> -0 (:1172-1177)
    z := divide(to_float(-5, 8, 23), pos_inffp(8, 23));
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float13: divide(to_float(-5, 8, 23), pos_inffp(8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- divide(nanfp(8, 23), to_float(1, 8, 23))
    -- nan/x -> qnanfp (:1198-1201)
    z := divide(nanfp(8, 23), to_float(1, 8, 23));
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float13: divide(nanfp(8, 23), to_float(1, 8, 23)) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== finite :4905-4916 (the body returns true only for pos_inf and neg_inf) ====
    -- finite(to_float(3, 8, 23))
    -- pos_normal -> false
    bl := finite(to_float(3, 8, 23));
    assert bl = false report "float13: finite(to_float(3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite(to_float(-3, 8, 23))
    -- neg_normal -> false
    bl := finite(to_float(-3, 8, 23));
    assert bl = false report "float13: finite(to_float(-3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite(pos_inffp(8, 23))
    -- pos_inf -> true
    bl := finite(pos_inffp(8, 23));
    assert bl = true report "float13: finite(pos_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite(neg_inffp(8, 23))
    -- neg_inf -> true
    bl := finite(neg_inffp(8, 23));
    assert bl = true report "float13: finite(neg_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite(zerofp(8, 23))
    -- pos_zero -> false
    bl := finite(zerofp(8, 23));
    assert bl = false report "float13: finite(zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite(nanfp(8, 23))
    -- nan -> false
    bl := finite(nanfp(8, 23));
    assert bl = false report "float13: finite(nanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== isnan :4919-4932 ====
    -- isnan(nanfp(8, 23))
    -- nan -> true
    bl := isnan(nanfp(8, 23));
    assert bl = true report "float13: isnan(nanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan(qnanfp(8, 23))
    -- quiet_nan -> true
    bl := isnan(qnanfp(8, 23));
    assert bl = true report "float13: isnan(qnanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan(pos_inffp(8, 23))
    -- pos_inf -> false
    bl := isnan(pos_inffp(8, 23));
    assert bl = false report "float13: isnan(pos_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- isnan(to_float(3, 8, 23))
    -- normal -> false
    bl := isnan(to_float(3, 8, 23));
    assert bl = false report "float13: isnan(to_float(3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- isnan(zerofp(8, 23))
    -- zero -> false
    bl := isnan(zerofp(8, 23));
    assert bl = false report "float13: isnan(zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== unordered :4888-4902 ====
    -- unordered(nanfp(8, 23), to_float(1, 8, 23))
    -- nan operand
    bl := unordered(nanfp(8, 23), to_float(1, 8, 23));
    assert bl = true report "float13: unordered(nanfp(8, 23), to_float(1, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- unordered(to_float(1, 8, 23), qnanfp(8, 23))
    -- quiet_nan operand
    bl := unordered(to_float(1, 8, 23), qnanfp(8, 23));
    assert bl = true report "float13: unordered(to_float(1, 8, 23), qnanfp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- unordered(to_float(1, 8, 23), to_float(2, 8, 23))
    -- ordered
    bl := unordered(to_float(1, 8, 23), to_float(2, 8, 23));
    assert bl = false report "float13: unordered(to_float(1, 8, 23), to_float(2, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered(pos_inffp(8, 23), to_float(1, 8, 23))
    -- infinity is ordered
    bl := unordered(pos_inffp(8, 23), to_float(1, 8, 23));
    assert bl = false report "float13: unordered(pos_inffp(8, 23), to_float(1, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered(zerofp(8, 23), neg_zerofp(8, 23))
    -- zeros are ordered
    bl := unordered(zerofp(8, 23), neg_zerofp(8, 23));
    assert bl = false report "float13: unordered(zerofp(8, 23), neg_zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== is_negative :1825-1829 (sign bit; -0 counts as negative) ====
    -- is_negative(neg_zerofp(8, 23))
    -- sign bit set
    bl := is_negative(neg_zerofp(8, 23));
    assert bl = true report "float13: is_negative(neg_zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative(zerofp(8, 23))
    -- sign bit clear
    bl := is_negative(zerofp(8, 23));
    assert bl = false report "float13: is_negative(zerofp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- is_negative(to_float(-3, 8, 23))
    -- -3
    bl := is_negative(to_float(-3, 8, 23));
    assert bl = true report "float13: is_negative(to_float(-3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative(neg_inffp(8, 23))
    -- -inf
    bl := is_negative(neg_inffp(8, 23));
    assert bl = true report "float13: is_negative(neg_inffp(8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative(to_float(3, 8, 23))
    -- 3
    bl := is_negative(to_float(3, 8, 23));
    assert bl = false report "float13: is_negative(to_float(3, 8, 23)) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== to_slv :404-407 ====
    -- to_slv(to_float(1, 8, 23))
    -- bits of 1.0
    bs := to_slv(to_float(1, 8, 23));
    assert bs = x"3F800000" report "float13: to_slv(to_float(1, 8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"3F800000";
    -- to_slv(to_float(-2, 8, 23))
    -- bits of -2.0
    bs := to_slv(to_float(-2, 8, 23));
    assert bs = x"C0000000" report "float13: to_slv(to_float(-2, 8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"C0000000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_3 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native "+", "-", "*", "/" (add, subtract, multiply, divide) with run-time
-- operands against the package body (float_generic_pkg-body.vhdl, ":<line>"):
-- ordinary values, rounding ties, zeros, infinities, NaN results (the body's
-- qnanfp pattern 7F800001), denormals, overflow, mixed REAL/INTEGER operands and
-- metavalues. Operands are bit-string literals; the expected result of
-- ordinary values is the exact result rounded to nearest-even through the
-- guard/sticky algorithm of normalize :411-496 and check_round :197-233.
-- (part 2 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_3 is
end entity e2_audit_float_3;

architecture t of e2_audit_float_3 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- mul -max*2
    -- overflow -> -inf
    x := x"FF7FFFFF";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: mul -max*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- mul mind*2
    -- denormal operand, shifty=23: rexpon=-127+0-23+1=-149, product bit 26 -> denormal branch shiftr=22 -> 00000002
    x := x"00000001";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float3: mul mind*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- mul mind*0.5
    -- rexpon=-151: denormal branch shiftr=24; remainder 100, fract_in 0, sticky 0 -> tie to even -> 00000000
    x := x"00000001";
    y := x"3F000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float3: mul mind*0.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- mul mind*1.5
    -- rexpon=-150, shiftr=23; remainder 100, fract_in 1 -> round up -> 00000002
    x := x"00000001";
    y := x"3FC00000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float3: mul mind*1.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- mul 0.1f*0.2f
    -- product 13421773**2*2**-53 rounded by the guard algorithm (RNE) -> 3CA3D70B
    x := x"3DCCCCCD";
    y := x"3E4CCCCD";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"3CA3D70B" report "float3: mul 0.1f*0.2f got " & to_hstring(b) severity error;
    ok := ok and b = x"3CA3D70B";
    -- mul 1.5*1.5
    -- -> 2.25
    x := x"3FC00000";
    y := x"3FC00000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"40100000" report "float3: mul 1.5*1.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"40100000";
    -- ==== divide (/) :1129-1276 ====
    -- div 6/3
    -- exact -> 2.0
    x := x"40C00000";
    y := x"40400000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float3: div 6/3 got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- div 1/3
    -- quotient 1.0101..b*2**-2: dropped bits 1010.. > half -> round up -> 3EAAAAAB
    x := x"3F800000";
    y := x"40400000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"3EAAAAAB" report "float3: div 1/3 got " & to_hstring(b) severity error;
    ok := ok and b = x"3EAAAAAB";
    -- div 1/0
    -- divide by zero: report severity error (:1185-1187), result +inf with sign l xor r (:1189-1193)
    x := x"3F800000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float3: div 1/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- div -1/0
    -- -> -inf
    x := x"BF800000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: div -1/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- div 1/-0
    -- sign l xor r -> -inf
    x := x"3F800000";
    y := x"80000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: div 1/-0 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- div 0/0
    -- 0/0 -> qnanfp (:1178-1183) -> 7F800001
    x := x"00000000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div 0/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div inf/inf
    -- inf/inf -> qnanfp (:1166-1171) -> 7F800001
    x := x"7F800000";
    y := x"7F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div inf/inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div 5/inf
    -- x/inf = 0 with sign l xor r (:1172-1177) -> +0
    x := x"40A00000";
    y := x"7F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float3: div 5/inf got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- div -5/inf
    -- -> -0
    x := x"C0A00000";
    y := x"7F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float3: div -5/inf got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- div inf/5
    -- inf/x = inf (:1202-1206)
    x := x"7F800000";
    y := x"40A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float3: div inf/5 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- div inf/-5
    -- -> -inf
    x := x"7F800000";
    y := x"C0A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float3: div inf/-5 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- div 0/5
    -- 0/x = 0 (:1207-1211)
    x := x"00000000";
    y := x"40A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float3: div 0/5 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- div -0/5
    -- -> -0
    x := x"80000000";
    y := x"40A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float3: div -0/5 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- div 0/-5
    -- -> -0
    x := x"00000000";
    y := x"C0A00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float3: div 0/-5 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- div NaN/1
    -- lfptype nan -> qnanfp (:1198-1201)
    x := x"7FC00000";
    y := x"3F800000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div NaN/1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div 1/NaN
    -- rfptype nan -> qnanfp (:1162-1165)
    x := x"3F800000";
    y := x"7FC00000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div 1/NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div NaN/0
    -- rfptype zero and lfptype nan -> qnanfp (:1178-1183)
    x := x"7FC00000";
    y := x"00000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float3: div NaN/0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- div max/0.5
    -- overflow -> +inf
    x := x"7F7FFFFF";
    y := x"3F000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float3: div max/0.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- div minnorm/2
    -- 2**-126/2 = 2**-127: rexpon=-129, shiftr 2 -> denormal 00400000
    x := x"00800000";
    y := x"40000000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"00400000" report "float3: div minnorm/2 got " & to_hstring(b) severity error;
    ok := ok and b = x"00400000";
    -- div 10/3
    -- RNE of 10/3 -> 40555555
    x := x"41200000";
    y := x"40400000";
    z := x / y;
    b := std_ulogic_vector(z);
    assert b = x"40555555" report "float3: div 10/3 got " & to_hstring(b) severity error;
    ok := ok and b = x"40555555";
    -- ==== mixed REAL / INTEGER operands :3752-3857 (add(l, to_float(r, l'high, -l'low)) etc.) ====
    -- x+1
    -- 3.0 + 1 -> 4.0
    x := x"40400000";
    z := x + 1;
    b := std_ulogic_vector(z);
    assert b = x"40800000" report "float3: x+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"40800000";
    -- 1+x
    -- -> 4.0
    x := x"40400000";
    z := 1 + x;
    b := std_ulogic_vector(z);
    assert b = x"40800000" report "float3: 1+x got " & to_hstring(b) severity error;
    ok := ok and b = x"40800000";
    -- x*2.5
    -- -> 7.5
    x := x"40400000";
    z := x * 2.5;
    b := std_ulogic_vector(z);
    assert b = x"40F00000" report "float3: x*2.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"40F00000";
    -- x/4
    -- -> 0.75
    x := x"40400000";
    z := x / 4;
    b := std_ulogic_vector(z);
    assert b = x"3F400000" report "float3: x/4 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F400000";
    -- x-0.5
    -- -> 2.5
    x := x"40400000";
    z := x - 0.5;
    b := std_ulogic_vector(z);
    assert b = x"40200000" report "float3: x-0.5 got " & to_hstring(b) severity error;
    ok := ok and b = x"40200000";
    -- 10/x
    -- RNE of 10/3 -> 40555555
    x := x"40400000";
    z := 10 / x;
    b := std_ulogic_vector(z);
    assert b = x"40555555" report "float3: 10/x got " & to_hstring(b) severity error;
    ok := ok and b = x"40555555";
    -- 0.1+x
    -- to_float(0.1)=3DCCCCCD + 3.0 -> RNE of exact sum -> 40466666
    x := x"40400000";
    z := 0.1 + x;
    b := std_ulogic_vector(z);
    assert b = x"40466666" report "float3: 0.1+x got " & to_hstring(b) severity error;
    ok := ok and b = x"40466666";
    -- ==== metavalues ====
    -- any bit outside 0/1/L/H makes to_01(x,'X') return all 'X', Classfp isx, and add/multiply/divide return all 'X' (:755, :924, :1161, :1197)
    -- add with 'X' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'X';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: add with 'X' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- mul with 'X' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'X';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: mul with 'X' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- div with 'X' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'X';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: div with 'X' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- add with 'U' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'U';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: add with 'U' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- mul with 'U' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'U';
    y := x"40000000";
    z := m * y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: mul with 'U' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- div with 'U' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'U';
    y := x"40000000";
    z := m / y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: div with 'U' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    -- add with 'Z' bit, left operand
    -- result is all 'X'
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"40000000";
    z := m + y;
    b := std_ulogic_vector(z);
    assert b = (31 downto 0 => 'X') report "float3: add with 'Z' bit, left operand got " & to_string(b) severity error;
    ok := ok and b = (31 downto 0 => 'X');
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== m44_numeric_zero_divisor ====
-- IEEE 1076-2008 16.8.5 and G.2: "/" and "rem" of IEEE.NUMERIC_STD by a
-- zero UNSIGNED divisor longer than the dividend. The body's DIVMOD reports
-- "DIV, MOD, or REM by zero" (severity error), then one "internal error in
-- the division algorithm" (severity error) per '1' element of the dividend,
-- and returns a quotient of '1' elements and the dividend as the remainder;
-- with operands sized by a subprogram argument and with static operands.
-- The reports are listed in m44_numeric_zero_divisor.expected-errors.
-- The body is normative (G.2); Vivado xsim 2025.2.1's built-in package
-- instead stops at the first division with a severity failure "DIV, MOD,
-- or REM by zero", so only that report is confirmed there.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_numeric_zero_divisor is
end entity m44_numeric_zero_divisor;

architecture t of m44_numeric_zero_divisor is
begin
  process
    variable failures : natural := 0;

    procedure check(name : string; got, expected : integer) is
    begin
      if got /= expected then
        report name & " = " & integer'image(got) & ", expected "
          & integer'image(expected) severity error;
        failures := failures + 1;
      end if;
    end procedure;

    procedure sized(n : natural) is
      variable a : unsigned(n - 1 downto 0) := to_unsigned(5, n);
      variable z : unsigned(n + 1 downto 0) := (others => '0');
      variable q : unsigned(n - 1 downto 0);
      variable r : unsigned(n + 1 downto 0);
    begin
      q := a / z;
      check("sized a/z", to_integer(q), 2 ** n - 1);
      r := a rem z;
      check("sized a rem z", to_integer(r), 5);
    end procedure;

    variable sa : unsigned(3 downto 0) := "0101";
    variable sz : unsigned(5 downto 0) := (others => '0');
    variable sq : unsigned(3 downto 0);
    variable sr : unsigned(5 downto 0);
  begin
    sized(4);
    sq := sa / sz;
    check("static sa/sz", to_integer(sq), 15);
    sr := sa rem sz;
    check("static sa rem sz", to_integer(sr), 5);
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;


-- ==== be_vhdl_psl_next_at_run_end ====
-- IEEE 1850-2010 4.4.5, 6.2.1.3: on a run that ends before the cycle a
-- `next` operator needs, the weak forms (`next`, `next_a`, `next_e`) hold
-- and the strong forms (`next!`, `next_e!`) fail. F-BE-07: since the
-- per-cycle attempts of `assert always p` (m45 F-K-V176) an attempt of p
-- still pending at the end failed whatever its operators' strength (A1 and
-- A4 failed). Sampled at the rising edges of clk (5, 15, 25 ns; the run
-- ends at 26 ns): req is '1' at 15 ns, grant at 25 ns, last at 25 ns, the
-- final sample. A1, A3, A4 hold; A2 and A5 fail at the end
-- (expected-errors). The sampled values were checked on Vivado xsim
-- 2025.2.1 with the equivalent clocked VHDL process (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity be_vhdl_psl_next_at_run_end is
end entity;

architecture a of be_vhdl_psl_next_at_run_end is
  signal clk, req, grant, last : std_logic := '0';
  default clock is rising_edge(clk);
begin
  clk <= not clk after 5 ns;
  stimulus : process is
  begin
    wait until rising_edge(clk);
    req <= '1';
    wait until rising_edge(clk);
    req <= '0';
    last <= '1';
    wait until rising_edge(clk);
    wait for 1 ns;
    report "PASS";
    std.env.finish;
  end process;
  arbiter : process is
  begin
    wait until rising_edge(clk);
    grant <= req;
  end process;
  A1 : assert always (last -> next[1](grant)) report "A1 failed";
  A2 : assert always (last -> next![1](grant)) report "A2 failed";
  A3 : assert always (req -> next[1](grant)) report "A3 failed";
  A4 : assert always (last -> next_a[1 to 2](grant)) report "A4 failed";
  A5 : assert always (last -> next_e![1 to 2](grant)) report "A5 failed";
end architecture;


-- ==== be_vhdl_psl_sere_at_run_end ====
-- IEEE 1850-2010 4.4.5, 6.1.2, 6.2.1.1: a SERE whose match the end of the
-- run cuts off holds in its weak form and fails in its strong form `{r}!`;
-- an antecedent the run cuts off adds no obligation, and `never {r}` holds
-- where the run cuts r off. F-BE-10: W1 and W2 failed (pre-existing, m44
-- too). Sampled at the rising edges of clk (5, 15 ns; the run ends at
-- 16 ns): a is '1' at 15 ns, b is never '1'. W1-W4 hold; S1 fails at the
-- end (expected-errors). The sampled values were checked on Vivado xsim
-- 2025.2.1 with the equivalent clocked VHDL process (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity be_vhdl_psl_sere_at_run_end is
end entity;

architecture a of be_vhdl_psl_sere_at_run_end is
  signal clk, a, b : std_logic := '0';
  default clock is rising_edge(clk);
begin
  clk <= not clk after 5 ns;
  stimulus : process is
  begin
    wait until rising_edge(clk);
    a <= '1';
    wait until rising_edge(clk);
    wait for 1 ns;
    report "PASS";
    std.env.finish;
  end process;
  W1 : assert always (a -> {a; b}) report "W1 failed";
  W2 : assert always ({a} |=> {b; b}) report "W2 failed";
  W3 : assert always ({a; a} |-> b) report "W3 failed";
  W4 : assert never {a; not b} report "W4 failed";
  S1 : assert always (a -> {a; b}!) report "S1 failed";
end architecture;


-- ==== m44_psl_typed_leaves ====
-- IEEE 1850-2010 5.1.2, 5.2.3 (IEEE 1076-2019 9.2.9, 12.5): each maximal
-- HDL Boolean of a PSL property is a VHDL condition of the unit, typed like
-- any expression: overload resolution picks the visible "=" (a user "=" of
-- a user type too), std_ulogic "=" is the predefined enumeration equality
-- ('X' = 'X' is TRUE, 'H' = '1' is FALSE), integers, vectors and function
-- calls have their VHDL values. prev(e) is the value of e at the previous
-- tick of the directive's clock, its initial value before the first one
-- (5.2.3.1); stable(e) is prev(e) = e, rose(e) and fell(e) compare prev(e)
-- and e with '0' and '1' (5.2.3.3-5.2.3.5). countones() counts the bits
-- that are '1', onehot() needs exactly one, isunknown() is TRUE when a bit
-- is neither '0' nor '1' ('H' is an unknown value, 1850 3.1) (5.2.3.7,
-- 5.2.3.8, 5.2.3.11). A failing directive with a report clause shows its
-- String, a VHDL STRING expression evaluated at the failing tick, as the
-- whole message at severity error (1850 7.1.1). The leaf values at each
-- tick were checked on Vivado xsim 2025.2.1 with the equivalent clocked
-- VHDL assertions (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

package m44_psl_typed_leaves_pkg is
  type level is (low, mid, high);
  -- Two levels are equal when both are high or neither is.
  function "=" (l, r : level) return boolean;
end package;

package body m44_psl_typed_leaves_pkg is
  function "=" (l, r : level) return boolean is
  begin
    return (level'pos(l) = 2) = (level'pos(r) = 2);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.m44_psl_typed_leaves_pkg.all;

entity m44_psl_typed_leaves is
end entity;

architecture a of m44_psl_typed_leaves is
  signal clk : bit := '0';
  signal x, y : std_ulogic := 'X';
  signal h : std_ulogic := 'H';
  signal r : std_ulogic := '0';
  signal p, q : level := low;
  signal n : integer := 0;
  signal v : std_logic_vector(3 downto 0) := "1H01";
  signal w : std_logic_vector(3 downto 0) := "0100";

  function even(k : integer) return boolean is
  begin
    return k mod 2 = 0;
  end function;
  -- psl default clock is rising_edge(clk);
begin
  -- psl metavalue_equal : assert always (x = y);
  -- psl weak_high : assert always (h /= '1');
  -- psl user_equal : assert always (p = q);
  -- psl increment : assert always (n > 0 -> n = prev(n) + 1);
  -- psl changing : assert always (n > 0 -> not stable(n));
  -- psl constant_vector : assert always stable(v);
  -- psl vector_differs : assert always (v /= w);
  -- psl ones : assert always (countones(v) = 2);
  -- psl one_hot : assert always onehot(w);
  -- psl unknown_bits : assert always isunknown(v);
  -- psl known_bits : assert always not isunknown(w);
  -- psl rising : assert always (rose(r) -> n = 2);
  -- psl falling : assert always (fell(r) -> n = 3);
  -- psl limit : assert always (n < 2) report "limit n=" & to_string(n);
  -- psl call : assert always even(n) report "call n=" & to_string(n);
  process
  begin
    q <= mid;
    for i in 1 to 4 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      n <= n + 1;
      if i = 2 then
        r <= '1';
      elsif i = 3 then
        r <= '0';
      end if;
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m44_psl_vunit_binding ====
-- IEEE 1850-2010 7.2, 7.2.1, 9.2: a verification unit bound to an entity
-- (`vunit v (e)`) applies to every instance of the entity, whatever its
-- architecture, and references the names visible in the entity (its
-- generic `tag`, ports `req` and `go`); one bound to an entity and
-- architecture (`vunit v (e(a))`) applies to the instances of that
-- architecture and also references its names (`ack`). A directive of an
-- entity statement part applies to every instance of the entity (IEEE
-- 1076-2019 3.2.4). Here the entity directive fails in instance u2 at the
-- second tick and the entity-bound directive in both instances at the
-- third; the directive bound to a2 holds there (it would fail in a1). The
-- values were checked on Vivado xsim 2025.2.1 with the equivalent clocked
-- VHDL assertions (xsim has no VHDL PSL).
entity m44_psl_vunit_dut is
  generic (tag : string);
  port (clk, req, go : in bit);
  -- psl default clock is rising_edge(clk);
begin
  -- psl entity_check : assert always (req = '1' -> go = '1') report "entity_check failed";
end entity;

architecture a1 of m44_psl_vunit_dut is
  signal busy, ack : bit := '0';
begin
  busy <= req;
  process (clk)
  begin
    if clk'event and clk = '1' then
      ack <= busy;
    end if;
  end process;
end architecture;

architecture a2 of m44_psl_vunit_dut is
  signal busy, ack : bit := '0';
begin
  busy <= req;
end architecture;

-- psl vunit all_architectures (m44_psl_vunit_dut) {
-- psl   default clock is rising_edge(clk);
-- psl   followed : assert always (req -> next go) report "go missing in " & tag;
-- psl }

-- psl vunit second_architecture (m44_psl_vunit_dut(a2)) {
-- psl   default clock is rising_edge(clk);
-- psl   quiet : assert always (ack = '0') report "quiet failed in " & tag;
-- psl }

entity m44_psl_vunit_binding is
end entity;

architecture a of m44_psl_vunit_binding is
  signal clk, req1, req2, go1, go2 : bit := '0';
begin
  u1 : entity work.m44_psl_vunit_dut(a1) generic map ("a1") port map (clk, req1, go1);
  u2 : entity work.m44_psl_vunit_dut(a2) generic map ("a2") port map (clk, req2, go2);
  process
  begin
    for i in 1 to 4 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      if i = 1 then
        req1 <= '1';
        req2 <= '1';
        go1 <= '1';
      else
        req1 <= '0';
        req2 <= '0';
        go1 <= '0';
      end if;
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_psl_directive_attempts ====
-- IEEE 1850-2010 4.4.5, 6.2.1.6, 7.1.1: a directive's property is verified
-- from the first cycle, so `assert always p` (and `assert never s`) reports
-- each failing cycle once, and an assertion without `always` checks the
-- first cycle only. F-K-V176: an attempt of the whole directive started at
-- every tick, so one failing cycle was reported by every attempt still
-- running (A1 and A2 three times, A3 six times). Sampled at the rising
-- edges of clk (5, 15, ..., 95 ns): a is '1' at 25 ns, c at 55 ns, b is
-- never '1'. The sampled values were checked on Vivado xsim 2025.2.1 with
-- the equivalent clocked VHDL process (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_directive_attempts is
end entity;

architecture a of m45_psl_directive_attempts is
  signal clk, a, b, c : std_logic := '0';
  -- psl default clock is rising_edge(clk);
begin
  clk <= not clk after 5 ns when now < 100 ns;
  -- psl A1 : assert always (a -> next b) report "A1 failed";
  -- psl A2 : assert never c report "A2 failed";
  -- psl A3 : assert always (a -> b) report "A3 failed";
  -- psl A4 : assert b report "A4 failed";
  -- psl A5 : assert not a report "A5 failed";
  process
  begin
    wait for 22 ns;
    a <= '1';
    wait for 10 ns;
    a <= '0';
    wait for 20 ns;
    c <= '1';
    wait for 10 ns;
    c <= '0';
    wait for 50 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_psl_strong_operators ====
-- IEEE 1850-2010 4.2.1, 6.1.2, 6.2.1.3, 6.2.1.6: the strong forms
-- eventually!, next!, next_e!, until!, before! and the strong SERE {...}!.
-- The `!` is part of the reserved word (or follows the SERE's closing
-- brace), although VHDL text reads `!` as the replacement of `|` (IEEE
-- 1076-2008 15.10). F-K-V166: eventually! and next! evaluated their operand
-- as `! b` (always false), and since m44 every strong form was rejected at
-- analysis. Sampled at the rising edges of clk (ticks 1 to 8): req is '1'
-- at tick 2, busy at ticks 2 and 3, ack and done at tick 4. Each strong
-- form has a directive that holds and one that fails; a strong operator
-- whose obligation is still open when the run ends fails (4.4.6.1). The
-- sampled values at each tick were checked on Vivado xsim 2025.2.1 with
-- the equivalent clocked VHDL assertions (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_strong_operators is
end entity;

architecture a of m45_psl_strong_operators is
  signal clk, req, busy, ack, done : std_logic := '0';
  -- psl default clock is rising_edge(clk);
begin
  -- psl eventually_holds : assert always (req -> eventually! ack);
  -- psl eventually_open : assert always (req -> eventually! (ack and req)) report "eventually_open";
  -- psl next_holds : assert always (req -> next! busy);
  -- psl next_fails : assert always (req -> next! done) report "next_fails";
  -- psl next_e_holds : assert always (req -> next_e![1 to 3] ack);
  -- psl next_e_fails : assert always (req -> next_e![1 to 1] ack) report "next_e_fails";
  -- psl until_holds : assert always (req -> (busy until! done));
  -- psl until_fails : assert always (req -> (busy until! ack and not done)) report "until_fails";
  -- psl before_holds : assert always (req -> (busy before! done));
  -- psl before_fails : assert always (req -> (done before! ack)) report "before_fails";
  -- psl sere_holds : assert always (req -> {busy; busy; done}!);
  -- psl sere_fails : assert always (req -> {busy; done}!) report "sere_fails";
  process
  begin
    for i in 1 to 8 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      -- The values sampled at tick i + 1.
      req <= '1' when i + 1 = 2 else '0';
      busy <= '1' when i + 1 = 2 or i + 1 = 3 else '0';
      ack <= '1' when i + 1 = 4 else '0';
      done <= '1' when i + 1 = 4 else '0';
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_25 ====
-- IEEE 1076.4-2000 13.4: an output column symbol that TruthTableOutMap / StateTableOutMap maps to '-' ('B' in a truth
-- table, 'B' or an edge symbol in a state table; :18245-18249) is a RUN-TIME error of the matched row, not a compile
-- error: TruthOutputX01Z / StateOutputX01Z (:18909-18968) report ErrOutSym, severity ERROR, "VitalTruthTable: Illegal
-- symbol in the output portion of a Truth/State table.B" (resp. VitalStateTable), and the result is all 'X'
-- (:24072-24085, :19062-19070). The run therefore prints exactly the two ERROR assertions named above (one per
-- matched evaluation) and then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_25 is
end entity;

architecture t of e2_audit_vital_25 is
  constant TB : VitalTruthTableType(0 to 1, 0 to 1) := (('1', 'B'), ('0', '1'));
begin
  process
    variable ok : boolean := true;
    variable r : std_logic;
    variable prev : std_logic_vector(0 to 0) := "0";
    variable q : std_logic := '0';
  begin
    -- row 0 matches input '1' and its output is 'B': ErrOutSym, result 'X'
    r := VitalTruthTable(TB, "1");
    if r /= 'X' then ok := false; assert false report "vital-25: truth 'B' got " & std_ulogic'image(r) severity error; end if;
    -- a row that does not hit the bad column is unaffected: input '0' matches row 1 -> '1'
    r := VitalTruthTable(TB, "0");
    if r /= '1' then ok := false; assert false report "vital-25: truth row 1 got " & std_ulogic'image(r) severity error; end if;
    -- state table: rising edge row with the edge symbol '/' in the output column: ErrOutSym, result 'X'
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('/', '-', '/'), ('-', '-', '0')), DataIn => "1");
    if q /= 'X' then ok := false; assert false report "vital-25: state '/' got " & std_ulogic'image(q) severity error; end if;
    assert ok report "vital-25: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e3_vital_state_table_length ====
-- IEEE 1076.4-2000 13.4 (VITAL_Primitives body, VitalStateTable): a
-- PreviousDataIn shorter than DataIn is a RUN-TIME error: VitalError(ErrVctLng)
-- reports ERROR "VitalStateTable: Vector (array) lengths not equal.
-- PreviousDataIn<DataIn", Result becomes all 'X' and PreviousDataIn is left as
-- it was. A PreviousDataIn as long as DataIn reports nothing. The run prints
-- exactly the ERROR report of e3_vital_state_table_length.expected-errors and
-- then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e3_vital_state_table_length is
end entity;

architecture t of e3_vital_state_table_length is
begin
  process
    variable ok : boolean := true;
    variable q : std_logic := '0';
    variable short : std_logic_vector(0 to 0) := "0";
    variable full : std_logic_vector(0 to 1) := "00";
  begin
    -- two DataIn columns, one PreviousDataIn element: ErrVctLng
    VitalStateTable(Result => q, PreviousDataIn => short,
        StateTable => (('-', '-', '-', '1'), ('1', '1', '-', '0')), DataIn => "11");
    if q /= 'X' then ok := false; assert false report "e3-state: short got " & std_ulogic'image(q) severity error; end if;
    if short /= "0" then ok := false; assert false report "e3-state: short previous changed" severity error; end if;
    -- as long as DataIn: evaluated, no report (the first row matches: '1')
    VitalStateTable(Result => q, PreviousDataIn => full,
        StateTable => (('-', '-', '-', '1'), ('1', '1', '-', '0')), DataIn => "11");
    if q /= '1' then ok := false; assert false report "e3-state: full got " & std_ulogic'image(q) severity error; end if;
    assert ok report "e3-state: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e3_vital_state_table_symbol ====
-- IEEE 1076.4-2000 13.4 (VITAL_Primitives body, VitalStateTable): StateMatch
-- reports an input column symbol 'Z' (ValidStateTableInput) as ERROR
-- "VitalStateTable: Illegal symbol in the input portion of a Truth/State
-- table." and a present-state column symbol other than X 0 1 - B
-- (ValidStateTableState) as ERROR "VitalStateTable: Illegal symbol in the
-- state portion of a State table.", each followed by the symbol, when the
-- search reaches that column (every earlier column of the row matched and no
-- earlier row matched). The row does not match and StateTableLookUp goes on
-- with the next row (it exits RowLoop before testing Err). A row the search
-- never reaches reports nothing, and an illegal output symbol of a row after
-- the matching row reports nothing either. The run prints exactly the ERROR
-- reports of e3_vital_state_table_symbol.expected-errors and then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e3_vital_state_table_symbol is
end entity;

architecture t of e3_vital_state_table_symbol is
begin
  process
    variable ok : boolean := true;
    variable q : std_logic := '0';
    variable prev : std_logic_vector(0 to 1) := "00";
  begin
    -- 'Z' reached in the first row: ErrInpSym, the second row matches ('0')
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('Z', '-', '-', '1'), ('1', '1', '-', '0')), DataIn => "11");
    if q /= '0' then ok := false; assert false report "e3-sym: reached input got " & std_ulogic'image(q) severity error; end if;
    -- 'Z' after a column that does not match: not reached, no report
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('0', 'Z', '-', '1'), ('1', '1', '-', '1')), DataIn => "11");
    if q /= '1' then ok := false; assert false report "e3-sym: unreached input got " & std_ulogic'image(q) severity error; end if;
    -- 'S' in the present-state column: ErrStaSym, the second row matches
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('1', '1', 'S', '0'), ('-', '-', '-', '0')), DataIn => "11");
    if q /= '0' then ok := false; assert false report "e3-sym: state got " & std_ulogic'image(q) severity error; end if;
    -- an earlier row matches: the later 'Z' row is never searched
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('1', '1', '-', '1'), ('Z', '-', '-', '0')), DataIn => "11");
    if q /= '1' then ok := false; assert false report "e3-sym: earlier match got " & std_ulogic'image(q) severity error; end if;
    -- an earlier row matches: the later row's illegal output 'B' reports nothing
    VitalStateTable(Result => q, PreviousDataIn => prev,
        StateTable => (('1', '1', '-', '0'), ('1', '1', '-', 'B')), DataIn => "11");
    if q /= '0' then ok := false; assert false report "e3-sym: earlier output match got " & std_ulogic'image(q) severity error; end if;
    assert ok report "e3-sym: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e3_vital_truth_table_symbol ====
-- IEEE 1076.4-2000 13.4 (VITAL_Primitives body, VitalTruthTable): a truth
-- table symbol that ValidTruthTableInput rejects in the input portion ('Z') is
-- a RUN-TIME error of the row the search reaches: VitalError(ErrInpSym) reports
-- ERROR "VitalTruthTable: Illegal symbol in the input portion of a Truth/State
-- table." with the symbol, the search ends and the result is 'X'. A row the
-- search never reaches (an earlier row matched, or an earlier column of the row
-- did not match) reports nothing. The run prints exactly the ERROR reports of
-- e3_vital_truth_table_symbol.expected-errors and then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e3_vital_truth_table_symbol is
end entity;

architecture t of e3_vital_truth_table_symbol is
  -- 'Z' in the first input column of the first row: reached by every input
  constant TB1 : VitalTruthTableType(0 to 1, 0 to 1) := (('Z', '1'), ('0', '0'));
  -- row 0 matches input '0'; row 1 (input 'Z') is reached only by input '1'
  constant TB2 : VitalTruthTableType(0 to 1, 0 to 1) := (('0', '1'), ('Z', '0'));
  -- the second column is only looked at when the first matched
  constant TB3 : VitalTruthTableType(0 to 1, 0 to 2) := (('1', 'Z', '1'), ('0', '0', '0'));
begin
  process
    variable ok : boolean := true;
    variable r : std_logic;
  begin
    r := VitalTruthTable(TB1, "1");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB1 '1' got " & std_ulogic'image(r) severity error; end if;
    r := VitalTruthTable(TB1, "0");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB1 '0' got " & std_ulogic'image(r) severity error; end if;
    -- the matching row 0 ends the search: no report
    r := VitalTruthTable(TB2, "0");
    if r /= '1' then ok := false; assert false report "e3-truth: TB2 '0' got " & std_ulogic'image(r) severity error; end if;
    -- row 0 does not match; row 1 is reached
    r := VitalTruthTable(TB2, "1");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB2 '1' got " & std_ulogic'image(r) severity error; end if;
    -- the first column mismatches: the 'Z' of column 1 is never reached
    r := VitalTruthTable(TB3, "00");
    if r /= '0' then ok := false; assert false report "e3-truth: TB3 '00' got " & std_ulogic'image(r) severity error; end if;
    -- the first column matches: column 1 is reached
    r := VitalTruthTable(TB3, "10");
    if r /= 'X' then ok := false; assert false report "e3-truth: TB3 '10' got " & std_ulogic'image(r) severity error; end if;
    assert ok report "e3-truth: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
