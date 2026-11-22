-- fsim: top=e2_audit_vital_23(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body, vital2000.txt line numbers), the concurrent primitive
-- PROCEDURES with propagation delays: the per-input schedules (BufPath :19320, BufEnab :19513, GetSchedDelay
-- :19649/:19731), the delay-selection operators (:19760-19990), VitalGlitchOnEvent (:18654) with PrimGlitchMode =
-- XOnly (:18061), re-evaluated on every event of the inputs (the procedure's WAIT ON). Every expected value below is
-- derived by hand from those lines (derivations in the comments, times in ns).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_23 is
end entity;

architecture t of e2_audit_vital_23 is
  signal a, b : std_ulogic := 'U';
  signal q : std_ulogic;          -- VitalAND2
  signal ba, qb : std_ulogic := 'U';  -- VitalBUF
  signal d, en, q3 : std_ulogic := 'U';  -- VitalBUFIF1
  signal dd : std_logic_vector(1 downto 0) := "UU";
  signal den : std_ulogic := 'U';
  signal qd : std_logic_vector(3 downto 0);  -- VitalDECODER4
  signal m1, m0, ms, qm : std_ulogic := 'U';  -- VitalMUX2, all delays zero
begin
  -- rise 2, fall 3 on a; rise 4, fall 5 on b
  g1 : VitalAND2(q, a, b, tpd_a_q => (2 ns, 3 ns), tpd_b_q => (4 ns, 5 ns));
  g2 : VitalBUF(qb, ba, tpd_a_q => (2 ns, 3 ns));
  g3 : VitalBUFIF1(q3, d, en, tpd_data_q => (1 ns, 1 ns),
                   tpd_enable_q => (1 ns, 1 ns, 2 ns, 3 ns, 4 ns, 5 ns));
  g4 : VitalDECODER4(qd, dd, den, tpd_data_q => ((1 ns, 1 ns), (1 ns, 1 ns)), tpd_enable_q => (1 ns, 1 ns));
  g5 : VitalMUX2(qm, m1, m0, ms);

  stim : process
  begin
    -- time 0 (delta 1): a, b fall from 'U'
    a <= '0'; b <= '0'; ba <= '0';
    d <= '1'; en <= '1'; dd <= "10"; den <= '1';
    m1 <= '1'; m0 <= '0'; ms <= 'X';
    wait for 10 ns;
    b <= '1'; ba <= '1'; en <= '0';       -- 10
    wait for 10 ns;
    a <= '1'; ba <= '0'; en <= '1';       -- 20
    wait for 10 ns;
    a <= '0'; ba <= '1';                  -- 30
    wait for 1 ns;
    a <= '1'; ba <= '0';                  -- 31
    wait for 19 ns;
    a <= '0';                             -- 50
    wait for 2 ns;
    a <= '1';                             -- 52
    wait;
  end process;

  chk : process
    variable ok : boolean := true;
    variable nf : integer := 0;
    procedure at_time(t : time) is
    begin
      wait for t - now;
    end procedure;
    procedure ck(got, exp : std_ulogic; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        assert false report "vital-prim-23: " & tag & " got " & std_ulogic'image(got) & " expected " & std_ulogic'image(exp) severity error;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        assert false report "vital-prim-23: " & tag severity error;
      end if;
    end procedure;
  begin
    -- VitalAND2 (a: rise 2/fall 3, b: rise 4/fall 5; body :21386-21457).
    -- t=0: U and U = U; InitialEdge('U') = 'x': InpX = 0+min(3,2) = 2 (a), 4 (b); the first VitalGlitchOnEvent of 'U'
    --   with SchedValue 'U' and GlitchDelay <= 0 returns (:18691): nothing is scheduled.
    -- t=0 delta 1: both fall ('F'): a.inp0 = 3, b.inp0 = 5, new_schd.inp0 = min = 3, NewValue '0', CurValue 'U' /= '0'
    --   so Glch = -1, Dly = 3: q = '0' at 3.
    at_time(1 ns);   ck(q, 'U', "AND2 at 1");
    at_time(4 ns);   ck(q, '0', "AND2 at 4");
    -- t=10: b rises while a = 0: NewValue '0'; a_schd is stale (inp0 = 3, absolute): Tim - NOW = 3 - 10 < 0 and
    --   NewValue = SchedValue: no message and nothing scheduled (:18672-18677): q stays '0'.
    at_time(14 ns);  ck(q, '0', "AND2 at 14");
    -- t=20: a rises (b = 1): a.inp1 = 22, new_schd.inp1 = max(22, 14) = 22: q = '1' at 22.
    at_time(21 ns);  ck(q, '0', "AND2 at 21");
    at_time(23 ns);  ck(q, '1', "AND2 at 23");
    -- t=30: a falls: q = '0' scheduled for 33. t=31: a rises again: inp1 = 33, Glch = Glch0 = 33 (CurValue '1' =
    --   NewValue), GlitchDelay 2: the pending '0'@33 differs in value, so a new glitch (:18705-18725): GlitchTime = 33,
    --   q <= 'X' after 2, q <= transport '1' after 2: the transport assignment deletes the X and the '0': q keeps '1'.
    at_time(32 ns);  ck(q, '1', "AND2 at 32");
    at_time(34 ns);  ck(q, '1', "AND2 at 34");
    at_time(40 ns);  ck(q, '1', "AND2 at 40");
    -- t=50: a falls: '0' for 53. t=52: a rises: inp1 = 54, GlitchDelay = 53 - 52 = 1: q <= 'X' after 1 (at 53),
    --   q <= transport '1' after 2 (at 54): q = 'X' during [53, 54), then '1'.
    at_time(53500 ps); ck(q, 'X', "AND2 glitch X at 53.5");
    at_time(54500 ps); ck(q, '1', "AND2 after the glitch at 54.5");

    -- VitalBUF (rise 2, fall 3; GlitchDelay default -1 ns; body :22813-22866): t=0 delta 1 'F': tr10 = 3: '0' at 3;
    -- t=10 'R': tr01 = 2: '1' at 12; t=20: '0' at 23; t=30: '1' for 32; t=31: Dly 3, SchedValue '1' /= '0': a new
    -- glitch: X after 32-31 = 1 (at 32, deleting the '1'), transport '0' after 3 (at 34).
    at_time(55 ns);  -- the BUF checks are in the past: check them with their own process below
    -- zero-delay primitives: q <= f(inputs) on every event (:23289-23360 simple model)
    ck(qm, 'X', "MUX2 zero delay, select X, d1 /= d0: VitalSame = X");
    assert ok report "vital-prim-23: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;

  chk_buf : process
    procedure at_time(t : time) is
    begin
      wait for t - now;
    end procedure;
    procedure ck(got, exp : std_ulogic; tag : string) is
    begin
      assert got = exp report "vital-prim-23: " & tag & " got " & std_ulogic'image(got) & " expected " & std_ulogic'image(exp) severity error;
    end procedure;
  begin
    at_time(2 ns);     ck(qb, 'U', "BUF at 2");
    at_time(4 ns);     ck(qb, '0', "BUF at 4");
    at_time(13 ns);    ck(qb, '1', "BUF at 13");
    at_time(24 ns);    ck(qb, '0', "BUF at 24");
    at_time(32500 ps); ck(qb, 'X', "BUF glitch X at 32.5");
    at_time(34500 ps); ck(qb, '0', "BUF at 34.5");
    wait;
  end process;

  chk_bufif : process
    procedure at_time(t : time) is
    begin
      wait for t - now;
    end procedure;
    procedure ck(got, exp : std_ulogic; tag : string) is
    begin
      assert got = exp report "vital-prim-23: " & tag & " got " & std_ulogic'image(got) & " expected " & std_ulogic'image(exp) severity error;
    end procedure;
  begin
    -- VitalBUFIF1 (data 1/1; enable tr01 1, tr10 1, tr0z 2, trz1 3, tr1z 4, trz0 5; body :22867-22939):
    -- t=0 delta 1: data 'R' (inp1 = 1), enable 'R' (Schd1.inp1 = trz1 = 3); NewValue '1', CurValue 'U' -> "X1":
    --   Tim = max(1, 3) = 3: '1' at 3.
    at_time(2 ns);   ck(q3, 'U', "BUFIF1 at 2");
    at_time(4 ns);   ck(q3, '1', "BUFIF1 at 4");
    -- t=10: enable falls ('F'): Schd1.inp0 = 10 + tr1z = 14; CurValue '1', NewValue 'Z' -> "1Z": Tim = En1.inp0 = 14.
    at_time(13 ns);  ck(q3, '1', "BUFIF1 at 13");
    at_time(15 ns);  ck(q3, 'Z', "BUFIF1 at 15");
    -- t=20: enable rises: Schd1.inp1 = 20 + trz1 = 23; "Z1": Tim = max(1 (stale), 23) = 23.
    at_time(22 ns);  ck(q3, 'Z', "BUFIF1 at 22");
    at_time(24 ns);  ck(q3, '1', "BUFIF1 at 24");
    wait;
  end process;

  chk_dec : process
    procedure ckv(got : std_logic_vector; exp : std_logic_vector; tag : string) is
    begin
      assert got = exp report "vital-prim-23: " & tag severity error;
    end procedure;
  begin
    -- VitalDECODER4 (body :23770-23860): t=0 delta 1: Data "10", Enable '1': element 2 = '1', the others '0'; every
    -- selected path is 1 ns (data paths 1/1, enable path 1/1): all four elements change at 1.
    wait for 500 ps; ckv(qd, "UUUU", "DECODER4 at 0.5");
    wait for 1 ns;   ckv(qd, "0100", "DECODER4 at 1.5");
    wait;
  end process;
end architecture;
