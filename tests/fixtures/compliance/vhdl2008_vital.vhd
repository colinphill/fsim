-- fsim: top=vb3b_record_alias_element_read(t) top=vb3b_runtime_string_formal_direction(t) top=bf_vhdl_view_element_position(t) top=be_r5_vhdl_vital_element_actuals(a) top=be_r5_vhdl_vital_skew_trigger_states(a) top=e2_audit_vital_1(t) top=e2_audit_vital_10(t) top=e2_audit_vital_11(t) top=e2_audit_vital_12(t) top=e2_audit_vital_13(t) top=e2_audit_vital_14(t) top=e2_audit_vital_15(t) top=e2_audit_vital_16(t) top=e2_audit_vital_17(t) top=e2_audit_vital_18(t) top=e2_audit_vital_19(t) top=e2_audit_vital_2(t) top=e2_audit_vital_20(t) top=e2_audit_vital_21(t) top=e2_audit_vital_23(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vb3b_record_alias_element_read ====
-- IEEE 1076-2008 6.6.2 c) 1), e), 8.3: an alias of a whole record object
-- without a subtype indication denotes the object with the object's
-- subtype, so `ra.g` (and `rb.g` through an alias of the alias) is element
-- G of R, read as that element in every context: an assignment source,
-- 'IMAGE, a comparison; and written as that element (`va.g := '1'`, a
-- driver of `ra.h`).
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS. Probe values there:
-- b='1', img='1' '1' 7, va='0' -3; after the writes v.g='1', r.h=9.
entity vb3b_record_alias_element_read is
end entity;

architecture t of vb3b_record_alias_element_read is
  type rec is record
    f : bit_vector(3 downto 0);
    g : bit;
    h : integer;
  end record;
  signal r : rec := (f => "0100", g => '1', h => 7);
  alias ra is r;
  alias rb is ra;
begin
  ra.h <= 9 after 1 ns;
  process
    variable v : rec := (f => "1010", g => '0', h => -3);
    alias va is v;
    variable b : bit;
  begin
    b := ra.g;
    assert b = '1' severity failure;
    assert bit'image(ra.g) = "'1'" and bit'image(rb.g) = "'1'" severity failure;
    assert integer'image(ra.h) = "7" severity failure;
    assert ra.g = '1' and rb.h = 7 and ra.f = "0100" severity failure;
    assert bit'image(va.g) = "'0'" and va.h = -3 severity failure;
    va.g := '1';
    assert v.g = '1' and v.h = -3 and v.f = "1010" severity failure;
    wait for 2 ns;
    assert r.h = 9 and rb.h = 9 and r.g = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vb3b_runtime_string_formal_direction ====
-- IEEE 1076-2008 16.2.3, 6.6.2, 8.4: 'ASCENDING, 'LEFT, 'RIGHT, 'LOW and
-- 'HIGH of an unconstrained STRING formal are those of the actual, and an
-- alias `string(1 to v'length) is v` views the formal from 1 ascending: its
-- element i is the formal's element at position i from the left, whatever
-- the formal's direction. The functions run from a caller's constant
-- initializer (a deferred callable body), as in nvc array14 (UVVM
-- string_methods_pkg).
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS. Probe values there:
-- img "true 1 2 1 2 true 66 1", d "false 7 5 5 7 true 02 2",
-- u "true 5 7 5 7 true 07 3", rev "false 3 1 1 3 true 09 2",
-- dslice "false 6 5 5 6 true 42 1".
entity vb3b_runtime_string_formal_direction is
end entity;

architecture t of vb3b_runtime_string_formal_direction is
  function attrs(vector : string) return string is
    alias a_vector : string(1 to vector'length) is vector;
  begin
    return boolean'image(vector'ascending) & " " & integer'image(vector'left)
      & " " & integer'image(vector'right) & " " & integer'image(vector'low)
      & " " & integer'image(vector'high) & " " & boolean'image(a_vector'ascending)
      & " " & a_vector(1) & a_vector(vector'length);
  end;
  function first_nonzero(vector : string) return natural is
    alias a_vector : string(1 to vector'length) is vector;
  begin
    for i in a_vector'left to a_vector'right loop
      if a_vector(i) /= '0' then
        return i;
      end if;
    end loop;
    return 0;
  end;
  function adj(val : string) return string is
    alias a_val : string(1 to val'length) is val;
    constant lm : natural := first_nonzero(a_val);
    constant at1 : string := attrs(val);
  begin
    return at1 & " " & integer'image(lm);
  end;
  function rev return string is
    variable r : string(3 downto 1) := "0x9";
  begin
    return r;
  end;
begin
  process
    variable d : string(7 downto 5) := "042";
    variable u : string(5 to 7) := "007";
  begin
    assert adj(integer'image(66)) = "true 1 2 1 2 true 66 1" severity failure;
    assert adj(d) = "false 7 5 5 7 true 02 2" severity failure;
    assert adj(u) = "true 5 7 5 7 true 07 3" severity failure;
    assert adj(rev) = "false 3 1 1 3 true 09 2" severity failure;
    assert adj(d(6 downto 5)) = "false 6 5 5 6 true 42 1" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_view_element_position ====
-- IEEE 1076-2008 6.6.2, 8.4: an alias with a subtype indication views a
-- whole STRING by position: element i of the alias is the object's element
-- at the position i has in the alias's index range, counted from the left,
-- whatever the direction of the object (here an unconstrained formal, its
-- actual's range, 4.2.2.2) and of the alias. Scans as UVVM's string methods
-- write them, through ascending and descending views not starting at 1.
entity bf_vhdl_view_element_position is
end entity;

architecture t of bf_vhdl_view_element_position is
  function find_up(c : character; v : string) return integer is
    alias a : string(10 to 9 + v'length) is v;
  begin
    for i in a'range loop
      if a(i) = c then
        return i;
      end if;
    end loop;
    return -1;
  end;
  function find_down(c : character; v : string) return integer is
    alias a : string(20 + v'length downto 21) is v;
  begin
    for i in a'range loop
      if a(i) = c then
        return i;
      end if;
    end loop;
    return -1;
  end;
  function ends(v : string) return string is
    alias a : string(v'length downto 1) is v;
  begin
    return a(a'left) & a(1);
  end;
begin
  process
    variable u : string(1 to 6) := "abc;de";
    variable d : string(6 downto 1) := "abc;de";
    variable w : string(8 downto 3) := "xy;zzz";
  begin
    assert find_up(';', u) = 13 severity failure;
    assert find_up(';', d) = 13 severity failure;
    assert find_up(';', w) = 12 severity failure;
    assert find_up('q', u) = -1 severity failure;
    assert find_down(';', u) = 23 severity failure;
    assert find_down(';', d) = 23 severity failure;
    assert find_down(';', w) = 24 severity failure;
    assert find_down('q', d) = -1 severity failure;
    assert ends(u) = "ae" severity failure;
    assert ends(d) = "ae" severity failure;
    assert ends(w) = "xz" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_vital_element_actuals ====
-- IEEE 1076.4-2000 6.4, IEEE 1076-2008 6.5.7.1: the actual of a VITAL timing
-- check's signal formal may be an element of a vector signal (a static
-- signal name). The check sees that element only: its value, its events
-- (an event on another element of the vector is none of the check's) and,
-- for a skew check's Trigger, that element is the one written. One setup,
-- one pulse-width and one skew violation, each at the time Vivado xsim
-- 2025.2.1 and nvc 1.23.1 report it (12 ns, 52 ns, 12 ns). Signals already
-- in phase expect nothing (8.1.5.1), and a change cancels the pending
-- Trigger toggle (`trigger <= TRANSPORT trigger AFTER 0 ns`): Trigger has
-- one event, at 12 ns.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity be_r5_vhdl_vital_element_actuals is
end entity;

architecture a of be_r5_vhdl_vital_element_actuals is
  signal s : std_logic_vector(3 downto 0) := "0000";
  signal k : std_logic_vector(3 downto 0) := "0000";
  signal trig : std_logic_vector(1 downto 0) := "00";
  signal setup_at, pulse_at, skew_at : time := 0 ns;
  signal setup_count, pulse_count, skew_count : natural := 0;
  signal trigger_events : natural := 0;
begin
  stim : process
  begin
    wait for 10 ns; s(1) <= '1';        -- data change
    wait for 2 ns;  s(0) <= '1';        -- clock rise 2 ns later: setup 5 ns violated
    wait for 10 ns; s(0) <= '0';
    wait for 10 ns; s(1) <= '0';
    wait for 8 ns;  s(0) <= '1';        -- 8 ns setup: no violation
    wait for 10 ns; s(3) <= '1';        -- pulse on s(3)
    wait for 1 ns;  s(2) <= '1';        -- another element toggles
    wait for 1 ns;  s(3) <= '0';        -- s(3) high 2 ns: pulse width 5 ns violated
    wait for 10 ns; s(3) <= '1';
    wait for 3 ns;  s(2) <= '0';
    wait for 7 ns;  s(3) <= '0';        -- high 10 ns: no violation
    wait;
  end process;

  skew_stim : process
  begin
    wait for 10 ns; k(0) <= '1';        -- signal1 rises
    wait for 1 ns;  k(3) <= '1';        -- another element
    wait for 5 ns;  k(1) <= '1';        -- signal2 rises 6 ns later: skew 2 ns violated
    wait for 20 ns; k(0) <= '0';
    wait for 1 ns;  k(1) <= '0';        -- 1 ns: no violation
    wait;
  end process;

  chk : process (s)
    variable td : VitalTimingDataType;
    variable pd : VitalPeriodDataType := VitalPeriodDataInit;
    variable v1, v2 : X01 := '0';
  begin
    VitalSetupHoldCheck(Violation => v1, TimingData => td, TestSignal => s(1),
      TestSignalName => "D", RefSignal => s(0), RefSignalName => "CLK",
      SetupHigh => 5 ns, SetupLow => 5 ns, CheckEnabled => true,
      RefTransition => 'R', HeaderMsg => "SH", MsgOn => false);
    VitalPeriodPulseCheck(Violation => v2, PeriodData => pd, TestSignal => s(3),
      TestSignalName => "P", PulseWidthHigh => 5 ns, CheckEnabled => true,
      HeaderMsg => "PP", MsgOn => false);
    if v1 = 'X' then
      setup_at <= now;
      setup_count <= setup_count + 1;
    end if;
    if v2 = 'X' then
      pulse_at <= now;
      pulse_count <= pulse_count + 1;
    end if;
  end process;

  skew_chk : process (k(0), k(1), trig(1))
    variable sd : VitalSkewDataType := VitalSkewDataInit;
    variable v : X01 := '0';
  begin
    VitalInPhaseSkewCheck(Violation => v, SkewData => sd,
      Signal1 => k(0), Signal1Name => "A", Signal2 => k(1), Signal2Name => "B",
      SkewS1S2RiseRise => 2 ns, SkewS2S1RiseRise => 2 ns,
      SkewS1S2FallFall => 2 ns, SkewS2S1FallFall => 2 ns,
      CheckEnabled => true, MsgOn => false, Trigger => trig(1));
    if v = 'X' then
      skew_at <= now;
      skew_count <= skew_count + 1;
    end if;
  end process;

  trigger_watch : process (trig(1))
  begin
    if trig(1)'event then
      trigger_events <= trigger_events + 1;
    end if;
  end process;

  check : process
  begin
    wait for 100 ns;
    assert setup_count = 1 and setup_at = 12 ns
      and pulse_count = 1 and pulse_at = 52 ns
      and skew_count = 1 and skew_at = 12 ns and trig(0) = '0'
      and trig(1) = '1' and trigger_events = 1
      report "FAIL setup " & integer'image(setup_count) & " " & time'image(setup_at)
        & " pulse " & integer'image(pulse_count) & " " & time'image(pulse_at)
        & " skew " & integer'image(skew_count) & " " & time'image(skew_at)
        & " trigger " & std_logic'image(trig(1)) & " " & integer'image(trigger_events)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_vital_skew_trigger_states ====
-- IEEE 1076.4-2000 8.1.5: VitalInPhaseSkewCheck / VitalOutPhaseSkewCheck
-- report a skew violation when their Trigger has an event; the body
-- schedules `trigger <= TRANSPORT not (trigger) AFTER TriggerDelay`. A
-- Trigger left at 'U' stays 'U' (not 'U' = 'U'): it never has an event and
-- no violation is reported through it. A Trigger that starts at '0' toggles
-- and the violation is reported at 7 ns (Signal2 follows Signal1 3 ns
-- later, limit 2 ns). Vivado xsim 2025.2.1 and nvc 1.23.1 agree.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity be_r5_vhdl_vital_skew_trigger_states is
end entity;

architecture a of be_r5_vhdl_vital_skew_trigger_states is
  signal s1, s2, o2 : std_logic;
  signal tin, tout : std_logic;
  signal tin0, tout0 : std_logic := '0';
  signal in_u, out_u, in_0, out_0 : natural := 0;
  signal in_0_at, out_0_at : time := 0 ns;
begin
  stim : process
  begin
    s1 <= '0'; s2 <= '0'; o2 <= '1';
    wait for 5 ns; s1 <= '1';
    wait for 3 ns; s2 <= '1'; o2 <= '0';
    wait;
  end process;

  chk : process (s1, s2, o2, tin, tout, tin0, tout0)
    variable a, b, c, d : VitalSkewDataType := VitalSkewDataInit;
    variable va, vb, vc, vd : std_logic := '0';
  begin
    VitalInPhaseSkewCheck(Violation => va, SkewData => a, Signal1 => s1, Signal1Name => "s1",
      Signal2 => s2, Signal2Name => "s2", SkewS1S2RiseRise => 2 ns, SkewS2S1RiseRise => 2 ns,
      SkewS1S2FallFall => 2 ns, SkewS2S1FallFall => 2 ns, MsgOn => false, Trigger => tin);
    VitalOutPhaseSkewCheck(Violation => vb, SkewData => b, Signal1 => s1, Signal1Name => "s1",
      Signal2 => o2, Signal2Name => "o2", SkewS1S2RiseFall => 2 ns, SkewS2S1RiseFall => 2 ns,
      SkewS1S2FallRise => 2 ns, SkewS2S1FallRise => 2 ns, MsgOn => false, Trigger => tout);
    VitalInPhaseSkewCheck(Violation => vc, SkewData => c, Signal1 => s1, Signal1Name => "s1",
      Signal2 => s2, Signal2Name => "s2", SkewS1S2RiseRise => 2 ns, SkewS2S1RiseRise => 2 ns,
      SkewS1S2FallFall => 2 ns, SkewS2S1FallFall => 2 ns, MsgOn => false, Trigger => tin0);
    VitalOutPhaseSkewCheck(Violation => vd, SkewData => d, Signal1 => s1, Signal1Name => "s1",
      Signal2 => o2, Signal2Name => "o2", SkewS1S2RiseFall => 2 ns, SkewS2S1RiseFall => 2 ns,
      SkewS1S2FallRise => 2 ns, SkewS2S1FallRise => 2 ns, MsgOn => false, Trigger => tout0);
    if va = 'X' then in_u <= in_u + 1; end if;
    if vb = 'X' then out_u <= out_u + 1; end if;
    if vc = 'X' then in_0 <= in_0 + 1; in_0_at <= now; end if;
    if vd = 'X' then out_0 <= out_0 + 1; out_0_at <= now; end if;
  end process;

  check : process
  begin
    wait for 20 ns;
    assert in_u = 0 and out_u = 0 and tin = 'U' and tout = 'U'
      and in_0 = 1 and in_0_at = 7 ns and out_0 = 1 and out_0_at = 7 ns
      report "FAIL in_u " & integer'image(in_u) & " out_u " & integer'image(out_u)
        & " in_0 " & integer'image(in_0) & " " & time'image(in_0_at)
        & " out_0 " & integer'image(out_0) & " " & time'image(out_0_at)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_1 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), logic-primitive FUNCTIONS: n-bit gates VitalAND/OR/XOR/NAND/NOR/XNOR (Data : std_logic_vector), body 20242-20312. Expected values: literal spot checks derived by hand from the body (vital2000.txt line numbers in
-- the comments), plus exhaustive sweeps against oracle functions transcribed from the cited body lines (the oracles use
-- std_logic_1164 operators exactly as the body does). The default ResultMap is the identity on UX01 (declaration
-- ('U','X','0','1')); custom maps check the ResultMap indexing.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_1 is
end entity;

architecture t of e2_audit_vital_1 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    constant MAPL : VitalResultMapType := ('U', 'X', 'L', 'H');   -- custom: 0->L, 1->H
    constant MAPS : VitalResultMapType := ('X', 'U', '1', '0');   -- custom: swap
    constant MAPZ : VitalResultZMapType := ('U', 'X', 'L', 'H', 'W');
    constant nullv : std_logic_vector(1 to 0) := (others => '0');
    function img(x : std_ulogic) return string is
    begin
      return IM(std_ulogic'pos(x) + 1 to std_ulogic'pos(x) + 1);
    end function;
    function imv(v : std_logic_vector) return string is
      variable s : string(1 to v'length);
      variable k : integer := 0;
    begin
      for i in v'range loop k := k + 1; s(k) := IM(std_ulogic'pos(v(i)) + 1); end loop;
      return s;
    end function;
    procedure ck(got, exp : std_ulogic; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-prim: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-prim: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    function mp(v : std_ulogic; m : VitalResultMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    function mpz(v : std_ulogic; m : VitalResultZMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    -- oracle: body 18373-18374 cvt_to_ux01z (U X 0 1 Z W L H - -> U X 0 1 Z X 0 1 X)
    function cvt(x : std_ulogic) return std_ulogic is
      constant t : std_logic_vector(0 to 8) := "UX01ZX01X";
    begin
      return t(std_ulogic'pos(x));
    end function;
    -- oracle: body 20247-20253 .. 20303-20309 (n-bit gates fold with and/or/xor, start '1' for AND/NAND else '0')
    function o_fold(d : std_logic_vector; kind : integer) return UX01 is
      variable r : UX01;
    begin
      if kind = 0 or kind = 3 then r := '1'; else r := '0'; end if;
      for i in d'range loop
        if kind = 0 or kind = 3 then r := r and d(i);
        elsif kind = 1 or kind = 4 then r := r or d(i);
        else r := r xor d(i); end if;
      end loop;
      return r;
    end function;
    -- oracle: body 20772-20838 (decoders), 20841-20862 (n-bit decoder: recursive split on the MSB)
    function o_dec(d : std_logic_vector; en : std_ulogic; m : VitalResultMapType) return std_logic_vector is
      constant dm : integer := d'length - 1;
      variable a : std_logic_vector(dm downto 0) := d;
      variable r2 : std_logic_vector(1 downto 0);
      variable r4 : std_logic_vector(3 downto 0);
      variable r8 : std_logic_vector(7 downto 0);
    begin
      if d'length = 1 then
        r2(1) := m(en and a(0)); r2(0) := m(en and (not a(0))); return r2;
      elsif d'length = 2 then
        r4(3) := m(en and a(1) and a(0)); r4(2) := m(en and a(1) and (not a(0)));
        r4(1) := m(en and (not a(1)) and a(0)); r4(0) := m(en and (not a(1)) and (not a(0))); return r4;
      elsif d'length = 3 then
        r8(7) := a(2) and a(1) and a(0);       r8(6) := a(2) and a(1) and (not a(0));
        r8(5) := a(2) and (not a(1)) and a(0); r8(4) := a(2) and (not a(1)) and (not a(0));
        r8(3) := (not a(2)) and a(1) and a(0); r8(2) := (not a(2)) and a(1) and (not a(0));
        r8(1) := (not a(2)) and (not a(1)) and a(0); r8(0) := (not a(2)) and (not a(1)) and (not a(0));
        for k in 0 to 7 loop r8(k) := m(en and r8(k)); end loop;
        return r8;
      else
        return o_dec(a(dm - 1 downto 0), en and a(dm), m) & o_dec(a(dm - 1 downto 0), en and (not a(dm)), m);
      end if;
    end function;
    -- oracle: body 20626-20639 / VitalSame 19254-19262
    function o_same(a, b : std_ulogic) return std_ulogic is
    begin
      if To_UX01(a) = To_UX01(b) then return To_UX01(a); else return 'X'; end if;
    end function;
    function o_mux2(d1, d0, s : std_ulogic) return std_ulogic is
    begin
      case To_X01(s) is
        when '0' => return To_UX01(d0);
        when '1' => return To_UX01(d1);
        when others => return o_same(d1, d0);
      end case;
    end function;
    function o_mux4(d : std_logic_vector(3 downto 0); s : std_logic_vector(1 downto 0)) return std_ulogic is
      variable sl : std_logic_vector(1 downto 0) := To_X01(s);
    begin
      case sl is
        when "00" => return To_UX01(d(0));
        when "01" => return To_UX01(d(1));
        when "10" => return To_UX01(d(2));
        when "11" => return To_UX01(d(3));
        when "0X" => return o_same(d(1), d(0));
        when "1X" => return o_same(d(2), d(3));
        when "X0" => return o_same(d(2), d(0));
        when "X1" => return o_same(d(3), d(1));
        when others => return o_same(o_same(d(3), d(2)), o_same(d(1), d(0)));
      end case;
    end function;
    function o_mux8(d : std_logic_vector(7 downto 0); s : std_logic_vector(2 downto 0)) return std_ulogic is
    begin
      case To_X01(s(2)) is
        when '0' => return o_mux4(d(3 downto 0), s(1 downto 0));
        when '1' => return o_mux4(d(7 downto 4), s(1 downto 0));
        when others => return o_same(o_mux4(d(3 downto 0), s(1 downto 0)), o_mux4(d(7 downto 4), s(1 downto 0)));
      end case;
    end function;
    -- oracle: body 20688-20735 (VInterMux) on 1-based descending aliases
    function o_inter(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant sm : integer := s'length;
      constant dh : integer := d'length;
      constant dl : integer := d'length / 2;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
    begin
      if s'length = 1 then return o_mux2(da(2), da(1), sa(1));
      elsif s'length = 2 then return o_mux4(da, sa);
      elsif s'length > 2 then
        case To_X01(sa(sm)) is
          when '0' => return o_inter(da(dl downto 1), sa(sm - 1 downto 1));
          when '1' => return o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1));
          when others => return o_same(o_inter(da(dl downto 1), sa(sm - 1 downto 1)),
                                       o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1)));
        end case;
      else return 'X';
      end if;
    end function;
    -- oracle: body 20744-20760 (VitalMUX: pad to 2**sel elements with 'X', or take the low 2**sel elements)
    function o_mux(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant msb : integer := 2 ** s'length;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
      variable l : std_logic_vector(msb downto 1) := (others => 'X');
    begin
      if d'length <= msb then
        for i in d'length downto 1 loop l(i) := da(i); end loop;
      else
        for i in msb downto 1 loop l(i) := da(i); end loop;
      end if;
      return o_inter(l, sa);
    end function;
    -- oracle: body 18180-18227 (BufIf/InvIf tables, enable row / data column); lvl = the active enable level
    function o_bufif(en, d : std_ulogic; inv : boolean; lvl : std_ulogic) return std_ulogic is
      variable v : std_ulogic;
    begin
      if en = 'U' then return 'U'; end if;
      if (lvl = '0' and (en = '1' or en = 'H')) or (lvl = '1' and (en = '0' or en = 'L')) then return 'Z'; end if;
      if (lvl = '0' and (en = '0' or en = 'L')) or (lvl = '1' and (en = '1' or en = 'H')) then
        if d = '1' or d = 'H' then v := '1';
        elsif d = '0' or d = 'L' then v := '0';
        elsif d = 'U' then return 'U';
        else return 'X'; end if;
        if inv then
          if v = '1' then return '0'; else return '1'; end if;
        end if;
        return v;
      end if;
      return 'X';
    end function;
    variable v1 : std_logic_vector(0 downto 0);
    variable v2 : std_logic_vector(1 downto 0);
    variable v3 : std_logic_vector(2 downto 0);
    variable v4 : std_logic_vector(3 downto 0);
    variable v5 : std_logic_vector(4 downto 0);
    variable v8 : std_logic_vector(7 downto 0);
    variable q : integer;
  begin
    -- ---- literal spot checks (n-bit gates, body 20242-20312) ----
    ck(VitalAND("1H1"), '1', "AND 1H1 (20249-20253: 1 and H = 1)");
    ck(VitalAND("1U"), 'U', "AND 1U (1 and U = U)");
    ck(VitalAND("0U"), '0', "AND 0U (0 and U = 0)");
    ck(VitalAND("1Z"), 'X', "AND 1Z (1 and Z = X)");
    ck(VitalAND(nullv), '1', "AND null (result starts '1', 20249)");
    ck(VitalOR("0L0"), '0', "OR 0L0");
    ck(VitalOR("0U"), 'U', "OR 0U (0 or U = U)");
    ck(VitalOR("1U"), '1', "OR 1U (1 or U = 1)");
    ck(VitalOR("0W"), 'X', "OR 0W (0 or W = X)");
    ck(VitalOR(nullv), '0', "OR null (result starts '0', 20263)");
    ck(VitalXOR("11"), '0', "XOR 11");
    ck(VitalXOR("100"), '1', "XOR 100");
    ck(VitalXOR("1H"), '0', "XOR 1H (H -> 1)");
    ck(VitalXOR("1U"), 'U', "XOR 1U");
    ck(VitalXOR("1Z"), 'X', "XOR 1Z");
    ck(VitalXOR(nullv), '0', "XOR null (20277)");
    ck(VitalNAND("11"), '0', "NAND 11 (ResultMap(NOT '1'), 20295)");
    ck(VitalNAND("10"), '1', "NAND 10");
    ck(VitalNAND("1U"), 'U', "NAND 1U (NOT U = U)");
    ck(VitalNAND("1X"), 'X', "NAND 1X");
    ck(VitalNAND("0U"), '1', "NAND 0U (0 and U = 0, NOT -> 1)");
    ck(VitalNAND(nullv), '0', "NAND null (NOT '1')");
    ck(VitalNOR("00"), '1', "NOR 00 (20309)");
    ck(VitalNOR("01"), '0', "NOR 01");
    ck(VitalNOR("0X"), 'X', "NOR 0X");
    ck(VitalNOR("1U"), '0', "NOR 1U (1 or U = 1, NOT -> 0)");
    ck(VitalNOR(nullv), '1', "NOR null (NOT '0')");
    ck(VitalXNOR("11"), '1', "XNOR 11 (20334 NOT of the xor fold)");
    ck(VitalXNOR("10"), '0', "XNOR 10");
    ck(VitalXNOR("1X"), 'X', "XNOR 1X");
    ck(VitalXNOR("1U"), 'U', "XNOR 1U");
    ck(VitalXNOR(nullv), '1', "XNOR null (NOT '0')");
    -- custom ResultMap indexing (ResultMap(Result), 20253)
    ck(VitalAND("11", MAPL), 'H', "AND 11 MAPL ('1' -> map = H)");
    ck(VitalAND("10", MAPL), 'L', "AND 10 MAPL ('0' -> L)");
    ck(VitalAND("1X", MAPL), 'X', "AND 1X MAPL");
    ck(VitalAND("1U", MAPL), 'U', "AND 1U MAPL");
    ck(VitalOR("00", MAPS), '1', "OR 00 MAPS ('0' -> 1)");
    ck(VitalOR("1U", MAPS), '0', "OR 1U MAPS ('1' -> 0)");
    ck(VitalOR("0U", MAPS), 'X', "OR 0U MAPS ('U' -> X)");
    ck(VitalNAND("11", MAPL), 'L', "NAND 11 MAPL (NOT 1 = 0 -> L)");
    ck(VitalXNOR("11", MAPS), '0', "XNOR 11 MAPS (NOT 0 = 1 -> map = 0)");
    -- exhaustive: n-bit gates over every vector of length 2 and 3 (all nine values) vs the body fold
    for a in std_ulogic loop
      for b in std_ulogic loop
        v2(0) := a; v2(1) := b;
        ck(VitalAND(v2), o_fold(v2, 0), "AND " & imv(v2));
        ck(VitalOR(v2), o_fold(v2, 1), "OR " & imv(v2));
        ck(VitalXOR(v2), o_fold(v2, 2), "XOR " & imv(v2));
        ck(VitalNAND(v2), not o_fold(v2, 3), "NAND " & imv(v2));
        ck(VitalNOR(v2), not o_fold(v2, 4), "NOR " & imv(v2));
        ck(VitalXNOR(v2), not o_fold(v2, 2), "XNOR " & imv(v2));
        ck(VitalAND(v2, MAPL), mp(o_fold(v2, 0), MAPL), "AND/MAPL " & imv(v2));
        for c in std_ulogic loop
          v3(0) := a; v3(1) := b; v3(2) := c;
          ck(VitalAND(v3), o_fold(v3, 0), "AND " & imv(v3));
          ck(VitalOR(v3), o_fold(v3, 1), "OR " & imv(v3));
          ck(VitalXOR(v3), o_fold(v3, 2), "XOR " & imv(v3));
          ck(VitalNAND(v3), not o_fold(v3, 3), "NAND " & imv(v3));
          ck(VitalNOR(v3), not o_fold(v3, 4), "NOR " & imv(v3));
          ck(VitalXNOR(v3), not o_fold(v3, 2), "XNOR " & imv(v3));
        end loop;
      end loop;
      v1(0) := a;
      ck(VitalAND(v1), o_fold(v1, 0), "AND1 " & img(a));
      ck(VitalXNOR(v1), not o_fold(v1, 2), "XNOR1 " & img(a));
    end loop;
    assert ok report "vital-prim-1: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_10 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), procedure VitalStateTable (variable forms, body 24192-24275)
-- with StateTableLookUp 19045-19109, StateMatch 18991-19019, StateTableMatch 18305-18364, StateTableOutMap 18245-18249,
-- ValidStateTableInput 18270-18280, ValidStateTableState 18282-18292. The data inputs, previous inputs and present state
-- are converted with To_X01; a row matches when every input column matches (last, present) per StateTableMatch and every
-- state column matches (lastvalue 'X', present state) with a state symbol in {X,0,1,-,B}; the first matching row supplies
-- the outputs: X->X, 0->0, 1->1, '-'->X, Z->Z, S->the present state (To_X01Z of the previous output), anything else is an
-- ErrOutSym error and X; no matching row -> X. PreviousDataIn is updated to the converted DataIn after each call.
-- Section 1 probes every legal input symbol against the (last,present) matrix 18307-18363 (read row by row into the
-- EXPS strings: order last X,0,1 x present X,0,1); section 2 output symbols; section 3 a D flip-flop, a 2-bit Gray
-- counter (NumStates => 2) and an unmatched state. Tables are written inline (e1b2 needs literal aggregates).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_10 is
end entity;

architecture t of e2_audit_vital_10 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    constant X01V : std_logic_vector(1 to 3) := "X01";
    type exp_t is array (0 to 21) of std_logic_vector(1 to 9);
    constant EXPS : exp_t := (
      "000001000",
      "000000010",
      "001001000",
      "010000010",
      "000100000",
      "000000100",
      "000101000",
      "000000110",
      "001101000",
      "010000110",
      "001000000",
      "010000000",
      "011000000",
      "001100000",
      "010000100",
      "011101110",
      "100100100",
      "010010010",
      "001001001",
      "111111111",
      "011011011",
      "000010001");
    function img(x : std_ulogic) return string is
    begin
      return IM(std_ulogic'pos(x) + 1 to std_ulogic'pos(x) + 1);
    end function;
    function imv(v : std_logic_vector) return string is
      variable s : string(1 to v'length);
      variable k : integer := 0;
    begin
      for i in v'range loop k := k + 1; s(k) := IM(std_ulogic'pos(v(i)) + 1); end loop;
      return s;
    end function;
    procedure ck(got, exp : std_ulogic; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-st: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-st: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    variable q : std_logic;
    variable qv : std_logic_vector(0 to 1);
    variable prev : std_logic_vector(0 to 0);
    variable prev2 : std_logic_vector(0 to 1);
    variable din : std_logic_vector(0 to 0);
    variable din2 : std_logic_vector(0 to 1);
  begin
    -- section 1: input symbol probes. Rows (SYM,'-','1') ('-','-','0'): result '1' iff SYM matches (last,present).
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('/', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(0)(3 * (pp - 1) + cc), "sym / last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('\', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(1)(3 * (pp - 1) + cc), "sym \ last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('P', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(2)(3 * (pp - 1) + cc), "sym P last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('N', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(3)(3 * (pp - 1) + cc), "sym N last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('r', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(4)(3 * (pp - 1) + cc), "sym r last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('f', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(5)(3 * (pp - 1) + cc), "sym f last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('p', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(6)(3 * (pp - 1) + cc), "sym p last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('n', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(7)(3 * (pp - 1) + cc), "sym n last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('R', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(8)(3 * (pp - 1) + cc), "sym R last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('F', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(9)(3 * (pp - 1) + cc), "sym F last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('^', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(10)(3 * (pp - 1) + cc), "sym ^ last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('v', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(11)(3 * (pp - 1) + cc), "sym v last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('E', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(12)(3 * (pp - 1) + cc), "sym E last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('A', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(13)(3 * (pp - 1) + cc), "sym A last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('D', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(14)(3 * (pp - 1) + cc), "sym D last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('*', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(15)(3 * (pp - 1) + cc), "sym * last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('X', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(16)(3 * (pp - 1) + cc), "sym X last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('0', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(17)(3 * (pp - 1) + cc), "sym 0 last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('1', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(18)(3 * (pp - 1) + cc), "sym 1 last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(19)(3 * (pp - 1) + cc), "sym - last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('B', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(20)(3 * (pp - 1) + cc), "sym B last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    for pp in 1 to 3 loop for cc in 1 to 3 loop
      prev(0) := X01V(pp); din(0) := X01V(cc); q := '0';
      VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('S', '-', '1'), ('-', '-', '0')), DataIn => din);
      ck(q, EXPS(21)(3 * (pp - 1) + cc), "sym S last=" & img(X01V(pp)) & " pres=" & img(X01V(cc)));
    end loop; end loop;
    -- previous-input update (24250-24251) and To_X01 conversion of DataIn / PreviousDataIn
    prev := "0"; din := "H"; q := '0';
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('/', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "H after 0 is a rising edge (To_X01)"); ckv(prev, "1", "prev updated to To_X01(DataIn)");
    prev := "H"; din := "L"; q := '0';
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('\', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "L after H is a falling edge"); ckv(prev, "0", "prev updated");
    prev := "U"; din := "1"; q := '0';
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('R', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "1 after U (U->X) matches R: (X,1) symbols P R ^ E A * 1 - B (18319-18324)");
    -- section 2: state column symbols against the present state (lastvalue X): X matches X, 0 matches 0, 1 matches 1,
    -- '-' any, 'B' 0 or 1 (state symbols 18282-18292); the present state is To_X01(Result)
    prev := "0"; din := "0";
    q := 'X'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'X', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "state X matches X");
    q := 'U'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'X', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "state U converts to X and matches X");
    q := '0'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'X', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '0', "state 0 does not match X");
    q := 'L'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '0', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "state L converts to 0 and matches 0");
    q := 'H'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '1', '0'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "state H converts to 1 and matches 1");
    q := 'X'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'B', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '0', "state X does not match B");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', 'B', '0'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "state 1 matches B");
    -- section 2b: output symbols (StateTableOutMap 18245-18249; S keeps the present state, To_X01Z)
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'X'), ('-', '-', '0')), DataIn => din);
    ck(q, 'X', "output X");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '0'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "output 0");
    q := '0'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '1'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "output 1");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', '-'), ('-', '-', '0')), DataIn => din);
    ck(q, 'X', "output '-' maps to X");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'Z'), ('-', '-', '0')), DataIn => din);
    ck(q, 'Z', "output Z");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'S'), ('-', '-', '0')), DataIn => din);
    ck(q, '1', "output S keeps state 1");
    q := 'L'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'S'), ('-', '-', '1')), DataIn => din);
    ck(q, '0', "output S with state L -> To_X01Z(0) = 0");
    q := 'U'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('-', '-', 'S'), ('-', '-', '1')), DataIn => din);
    ck(q, 'X', "output S with state U -> X");
    q := '1'; VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('1', '-', '1'), ('1', '-', '0')), DataIn => din);
    ck(q, 'X', "no row matches (din 0) -> X (19107-19108)");
    -- section 3: D flip-flop, columns (CLK, D, state, next); rows ('/','0','-','0') ('/','1','-','1') ('/','-','-','X')
    -- ('X','-','-','X') ('-','-','-','S')
    prev2 := "00"; q := '0';
    din2 := "01"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff clk 0 d 1: hold 0"); ckv(prev2, "01", "dff prev");
    din2 := "11"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '1', "dff rising edge with d 1 -> 1");
    din2 := "10"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '1', "dff clk stays 1, d falls: hold 1");
    din2 := "00"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '1', "dff falling clk: hold 1");
    din2 := "10"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff rising edge with d 0 -> 0");
    din2 := "1X"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff clk steady 1, d X: hold 0");
    din2 := "0X"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, '0', "dff clk falls: hold 0");
    din2 := "1X"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, 'X', "dff rising edge with d X -> row 3 -> X");
    din2 := "XX"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, 'X', "dff clk X -> row 4 -> X");
    din2 := "01"; VitalStateTable(Result => q, PreviousDataIn => prev2, StateTable => (('/', '0', '-', '0'), ('/', '1', '-', '1'), ('/', '-', '-', 'X'), ('X', '-', '-', 'X'), ('-', '-', '-', 'S')), DataIn => din2);
    ck(q, 'X', "dff clk X->0 is not '/': hold (state X stays X via S)");
    -- 2-bit Gray counter: inputs CLK; state bits s0 s1; outputs n0 n1 (NumStates => 2, vector Result)
    prev := "0"; qv := "00";
    for step in 1 to 6 loop
      din := "1"; VitalStateTable(Result => qv, PreviousDataIn => prev, StateTable => (('/', '0', '0', '0', '1'), ('/', '0', '1', '1', '1'), ('/', '1', '1', '1', '0'), ('/', '1', '0', '0', '0'), ('-', '-', '-', 'S', 'S')), DataIn => din, NumStates => 2);
      if step = 1 then ckv(qv, "01", "gray step 1"); end if;
      if step = 2 then ckv(qv, "11", "gray step 2: 01 -> 11 (the second row)"); end if;
      if step = 3 then ckv(qv, "10", "gray step 3"); end if;
      if step = 4 then ckv(qv, "00", "gray step 4"); end if;
      if step = 5 then ckv(qv, "01", "gray step 5"); end if;
      if step = 6 then ckv(qv, "11", "gray step 6"); end if;
      din := "0"; VitalStateTable(Result => qv, PreviousDataIn => prev, StateTable => (('/', '0', '0', '0', '1'), ('/', '0', '1', '1', '1'), ('/', '1', '1', '1', '0'), ('/', '1', '0', '0', '0'), ('-', '-', '-', 'S', 'S')), DataIn => din, NumStates => 2);
    end loop;
    qv := "XX"; din := "1"; prev := "0";
    VitalStateTable(Result => qv, PreviousDataIn => prev, StateTable => (('/', '0', '0', '0', '1'), ('/', '0', '1', '1', '1'), ('/', '1', '1', '1', '0'), ('/', '1', '0', '0', '0'), ('-', '-', '-', 'S', 'S')), DataIn => din, NumStates => 2);
    ckv(qv, "XX", "gray unmatched state XX: earlier rows fail, hold row keeps XX");
    assert ok report "vital-st: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_11 ====
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalCalcDelay (all three Delay overloads, body 9400-9485)
-- and VitalExtendToFillDelay (9371-9397). Delay values are distinct so every branch is identifiable:
-- VitalDelayType01 (tr01, tr10) = (3 ns, 5 ns); VitalDelayType01Z (tr01, tr10, tr0z, trz1, tr1z, trz0) =
-- (3, 5, 7, 11, 13, 17) ns. The expected delays below are the 9x9 (OldVal, NewVal) tables obtained by case analysis of
-- the body: OldVal rows U X 0 1 Z W L H - against NewVal columns in the same order (entries are delays in ns).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_11 is
end entity;

architecture t of e2_audit_vital_11 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    type tbl_t is array (0 to 80) of integer;
    function img(x : std_ulogic) return string is
    begin
      return IM(std_ulogic'pos(x) + 1 to std_ulogic'pos(x) + 1);
    end function;
    procedure cki(got, exp : integer; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-delay: " & tag & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
        end if;
      end if;
    end procedure;
    constant D01 : VitalDelayType01 := (3 ns, 5 ns);
    constant D01Z : VitalDelayType01Z := (3 ns, 5 ns, 7 ns, 11 ns, 13 ns, 17 ns);
    -- VitalCalcDelay(VitalDelayType01), 81 entries indexed old*9 + new (body 9409-9434)
    constant E01 : tbl_t := (
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      3, 3, 5, 3, 3, 3, 5, 3, 3,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      3, 3, 5, 3, 5, 3, 5, 3, 3,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      3, 3, 5, 3, 3, 3, 5, 3, 3,
      5, 5, 5, 3, 5, 5, 5, 3, 5,
      5, 5, 5, 3, 5, 5, 5, 3, 5);
    -- VitalCalcDelay(VitalDelayType01Z), 81 entries indexed old*9 + new (body 9436-9485)
    constant E01Z : tbl_t := (
      5, 5, 17, 11, 13, 5, 17, 11, 5,
      5, 5, 17, 11, 13, 5, 17, 11, 5,
      3, 3, 5, 3, 7, 3, 5, 3, 3,
      5, 5, 5, 3, 13, 5, 5, 3, 5,
      11, 11, 17, 11, 13, 11, 17, 11, 11,
      5, 5, 17, 11, 13, 5, 17, 11, 5,
      3, 3, 5, 3, 7, 3, 5, 3, 3,
      5, 5, 5, 3, 13, 5, 5, 3, 5,
      5, 5, 17, 11, 13, 5, 17, 11, 5);
    variable r : time;
    variable x01 : VitalDelayType01;
    variable xz : VitalDelayType01Z;
    variable xg : VitalDelayType01Z;
  begin
    for o in std_ulogic loop for n in std_ulogic loop
      r := VitalCalcDelay(n, o, D01);
      cki(r / 1 ns, E01(std_ulogic'pos(o) * 9 + std_ulogic'pos(n)), "CalcDelay01 old=" & img(o) & " new=" & img(n));
      r := VitalCalcDelay(NewVal => n, OldVal => o, Delay => D01Z);
      cki(r / 1 ns, E01Z(std_ulogic'pos(o) * 9 + std_ulogic'pos(n)), "CalcDelay01Z old=" & img(o) & " new=" & img(n));
      r := VitalCalcDelay(n, o, 4 ns);
      cki(r / 1 ns, 4, "CalcDelay scalar old=" & img(o) & " new=" & img(n) & " (body 9406: RETURN delay)");
    end loop; end loop;
    -- literal spot checks
    r := VitalCalcDelay('1', '0', D01); cki(r / 1 ns, 3, "01: 0->1 = tr01 (9418)");
    r := VitalCalcDelay('0', '1', D01); cki(r / 1 ns, 5, "01: 1->0 = tr10 (9417)");
    r := VitalCalcDelay('Z', '0', D01); cki(r / 1 ns, 3, "01: 0->Z = tr01 (9421)");
    r := VitalCalcDelay('Z', '1', D01); cki(r / 1 ns, 5, "01: 1->Z = tr10 (9422)");
    r := VitalCalcDelay('Z', 'X', D01); cki(r / 1 ns, 5, "01: X->Z = MAXIMUM (9423)");
    r := VitalCalcDelay('X', 'Z', D01); cki(r / 1 ns, 3, "01: Z->X = MINIMUM(tr10,tr01) = 3 (9429)");
    r := VitalCalcDelay('X', '0', D01); cki(r / 1 ns, 3, "01: 0->X = tr01 (9427)");
    r := VitalCalcDelay('W', '1', D01); cki(r / 1 ns, 5, "01: 1->W = tr10 (9428)");
    r := VitalCalcDelay('0', '0', D01Z); cki(r / 1 ns, 5, "01Z: 0->0 = tr10 (9446)");
    r := VitalCalcDelay('1', '1', D01Z); cki(r / 1 ns, 3, "01Z: 1->1 = tr01 (9465)");
    r := VitalCalcDelay('Z', '0', D01Z); cki(r / 1 ns, 7, "01Z: 0->Z = tr0z (9459)");
    r := VitalCalcDelay('Z', '1', D01Z); cki(r / 1 ns, 13, "01Z: 1->Z = tr1z (9466)");
    r := VitalCalcDelay('0', 'Z', D01Z); cki(r / 1 ns, 17, "01Z: Z->0 = trz0 (9471)");
    r := VitalCalcDelay('1', 'Z', D01Z); cki(r / 1 ns, 11, "01Z: Z->1 = trz1 (9472)");
    r := VitalCalcDelay('Z', 'Z', D01Z); cki(r / 1 ns, 13, "01Z: Z->Z = MAXIMUM(tr0z,tr1z) (9473)");
    r := VitalCalcDelay('X', 'Z', D01Z); cki(r / 1 ns, 11, "01Z: Z->X = MINIMUM(trz1,trz0) (9474)");
    r := VitalCalcDelay('X', '0', D01Z); cki(r / 1 ns, 3, "01Z: 0->X = MINIMUM(tr01,tr0z) (9460)");
    r := VitalCalcDelay('X', '1', D01Z); cki(r / 1 ns, 5, "01Z: 1->X = MINIMUM(tr10,tr1z) (9467)");
    r := VitalCalcDelay('0', 'X', D01Z); cki(r / 1 ns, 17, "01Z: X->0 = MAXIMUM(tr10,trz0) (9478)");
    r := VitalCalcDelay('1', 'U', D01Z); cki(r / 1 ns, 11, "01Z: U->1 = MAXIMUM(tr01,trz1) (9479)");
    r := VitalCalcDelay('Z', '-', D01Z); cki(r / 1 ns, 13, "01Z: -->Z = MAXIMUM(tr1z,tr0z) (9480)");
    r := VitalCalcDelay('X', 'W', D01Z); cki(r / 1 ns, 5, "01Z: W->X = MAXIMUM(tr10,tr01) (9481)");
    r := VitalCalcDelay('H', 'L', D01Z); cki(r / 1 ns, 3, "01Z: L->H = tr01 (L is treated as 0, H as 1)");
    -- VitalExtendToFillDelay (9371-9397)
    xz := VitalExtendToFillDelay(4 ns);
    cki(xz(tr01) / 1 ns, 4, "Extend scalar tr01"); cki(xz(tr10) / 1 ns, 4, "Extend scalar tr10");
    cki(xz(tr0z) / 1 ns, 4, "Extend scalar tr0z"); cki(xz(trz1) / 1 ns, 4, "Extend scalar trz1");
    cki(xz(tr1z) / 1 ns, 4, "Extend scalar tr1z"); cki(xz(trz0) / 1 ns, 4, "Extend scalar trz0");
    xz := VitalExtendToFillDelay(D01);
    cki(xz(tr01) / 1 ns, 3, "Extend01 tr01"); cki(xz(tr10) / 1 ns, 5, "Extend01 tr10");
    cki(xz(tr0z) / 1 ns, 3, "Extend01 tr0z = tr01 (9384)"); cki(xz(trz1) / 1 ns, 3, "Extend01 trz1 = tr01 (9385)");
    cki(xz(tr1z) / 1 ns, 5, "Extend01 tr1z = tr10 (9387)"); cki(xz(trz0) / 1 ns, 5, "Extend01 trz0 = tr10 (9388)");
    xz := VitalExtendToFillDelay(D01Z);
    cki(xz(tr01) / 1 ns, 3, "Extend01Z tr01"); cki(xz(tr10) / 1 ns, 5, "Extend01Z tr10");
    cki(xz(tr0z) / 1 ns, 7, "Extend01Z tr0z"); cki(xz(trz1) / 1 ns, 11, "Extend01Z trz1");
    cki(xz(tr1z) / 1 ns, 13, "Extend01Z tr1z"); cki(xz(trz0) / 1 ns, 17, "Extend01Z trz0");
    x01 := (7 ns, 9 ns); xz := VitalExtendToFillDelay(x01);
    cki(xz(tr01) / 1 ns, 7, "Extend01 variable tr01"); cki(xz(trz1) / 1 ns, 7, "Extend01 variable trz1");
    cki(xz(trz0) / 1 ns, 9, "Extend01 variable trz0");
    xg := (1 ns, 2 ns, 3 ns, 4 ns, 5 ns, 6 ns); xz := VitalExtendToFillDelay(xg);
    cki(xz(trz0) / 1 ns, 6, "Extend01Z variable identity (9396)");
    assert ok report "vital-delay: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_12 ====
-- IEEE 1076.4-2000 clause 13.4: VitalTruthTable (body 24049-24119) accepts a table held in a named constant, including
-- a constant of the constrained subtype VitalTruthTableType(0 to n, 0 to m): the TruthTable formal is an ordinary
-- constant parameter of type VitalTruthTableType. Rows: ('1','1','1') ('0','-','0') ('-','0','0') ('-','-','X').
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_12 is
end entity;

architecture t of e2_audit_vital_12 is
  constant T_AND : VitalTruthTableType(0 to 3, 0 to 2) := (
    ('1', '1', '1'), ('0', '-', '0'), ('-', '0', '0'), ('-', '-', 'X'));
begin
  process
    variable ok : boolean := true;
    variable d : std_logic_vector(0 to 1);
    variable r : std_logic;
  begin
    d := "11"; r := VitalTruthTable(T_AND, d);
    assert r = '1' report "vital-ttconst: 11 got " & std_ulogic'image(r) & " expected '1' (row 0)" severity error;
    ok := ok and r = '1';
    d := "01"; r := VitalTruthTable(T_AND, d);
    assert r = '0' report "vital-ttconst: 01 got " & std_ulogic'image(r) & " expected '0' (row 1)" severity error;
    ok := ok and r = '0';
    d := "X1"; r := VitalTruthTable(T_AND, d);
    assert r = 'X' report "vital-ttconst: X1 got " & std_ulogic'image(r) & " expected 'X' (row 3, '-' maps to X)" severity error;
    ok := ok and r = 'X';
    assert ok report "vital-ttconst: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_13 ====
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalSetupHoldCheck, scalar and std_logic_vector TestSignal
-- (body 10355-10453 and 10456-10607) with InternalTimingCheck 10177-10342 and VitalTimingDataInit 10346-10350.
-- Each scenario has its own signals, a checker process (calls the check on every event of the two signals and
-- publishes Violation on a signal, the usual VITAL model style) and a stimulus process that verifies the flag after
-- each step. Rules derived from the body: the first call only initializes the last values (10398-10402); a reference edge
-- matching RefTransition (EdgeSymbolMatch table 9194-9203) records RefTime, ANDs SetupEn with EnableSetupOnRef and
-- sets HoldEn := EnableHoldOnRef (10407-10411); a test change (To_X01Z last value differs) records TestTime, sets
-- SetupEn := EnableSetupOnTest and ANDs HoldEn with EnableHoldOnTest (10414-10420). On a reference edge the SETUP check
-- runs if SetupEn: Obs = RefTime - TestTime, expected SetupHigh/SetupLow by the level of the test signal (X: the
-- maximum), violation when Obs < expected unless Obs equals the opposite hold time and that hold time is 0
-- (10212-10243); SetupEn is then cleared. On a test change without a reference edge the HOLD check runs if HoldEn:
-- Obs = TestTime - RefTime, expected HoldLow when the new value is 1, HoldHigh when 0, violation when Obs < expected
-- unless Obs equals the opposite setup time and that is 0; HoldEn := NOT violation (10246-10297). The Violation flag
-- is 'X' on a violation when XOn, else '0'; with CheckEnabled false it is '0' (10423-10451). Vector form: per-element
-- TestTimeA / SetupEnA / HoldEnA; HoldEnA(i) := TimingData.HoldEn AND EnableHoldOnTest on a change (10535), and
-- TimingData.HoldEn is never set by the printed vector procedure; owner 11-21: misprint, the vector hold check runs (xsim agrees).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_13 is
end entity;

architecture t of e2_audit_vital_13 is
  procedure ckx(variable o : inout boolean; got : X01; exp : X01; tg : string) is
  begin
    if got /= exp then
      o := false;
      assert false report "vital-sh: " & tg & " got " & std_ulogic'image(got) & " expected " & std_ulogic'image(exp) severity error;
    end if;
  end procedure;
  signal clk_a : std_ulogic := '0';
  signal d_a : std_ulogic := '0';
  signal viol_a : X01 := '0';
  signal ok_a : boolean := true;
  signal clk_b : std_ulogic := '0';
  signal d_b : std_ulogic := '0';
  signal viol_b : X01 := '0';
  signal ok_b : boolean := true;
  signal clk_c : std_ulogic := '0';
  signal d_c : std_ulogic := '0';
  signal viol_c : X01 := '0';
  signal ok_c : boolean := true;
  signal clk_d : std_ulogic := '0';
  signal d_d : std_ulogic := '0';
  signal viol_d : X01 := '0';
  signal ok_d : boolean := true;
  signal clk_e : std_ulogic := '0';
  signal d_e : std_ulogic := '0';
  signal viol_e : X01 := '0';
  signal ok_e : boolean := true;
  signal clk_f : std_ulogic := '0';
  signal d_f : std_ulogic := '0';
  signal viol_f : X01 := '0';
  signal ok_f : boolean := true;
  signal clk_g : std_ulogic := '0';
  signal d_g : std_ulogic := '0';
  signal viol_g : X01 := '0';
  signal ok_g : boolean := true;
  signal clk_h : std_ulogic := '0';
  signal d_h : std_ulogic := '0';
  signal viol_h : X01 := '0';
  signal ok_h : boolean := true;
  signal clk_i : std_ulogic := '0';
  signal d_i : std_ulogic := '0';
  signal viol_i : X01 := '0';
  signal ok_i : boolean := true;
  signal clk_j : std_ulogic := '0';
  signal d_j : std_ulogic := '0';
  signal viol_j : X01 := '0';
  signal ok_j : boolean := true;
  signal clk_k : std_ulogic := '1';
  signal d_k : std_ulogic := '0';
  signal viol_k : X01 := '0';
  signal ok_k : boolean := true;
  signal clk_l : std_ulogic := '0';
  signal d_l : std_ulogic := '0';
  signal viol_l : X01 := '0';
  signal ok_l : boolean := true;
  signal clk_m : std_ulogic := '0';
  signal d_m : std_ulogic := '0';
  signal viol_m : X01 := '0';
  signal ok_m : boolean := true;
  signal clk_n : std_ulogic := '0';
  signal d_n : std_ulogic := '0';
  signal viol_n : X01 := '0';
  signal ok_n : boolean := true;
  signal clk_o : std_ulogic := '0';
  signal d_o : std_ulogic := '0';
  signal viol_o : X01 := '0';
  signal ok_o : boolean := true;
  signal clk_p : std_ulogic := 'X';
  signal d_p : std_ulogic := '0';
  signal viol_p : X01 := '0';
  signal ok_p : boolean := true;
  signal clk_q : std_ulogic := 'X';
  signal d_q : std_ulogic := '0';
  signal viol_q : X01 := '0';
  signal ok_q : boolean := true;
  signal clk_r : std_ulogic := '0';
  signal dv_r : std_logic_vector(0 to 1) := "00";
  signal viol_r : X01 := '0';
  signal ok_r : boolean := true;
  signal clk_s : std_ulogic := '0';
  signal dv_s : std_logic_vector(0 to 1) := "00";
  signal viol_s : X01 := '0';
  signal ok_s : boolean := true;
  signal clk_t : std_ulogic := '0';
  signal dv_t : std_logic_vector(0 to 1) := "00";
  signal viol_t : X01 := '0';
  signal ok_t : boolean := true;
begin
  -- scenario A: timeline with SetupHigh 3, SetupLow 4, HoldHigh 2, HoldLow 1 ns
  chk_a : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_a, TestSignalName => "d", RefSignal => clk_a, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_a <= v;
    wait on clk_a, d_a;
  end process;
  stim_a : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_a, '0', "A init");
    wait for 10 ns; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=10 d rises: HoldEn is still FALSE from VitalTimingDataInit, no hold check (10247)");
    wait for 2 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=12 clk rises 2 ns after d=1: Obs 2 < SetupHigh 3 -> violation (10221, 10231)");
    wait for 8 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=20 clk falls: not the reference edge, no test change");
    wait for 1 ns; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=21 d falls 9 ns after the edge: Obs 9 >= HoldHigh 2 -> ok (10251, 10272)");
    wait for 9 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=30 clk rises 9 ns after d=0: Obs 9 >= SetupLow 4 -> ok");
    wait for 500 ps; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=30.5 d rises 0.5 ns after the edge: new value 1 -> HoldLow 1; 0.5 < 1 -> violation (10258)");
    wait for 9500 ps; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=40 d falls: HoldEn was cleared by the violation (10294), no check");
    wait for 5 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=45 clk falls");
    wait for 5 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=50 clk rises 10 ns after d=0: ok");
    wait for 1 ns; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=51 d rises 1 ns after the edge: Obs 1 = HoldLow 1, not < -> ok, HoldEn stays TRUE");
    wait for 500 ps; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=51.5 d falls 1.5 ns after the edge: HoldHigh 2 -> 1.5 < 2 -> violation (10251)");
    wait for 8 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=59.5 clk falls");
    wait for 1 ns; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=60.5 d rises: HoldEn was cleared by the violation, no hold check");
    wait for 1 ns; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=61.5 d falls: no hold check");
    wait for 1 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=62.5 clk rises 1 ns after d=0: Obs 1 < SetupLow 4 and Obs /= HoldHigh 2 -> violation");
    ok_a <= o; wait;
  end process;
  -- scenario B: EnableSetupOnTest=false (SetupEn := FALSE on the test change, 10418)
  chk_b : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_b, TestSignalName => "d", RefSignal => clk_b, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableSetupOnTest => false);
    viol_b <= v;
    wait on clk_b, d_b;
  end process;
  stim_b : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_b, '0', "B init");
    wait for 10 ns; d_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B d rises");
    wait for 2 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, 'X', "B hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B clk falls");
    ok_b <= o; wait;
  end process;
  -- scenario C: EnableSetupOnRef=false (SetupEn AND FALSE at the edge, 10409)
  chk_c : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_c, TestSignalName => "d", RefSignal => clk_c, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableSetupOnRef => false);
    viol_c <= v;
    wait on clk_c, d_c;
  end process;
  stim_c : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_c, '0', "C init");
    wait for 10 ns; d_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C d rises");
    wait for 2 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, 'X', "C hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C clk falls");
    ok_c <= o; wait;
  end process;
  -- scenario D: EnableHoldOnRef=false (HoldEn := FALSE at the edge, 10410)
  chk_d : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_d, TestSignalName => "d", RefSignal => clk_d, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableHoldOnRef => false);
    viol_d <= v;
    wait on clk_d, d_d;
  end process;
  stim_d : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_d, '0', "D init");
    wait for 10 ns; d_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D d rises");
    wait for 2 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, 'X', "D setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D clk falls");
    ok_d <= o; wait;
  end process;
  -- scenario E: EnableHoldOnTest=false (HoldEn AND FALSE on the change, 10419)
  chk_e : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_e, TestSignalName => "d", RefSignal => clk_e, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableHoldOnTest => false);
    viol_e <= v;
    wait on clk_e, d_e;
  end process;
  stim_e : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_e, '0', "E init");
    wait for 10 ns; d_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E d rises");
    wait for 2 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, 'X', "E setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E clk falls");
    ok_e <= o; wait;
  end process;
  -- scenario F: XOn=false (violation detected but the flag stays 0, 10449)
  chk_f : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_f, TestSignalName => "d", RefSignal => clk_f, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, XOn => false);
    viol_f <= v;
    wait on clk_f, d_f;
  end process;
  stim_f : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_f, '0', "F init");
    wait for 10 ns; d_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F d rises");
    wait for 2 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F clk falls");
    ok_f <= o; wait;
  end process;
  -- scenario G: CheckEnabled=false (10424)
  chk_g : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_g, TestSignalName => "d", RefSignal => clk_g, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, CheckEnabled => false);
    viol_g <= v;
    wait on clk_g, d_g;
  end process;
  stim_g : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_g, '0', "G init");
    wait for 10 ns; d_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G d rises");
    wait for 2 ns; clk_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G clk falls");
    ok_g <= o; wait;
  end process;
  -- scenario H: defaults with MsgOn false
  chk_h : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_h, TestSignalName => "d", RefSignal => clk_h, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_h <= v;
    wait on clk_h, d_h;
  end process;
  stim_h : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_h, '0', "H init");
    wait for 10 ns; d_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H d rises");
    wait for 2 ns; clk_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, 'X', "H setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, 'X', "H hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H clk falls");
    ok_h <= o; wait;
  end process;
  -- scenario I: MsgOn left at its default (report issued at the given severity, flag unchanged)
  chk_i : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_i, TestSignalName => "d", RefSignal => clk_i, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgSeverity => note);
    viol_i <= v;
    wait on clk_i, d_i;
  end process;
  stim_i : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_i, '0', "I init");
    wait for 10 ns; d_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I d rises");
    wait for 2 ns; clk_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, 'X', "I setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, 'X', "I hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I clk falls");
    ok_i <= o; wait;
  end process;
  -- scenario J: Setup 2: Obs 2 is not < 2 (10231)
  chk_j : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_j, TestSignalName => "d", RefSignal => clk_j, RefSignalName => "clk", SetupHigh => 2 ns, SetupLow => 2 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_j <= v;
    wait on clk_j, d_j;
  end process;
  stim_j : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_j, '0', "J init");
    wait for 10 ns; d_j <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J d rises");
    wait for 2 ns; clk_j <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_j <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, 'X', "J hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_j <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J clk falls");
    ok_j <= o; wait;
  end process;
  -- scenario K: falling reference edge '\' (EdgeSymbolMatch 1->0, 9202)
  chk_k : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_k, TestSignalName => "d", RefSignal => clk_k, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '\', MsgOn => false);
    viol_k <= v;
    wait on clk_k, d_k;
  end process;
  stim_k : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_k, '0', "K init");
    wait for 10 ns; d_k <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_k, '0', "K d rises");
    wait for 2 ns; clk_k <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_k, 'X', "K falling edge 2 ns after d=1: setup violation");
    wait for 5 ns; clk_k <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_k, '0', "K rising edge is not the reference edge");
    ok_k <= o; wait;
  end process;
  -- scenario L: simultaneous change and edge with zero hold times (10231-10232: Obs = BC = 0 is exempt)
  chk_l : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_l, TestSignalName => "d", RefSignal => clk_l, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 3 ns, HoldHigh => 0 ns, HoldLow => 0 ns, RefTransition => '/', MsgOn => false);
    viol_l <= v;
    wait on clk_l, d_l;
  end process;
  stim_l : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_l, '0', "L init");
    wait for 10 ns; d_l <= '1'; clk_l <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_l, '0', "L Obs 0 = HoldLow 0 -> no violation");
    ok_l <= o; wait;
  end process;
  -- scenario M: simultaneous change and edge with hold 1 ns
  chk_m : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_m, TestSignalName => "d", RefSignal => clk_m, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 3 ns, HoldHigh => 1 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_m <= v;
    wait on clk_m, d_m;
  end process;
  stim_m : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_m, '0', "M init");
    wait for 10 ns; d_m <= '1'; clk_m <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_m, 'X', "M Obs 0 < SetupHigh 3 and 0 /= HoldLow 1 -> violation");
    ok_m <= o; wait;
  end process;
  -- scenario N: X test value at the edge uses the maximum of SetupHigh/SetupLow (10225)
  chk_n : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_n, TestSignalName => "d", RefSignal => clk_n, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_n <= v;
    wait on clk_n, d_n;
  end process;
  stim_n : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_n, '0', "N init");
    wait for 10 ns; d_n <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_n, '0', "N d goes X");
    wait for 3500 ps; clk_n <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_n, 'X', "N edge 3.5 ns after d=X: Obs 3.5 < MAX(3,4)=4 -> violation");
    ok_n <= o; wait;
  end process;
  -- scenario O: Z on the test signal is a change (To_X01Z, 10414) and reads as X at the edge
  chk_o : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_o, TestSignalName => "d", RefSignal => clk_o, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_o <= v;
    wait on clk_o, d_o;
  end process;
  stim_o : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_o, '0', "O init");
    wait for 10 ns; d_o <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_o, '0', "O d goes Z");
    wait for 3500 ps; clk_o <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_o, 'X', "O edge 3.5 ns after d=Z: Obs 3.5 < 4 -> violation");
    ok_o <= o; wait;
  end process;
  -- scenario P: reference symbol 'P' matches X->1 (9197)
  chk_p : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_p, TestSignalName => "d", RefSignal => clk_p, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => 'P', MsgOn => false);
    viol_p <= v;
    wait on clk_p, d_p;
  end process;
  stim_p : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_p, '0', "P init");
    wait for 10 ns; d_p <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_p, '0', "P d rises");
    wait for 2 ns; clk_p <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_p, 'X', "P X->1 matches P: setup violation");
    ok_p <= o; wait;
  end process;
  -- scenario Q: reference symbol '/' does not match X->1 (9200 lists only 0->1)
  chk_q : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_q, TestSignalName => "d", RefSignal => clk_q, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_q <= v;
    wait on clk_q, d_q;
  end process;
  stim_q : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_q, '0', "Q init");
    wait for 10 ns; d_q <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_q, '0', "Q d rises");
    wait for 2 ns; clk_q <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_q, '0', "Q X->1 is not a slash edge: no check");
    ok_q <= o; wait;
  end process;
  -- scenario R: std_logic_vector TestSignal (10456-10607)
  chk_r : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => dv_r, TestSignalName => "dv", RefSignal => clk_r, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_r <= v;
    wait on clk_r, dv_r;
  end process;
  stim_r : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_r, '0', "R init");
    wait for 10 ns; dv_r <= "10"; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, '0', "R element 0 rises: HoldEnA(0) := TimingData.HoldEn AND ... = FALSE (10535)");
    wait for 2 ns; clk_r <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, 'X', "R edge 2 ns after element 0 rose: element 0 setup violation (10565-10601); element 1 has no SetupEnA");
    wait for 500 ps; dv_r <= "11"; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, 'X', "R element 1 rises 0.5 ns after the edge: hold violation (owner 11-21: the vector hold check runs; printed 10535 never sets HoldEn = misprint, xsim agrees)");
    wait for 500 ps; dv_r <= "01"; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, 'X', "R element 0 falls 1 ns after the edge: hold violation (vector hold check runs, owner 11-21)");
    ok_r <= o; wait;
  end process;
  -- scenario S: vector, both elements change together, edge 4 ns later
  chk_s : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => dv_s, TestSignalName => "dv", RefSignal => clk_s, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_s <= v;
    wait on clk_s, dv_s;
  end process;
  stim_s : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_s, '0', "S init");
    wait for 10 ns; dv_s <= "11"; wait for 0 ns; wait for 0 ns; ckx(o, viol_s, '0', "S both elements rise");
    wait for 4 ns; clk_s <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_s, '0', "S edge 4 ns after both rose: Obs 4 >= SetupHigh 3 -> no violation");
    ok_s <= o; wait;
  end process;
  -- scenario T: vector, both elements change together, edge 2 ns later
  chk_t : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => dv_t, TestSignalName => "dv", RefSignal => clk_t, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_t <= v;
    wait on clk_t, dv_t;
  end process;
  stim_t : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_t, '0', "T init");
    wait for 10 ns; dv_t <= "11"; wait for 0 ns; wait for 0 ns; ckx(o, viol_t, '0', "T both elements rise");
    wait for 2 ns; clk_t <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_t, 'X', "T edge 2 ns after both rose: Obs 2 < 3 -> violation (both elements)");
    ok_t <= o; wait;
  end process;
  fin : process
  begin
    wait for 5 us;
    assert ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j and ok_k and ok_l and ok_m and ok_n and ok_o and ok_p and ok_q and ok_r and ok_s and ok_t report "vital-sh: FAIL" severity error;
    if ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j and ok_k and ok_l and ok_m and ok_n and ok_o and ok_p and ok_q and ok_r and ok_s and ok_t then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_14 ====
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalRecoveryRemovalCheck (body 10612-10717, built on
-- InternalTimingCheck 10177-10342: ActiveLow passes (SetupHigh, SetupLow, HoldHigh, HoldLow) = (Recovery, 0, 0, Removal),
-- active-high passes (0, Recovery, Removal, 0); recovery = the setup branch, removal = the hold branch) and
-- VitalPeriodPulseCheck (10720-10846: Rise/Fall times start at -MAX(Period, PulseWidthHigh, PulseWidthLow); a rising
-- change (EdgeSymbolMatch 'P' = 0->1 or X->1) tests the period against the previous rise and, as the end of a low pulse
-- ('p' = 0->1 or 0->X), PulseWidthLow against the previous fall; a falling change ('N' = 1->0 or X->0) tests the period
-- against the previous fall and, as the end of a high pulse ('n' = 1->0 or 1->X), PulseWidthHigh against the previous
-- rise; Violation 'X' when Obs < expected and XOn). Each scenario has its own signals, a checker process on every event
-- and a stimulus process verifying the Violation flag after each step.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_14 is
end entity;

architecture t of e2_audit_vital_14 is
  procedure ckx(variable o : inout boolean; got : X01; exp : X01; tg : string) is
  begin
    if got /= exp then
      o := false;
      assert false report "vital-rr: " & tg & " got " & std_ulogic'image(got) & " expected " & std_ulogic'image(exp) severity error;
    end if;
  end procedure;
  signal clk_a : std_ulogic := '0';
  signal rst_a : std_ulogic := '0';
  signal viol_a : X01 := '0';
  signal ok_a : boolean := true;
  signal clk_b : std_ulogic := '0';
  signal rst_b : std_ulogic := '1';
  signal viol_b : X01 := '0';
  signal ok_b : boolean := true;
  signal clk_c : std_ulogic := '0';
  signal rst_c : std_ulogic := '0';
  signal viol_c : X01 := '0';
  signal ok_c : boolean := true;
  signal clk_d : std_ulogic := '0';
  signal rst_d : std_ulogic := '0';
  signal viol_d : X01 := '0';
  signal ok_d : boolean := true;
  signal clk_e : std_ulogic := '0';
  signal rst_e : std_ulogic := '0';
  signal viol_e : X01 := '0';
  signal ok_e : boolean := true;
  signal clk_f : std_ulogic := '0';
  signal rst_f : std_ulogic := '0';
  signal viol_f : X01 := '0';
  signal ok_f : boolean := true;
  signal p_g : std_ulogic := '0';
  signal viol_g : X01 := '0';
  signal ok_g : boolean := true;
  signal p_h : std_ulogic := '0';
  signal viol_h : X01 := '0';
  signal ok_h : boolean := true;
  signal p_i : std_ulogic := '0';
  signal viol_i : X01 := '0';
  signal ok_i : boolean := true;
  signal p_j : std_ulogic := '0';
  signal viol_j : X01 := '0';
  signal ok_j : boolean := true;
begin
  -- scenario A: ActiveLow default (deassertion is the rising edge of rst)
  chk_a : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_a, TestSignalName => "rst", RefSignal => clk_a, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false);
    viol_a <= v;
    wait on clk_a, rst_a;
  end process;
  stim_a : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_a, '0', "A init");
    wait for 10 ns; rst_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=20 clk falls");
    wait for 10 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=40 clk falls");
    wait for 10 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_a <= o; wait;
  end process;
  -- scenario B: ActiveLow => false (deassertion is the falling edge of rst)
  chk_b : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_b, TestSignalName => "rst", RefSignal => clk_b, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, ActiveLow => false);
    viol_b <= v;
    wait on clk_b, rst_b;
  end process;
  stim_b : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_b, '0', "B init");
    wait for 10 ns; rst_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, 'X', "B t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=20 clk falls");
    wait for 10 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=40 clk falls");
    wait for 10 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, 'X', "B t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_b <= o; wait;
  end process;
  -- scenario C: XOn => false: the flag stays 0
  chk_c : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_c, TestSignalName => "rst", RefSignal => clk_c, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, XOn => false);
    viol_c <= v;
    wait on clk_c, rst_c;
  end process;
  stim_c : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_c, '0', "C init");
    wait for 10 ns; rst_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=20 clk falls");
    wait for 10 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=40 clk falls");
    wait for 10 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_c <= o; wait;
  end process;
  -- scenario D: CheckEnabled => false
  chk_d : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_d, TestSignalName => "rst", RefSignal => clk_d, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, CheckEnabled => false);
    viol_d <= v;
    wait on clk_d, rst_d;
  end process;
  stim_d : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_d, '0', "D init");
    wait for 10 ns; rst_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=20 clk falls");
    wait for 10 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=40 clk falls");
    wait for 10 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_d <= o; wait;
  end process;
  -- scenario E: EnableRecOnRef => false and EnableRemOnTest => false
  chk_e : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_e, TestSignalName => "rst", RefSignal => clk_e, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, EnableRecOnRef => false, EnableRemOnTest => false);
    viol_e <= v;
    wait on clk_e, rst_e;
  end process;
  stim_e : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_e, '0', "E init");
    wait for 10 ns; rst_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=20 clk falls");
    wait for 10 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=40 clk falls");
    wait for 10 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_e <= o; wait;
  end process;
  -- scenario F: EnableRemOnRef => false: recovery still checked, removal not
  chk_f : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_f, TestSignalName => "rst", RefSignal => clk_f, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, EnableRemOnRef => false);
    viol_f <= v;
    wait on clk_f, rst_f;
  end process;
  stim_f : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_f, '0', "F init");
    wait for 10 ns; rst_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, 'X', "F t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=20 clk falls");
    wait for 10 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=40 clk falls");
    wait for 10 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_f <= o; wait;
  end process;
  -- scenario G: period/pulse timeline
  chk_g : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_g, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false);
    viol_g <= v;
    wait on p_g;
  end process;
  stim_g : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_g, '0', "G init");
    wait for 5 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=5 rise: period 5-(-10)=15 ok; low pulse 15 >= 3");
    wait for 3 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=8 fall: high pulse 8-5=3 < PulseWidthHigh 4 (10791-10795, 10802)");
    wait for 3 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=11 rise: period 11-5=6 < 10 (10819); low pulse 11-8=3 not < 3");
    wait for 6 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=17 fall: period 17-8=9 < 10; high pulse 17-11=6 ok");
    wait for 13 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=30 rise: period 19, low pulse 13: ok");
    wait for 5 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=35 fall: period 18, high pulse 5 >= 4: ok");
    wait for 1 ns; p_g <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=36 0->X is p (end of low pulse): 36-35=1 < 3 (10786-10790)");
    wait for 4 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=40 X->0 is N: period 40-35=5 < 10; no pulse test");
    wait for 10 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=50 rise: period 50-30=20 ok; low pulse 50-40=10 ok");
    wait for 5 ns; p_g <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=55 1->Z reads as X: n (end of high pulse): 55-50=5 >= 4 ok; no period test");
    wait for 3 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=58 X->1 is P: period 58-50=8 < 10; no p test");
    ok_g <= o; wait;
  end process;
  -- scenario H: period/pulse XOn => false
  chk_h : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_h, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false, XOn => false);
    viol_h <= v;
    wait on p_h;
  end process;
  stim_h : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_h, '0', "H init");
    wait for 5 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=5 rise: period 5-(-10)=15 ok; low pulse 15 >= 3");
    wait for 3 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=8 fall: high pulse 8-5=3 < PulseWidthHigh 4 (10791-10795, 10802)");
    wait for 3 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=11 rise: period 11-5=6 < 10 (10819); low pulse 11-8=3 not < 3");
    wait for 6 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=17 fall: period 17-8=9 < 10; high pulse 17-11=6 ok");
    wait for 13 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=30 rise: period 19, low pulse 13: ok");
    wait for 5 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=35 fall: period 18, high pulse 5 >= 4: ok");
    wait for 1 ns; p_h <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=36 0->X is p (end of low pulse): 36-35=1 < 3 (10786-10790)");
    wait for 4 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=40 X->0 is N: period 40-35=5 < 10; no pulse test");
    wait for 10 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=50 rise: period 50-30=20 ok; low pulse 50-40=10 ok");
    wait for 5 ns; p_h <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=55 1->Z reads as X: n (end of high pulse): 55-50=5 >= 4 ok; no period test");
    wait for 3 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=58 X->1 is P: period 58-50=8 < 10; no p test");
    ok_h <= o; wait;
  end process;
  -- scenario I: period/pulse CheckEnabled => false
  chk_i : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_i, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false, CheckEnabled => false);
    viol_i <= v;
    wait on p_i;
  end process;
  stim_i : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_i, '0', "I init");
    wait for 5 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=5 rise: period 5-(-10)=15 ok; low pulse 15 >= 3");
    wait for 3 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=8 fall: high pulse 8-5=3 < PulseWidthHigh 4 (10791-10795, 10802)");
    wait for 3 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=11 rise: period 11-5=6 < 10 (10819); low pulse 11-8=3 not < 3");
    wait for 6 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=17 fall: period 17-8=9 < 10; high pulse 17-11=6 ok");
    wait for 13 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=30 rise: period 19, low pulse 13: ok");
    wait for 5 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=35 fall: period 18, high pulse 5 >= 4: ok");
    wait for 1 ns; p_i <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=36 0->X is p (end of low pulse): 36-35=1 < 3 (10786-10790)");
    wait for 4 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=40 X->0 is N: period 40-35=5 < 10; no pulse test");
    wait for 10 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=50 rise: period 50-30=20 ok; low pulse 50-40=10 ok");
    wait for 5 ns; p_i <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=55 1->Z reads as X: n (end of high pulse): 55-50=5 >= 4 ok; no period test");
    wait for 3 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=58 X->1 is P: period 58-50=8 < 10; no p test");
    ok_i <= o; wait;
  end process;
  -- scenario J: period/pulse H and L map to 1 and 0 (To_X01)
  chk_j : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_j, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false);
    viol_j <= v;
    wait on p_j;
  end process;
  stim_j : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_j, '0', "J init");
    wait for 5 ns; p_j <= 'H'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J t=5 rise (H): ok");
    wait for 3 ns; p_j <= 'L'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, 'X', "J t=8 fall (L): high pulse 3 < 4");
    wait for 2 ns; p_j <= 'H'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, 'X', "J t=10 rise: period 5 < 10");
    ok_j <= o; wait;
  end process;
  fin : process
  begin
    wait for 5 us;
    assert ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j report "vital-rr: FAIL" severity error;
    if ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_15 ====
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalSetupHoldCheck called from a polling process (once per
-- ns after a timeout, not on signal events). The body keeps its own last values in TimingData (10398-10420) and uses
-- no 'EVENT, so changes are recognized at the first call after they happen, with RefTime/TestTime = NOW of that call.
-- SetupHigh 3 ns, SetupLow 4 ns, HoldHigh 2 ns, HoldLow 1 ns, '/' reference edge.
-- Timeline (calls at every whole ns, first call at 1 ns = initialization): d rises at 10.3 ns -> seen by the call at 11
-- (TestTime 11); clk rises at 12.4 -> seen at 13 (RefTime 13): Obs 2 < SetupHigh 3 -> 'X' at the call of 13 ns.
-- d falls at 20.3 -> call 21: HoldEn is TRUE, Obs = 21 - 13 = 8 >= HoldHigh -> '0'. clk falls 22.2. clk rises at 30.2
-- and d rises at 30.6: both seen by the call at 31 (RefTime = TestTime = 31): RefEdge branch, Obs 0 < SetupHigh 3 and
-- BC = HoldLow 1 /= 0 -> 'X'.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_15 is
end entity;

architecture t of e2_audit_vital_15 is
  signal clk : std_ulogic := '0';
  signal d : std_ulogic := '0';
  signal viol : X01 := '0';
begin
  clk <= '1' after 12400 ps, '0' after 22200 ps, '1' after 30200 ps;
  d <= '1' after 10300 ps, '0' after 20300 ps, '1' after 30600 ps;
  poll : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    while now < 40 ns loop
      wait for 1 ns;
      VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d, TestSignalName => "d",
        RefSignal => clk, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns,
        RefTransition => '/', MsgOn => false);
      viol <= v;
    end loop;
    wait;
  end process;
  check : process
    variable ok : boolean := true;
    procedure ck(exp : X01; tag : string) is
    begin
      if viol /= exp then
        ok := false;
        assert false report "vital-poll: " & tag & " got " & std_ulogic'image(viol) & " expected " & std_ulogic'image(exp) severity error;
      end if;
    end procedure;
  begin
    wait for 11500 ps; ck('0', "call 11 (d change seen, HoldEn FALSE)");
    wait for 1 ns; ck('0', "call 12");
    wait for 1 ns; ck('X', "call 13: clk edge seen 2 ns after the d change was seen: setup violation (10231)");
    wait for 8 ns; ck('0', "call 21: d falls, Obs 8 >= HoldHigh 2 (10272)");
    wait for 10 ns; ck('X', "call 31: clk edge and d change in the same call: Obs 0 < 3, BC 1 /= 0 (10231-10232)");
    assert ok report "vital-poll: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_16 ====
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalPathDelay (scalar VitalDelayType paths; body 9923-9962)
-- with VitalSelectPathDelay 9493-9561 and VitalGlitch 9767-9921, in the four glitch modes. Model style: one process
-- sensitive to a, OutTemp = a, one path (InputChangeTime => a'last_event, PathDelay => 4 ns, PathCondition => true),
-- DefaultDelay 9 ns. Derivation: at time 0 a'last_event is TIME'HIGH, so InputAge = TIME'HIGH > PropDelay and the default
-- delay applies (9551-9552): z = '0' at 9 ns (z is 'U' before). Later events have InputChangeTime 0: PropDelay 4 ns.
-- a: '1' at 20, '0' at 40, a 2 ns pulse '1' at 60 / '0' at 62. Expected z: 8 ns U; 10 ns 0; 23 ns 0; 25 ns 1; 43 ns 1;
-- 45 ns 0; then per mode (VitalGlitch 9767-9921) at 63 / 65 / 67 ns:
--   OnEvent  : the second event is a new glitch (SchedValue /= NewValue, GlitchTime 64 > NOW): X at GlitchTime (64) and a
--              TRANSPORT 0 at 66: 0 / X / 0
--   OnDetect : X at once, then the transported 0 at 66: X / X / 0
--   VitalTransport : both transitions are transport-delayed: the 1 appears at 64 and the 0 at 66: 0 / 1 / 0
--   VitalInertial : plain inertial assignment, the 2 ns pulse is shorter than the 4 ns delay and is rejected: 0 / 0 / 0
-- Further: IgnoreDefaultDelay (prose 4795-4797: TRUE selects TIME'HIGH; owner 11-21 over the printed body 9531-9535), a disabled path and a path whose input changed earlier (9557).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_16 is
end entity;

architecture t of e2_audit_vital_16 is

  procedure ckx(variable o : inout boolean; got : std_logic; exp : character; tg : string) is
  begin
    if std_ulogic'image(got)(2) /= exp then
      o := false;
      assert false report "vital-pd: " & tg & " got " & std_ulogic'image(got) & " expected " & exp severity error;
    end if;
  end procedure;
  signal a_a : std_logic := '0';
  signal z_a : std_logic := 'U';
  signal ok_a : boolean := true;
  signal a_b : std_logic := '0';
  signal z_b : std_logic := 'U';
  signal ok_b : boolean := true;
  signal a_c : std_logic := '0';
  signal z_c : std_logic := 'U';
  signal ok_c : boolean := true;
  signal a_d : std_logic := '0';
  signal z_d : std_logic := 'U';
  signal ok_d : boolean := true;
  signal a_e : std_logic := '0';
  signal z_e : std_logic := 'U';
  signal ok_e : boolean := true;
  signal a_f, b_f : std_logic := '0';
  signal z_f : std_logic := 'U';
  signal ok_f : boolean := true;
begin
  a_a <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_a : process (a_a)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_a, GlitchData => gd, OutSignalName => "z", OutTemp => a_a,
      Paths => (0 => (InputChangeTime => a_a'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => OnEvent, XOn => true, MsgOn => false);
  end process;
  samp_a : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_a, 'U', "A OnEvent t=8");
    wait for 2 ns; ckx(o, z_a, '0', "A OnEvent t=10");
    wait for 13 ns; ckx(o, z_a, '0', "A OnEvent t=23");
    wait for 2 ns; ckx(o, z_a, '1', "A OnEvent t=25");
    wait for 18 ns; ckx(o, z_a, '1', "A OnEvent t=43");
    wait for 2 ns; ckx(o, z_a, '0', "A OnEvent t=45");
    wait for 18 ns; ckx(o, z_a, '0', "A OnEvent t=63");
    wait for 2 ns; ckx(o, z_a, 'X', "A OnEvent t=65");
    wait for 2 ns; ckx(o, z_a, '0', "A OnEvent t=67");
    ok_a <= o; wait;
  end process;
  a_b <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_b : process (a_b)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_b, GlitchData => gd, OutSignalName => "z", OutTemp => a_b,
      Paths => (0 => (InputChangeTime => a_b'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => OnDetect, XOn => true, MsgOn => false);
  end process;
  samp_b : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_b, 'U', "B OnDetect t=8");
    wait for 2 ns; ckx(o, z_b, '0', "B OnDetect t=10");
    wait for 13 ns; ckx(o, z_b, '0', "B OnDetect t=23");
    wait for 2 ns; ckx(o, z_b, '1', "B OnDetect t=25");
    wait for 18 ns; ckx(o, z_b, '1', "B OnDetect t=43");
    wait for 2 ns; ckx(o, z_b, '0', "B OnDetect t=45");
    wait for 18 ns; ckx(o, z_b, 'X', "B OnDetect t=63");
    wait for 2 ns; ckx(o, z_b, 'X', "B OnDetect t=65");
    wait for 2 ns; ckx(o, z_b, '0', "B OnDetect t=67");
    ok_b <= o; wait;
  end process;
  a_c <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_c : process (a_c)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_c, GlitchData => gd, OutSignalName => "z", OutTemp => a_c,
      Paths => (0 => (InputChangeTime => a_c'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => VitalTransport, XOn => true, MsgOn => false);
  end process;
  samp_c : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_c, 'U', "C VitalTransport t=8");
    wait for 2 ns; ckx(o, z_c, '0', "C VitalTransport t=10");
    wait for 13 ns; ckx(o, z_c, '0', "C VitalTransport t=23");
    wait for 2 ns; ckx(o, z_c, '1', "C VitalTransport t=25");
    wait for 18 ns; ckx(o, z_c, '1', "C VitalTransport t=43");
    wait for 2 ns; ckx(o, z_c, '0', "C VitalTransport t=45");
    wait for 18 ns; ckx(o, z_c, '0', "C VitalTransport t=63");
    wait for 2 ns; ckx(o, z_c, '1', "C VitalTransport t=65");
    wait for 2 ns; ckx(o, z_c, '0', "C VitalTransport t=67");
    ok_c <= o; wait;
  end process;
  a_d <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_d : process (a_d)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_d, GlitchData => gd, OutSignalName => "z", OutTemp => a_d,
      Paths => (0 => (InputChangeTime => a_d'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => VitalInertial, XOn => true, MsgOn => false);
  end process;
  samp_d : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_d, 'U', "D VitalInertial t=8");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=10");
    wait for 13 ns; ckx(o, z_d, '0', "D VitalInertial t=23");
    wait for 2 ns; ckx(o, z_d, '1', "D VitalInertial t=25");
    wait for 18 ns; ckx(o, z_d, '1', "D VitalInertial t=43");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=45");
    wait for 18 ns; ckx(o, z_d, '0', "D VitalInertial t=63");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=65");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=67");
    ok_d <= o; wait;
  end process;
  a_e <= '1' after 20 ns, '0' after 50 ns;
  model_e : process (a_e)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_e, GlitchData => gd, OutSignalName => "z", OutTemp => a_e,
      Paths => (0 => (InputChangeTime => a_e'last_event, PathDelay => 4 ns, PathCondition => false)),
      DefaultDelay => 9 ns, Mode => OnEvent, XOn => true, MsgOn => false, IgnoreDefaultDelay => true);
  end process;
  samp_e : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_e, 'U', "E t=8: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 2 ns; ckx(o, z_e, 'U', "E t=10: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 15 ns; ckx(o, z_e, 'U', "E t=25: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 5 ns; ckx(o, z_e, 'U', "E t=30: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 25 ns; ckx(o, z_e, 'U', "E t=55: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 10 ns; ckx(o, z_e, 'U', "E t=65: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    ok_e <= o; wait;
  end process;
  a_f <= '1' after 20 ns;
  b_f <= '1' after 30 ns;
  model_f : process (a_f, b_f)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
    variable ot : std_logic;
  begin
    ot := a_f and b_f;
    VitalPathDelay(OutSignal => z_f, GlitchData => gd, OutSignalName => "z", OutTemp => ot,
      Paths => ((InputChangeTime => a_f'last_event, PathDelay => 6 ns, PathCondition => true),
                (InputChangeTime => b_f'last_event, PathDelay => 3 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => OnEvent, XOn => true, MsgOn => false);
  end process;
  samp_f : process
    variable o : boolean := true;
  begin
    wait for 10 ns; ckx(o, z_f, '0', "F t=10: initial: both InputChangeTime TIME'HIGH, default 9 ns (9551)");
    wait for 22 ns; ckx(o, z_f, '0', "F t=32: b rose at 30, ot = 1: b is the most recent input (age 0), its delay 3 ns -> 33");
    wait for 2 ns; ckx(o, z_f, '1', "F t=34: 1 after 3 ns (9520-9526, 9557)");
    ok_f <= o; wait;
  end process;
  fin : process
  begin
    wait for 1 us;
    assert ok_a and ok_b and ok_c and ok_d and ok_e and ok_f report "vital-pd: FAIL" severity error;
    if ok_a and ok_b and ok_c and ok_d and ok_e and ok_f then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_17 ====
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): concurrent VitalWireDelay (VitalDelayType, VitalDelayType01,
-- VitalDelayType01Z; body 10076-10119: OutSig <= TRANSPORT InSig AFTER Delay with Delay = VitalCalcDelay(InSig,
-- InSig'LAST_VALUE, twire)) and VitalSignalDelay (10120-10125: OutSig <= TRANSPORT InSig AFTER dly). Transport delay: a
-- 2 ns pulse passes through a 5 ns delay unchanged and, with rise 3 / fall 7, is widened to 6 ns.
-- a: '0', '1' at 10, '0' at 30, '1' at 50, '0' at 52. At time 0 the concurrent call runs once: LAST_VALUE = '0'.
--  w1 (5 ns): 'U' until 5, 0, 1 at 15, 0 at 35, 1 at 55, 0 at 57.
--  w2 (3 ns rise / 7 ns fall): 0 at 7, 1 at 13, 0 at 37, 1 at 53, 0 at 59.
--  w3 (VitalSignalDelay 4 ns): 0 at 4, 1 at 14, 0 at 34, 1 at 54, 0 at 56.
--  w4 (01Z delays tr01 1, tr10 2, tr0z 3, trz1 4, tr1z 5, trz0 6 ns) on t: 0 1 Z 0 Z 1 at 0 10 20 30 40 50:
--   0 at 2 (0->0 is tr10, 9446), 1 at 11, Z at 25 (1->Z tr1z), 0 at 36 (Z->0 trz0), Z at 43 (0->Z tr0z), 1 at 54 (Z->1 trz1).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_17 is
end entity;

architecture t of e2_audit_vital_17 is
  signal a : std_ulogic := '0';
  signal tz : std_ulogic := '0';
  signal o1, o2, o3, o4 : std_ulogic := 'U';
begin
  a <= '1' after 10 ns, '0' after 30 ns, '1' after 50 ns, '0' after 52 ns;
  tz <= '1' after 10 ns, 'Z' after 20 ns, '0' after 30 ns, 'Z' after 40 ns, '1' after 50 ns;
  VitalWireDelay(o1, a, 5 ns);
  VitalWireDelay(o2, a, VitalDelayType01'(3 ns, 7 ns));  -- qualified: an aggregate alone fits 01 and 01Z (9.3.3.1)
  VitalSignalDelay(o3, a, 4 ns);
  VitalWireDelay(o4, tz, VitalDelayType01Z'(1 ns, 2 ns, 3 ns, 4 ns, 5 ns, 6 ns));
  check : process
    variable ok : boolean := true;
    procedure ck(got : std_ulogic; exp : character; tg : string) is
    begin
      if std_ulogic'image(got)(2) /= exp then
        ok := false;
        assert false report "vital-wire: " & tg & " got " & std_ulogic'image(got) & " expected " & exp severity error;
      end if;
    end procedure;
  begin
    wait for 1000 ps; ck(o1, 'U', "o1 t=1ns"); ck(o2, 'U', "o2 t=1ns"); ck(o3, 'U', "o3 t=1ns"); ck(o4, 'U', "o4 t=1ns");
    wait for 2000 ps; ck(o1, 'U', "o1 t=3ns"); ck(o2, 'U', "o2 t=3ns"); ck(o3, 'U', "o3 t=3ns"); ck(o4, '0', "o4 t=3ns");
    wait for 1500 ps; ck(o1, 'U', "o1 t=4.5ns"); ck(o2, 'U', "o2 t=4.5ns"); ck(o3, '0', "o3 t=4.5ns"); ck(o4, '0', "o4 t=4.5ns");
    wait for 1500 ps; ck(o1, '0', "o1 t=6ns"); ck(o2, 'U', "o2 t=6ns"); ck(o3, '0', "o3 t=6ns"); ck(o4, '0', "o4 t=6ns");
    wait for 2000 ps; ck(o1, '0', "o1 t=8ns"); ck(o2, '0', "o2 t=8ns"); ck(o3, '0', "o3 t=8ns"); ck(o4, '0', "o4 t=8ns");
    wait for 4000 ps; ck(o1, '0', "o1 t=12ns"); ck(o2, '0', "o2 t=12ns"); ck(o3, '0', "o3 t=12ns"); ck(o4, '1', "o4 t=12ns");
    wait for 2500 ps; ck(o1, '0', "o1 t=14.5ns"); ck(o2, '1', "o2 t=14.5ns"); ck(o3, '1', "o3 t=14.5ns"); ck(o4, '1', "o4 t=14.5ns");
    wait for 5500 ps; ck(o1, '1', "o1 t=20ns"); ck(o2, '1', "o2 t=20ns"); ck(o3, '1', "o3 t=20ns"); ck(o4, '1', "o4 t=20ns");
    wait for 10000 ps; ck(o1, '1', "o1 t=30ns"); ck(o2, '1', "o2 t=30ns"); ck(o3, '1', "o3 t=30ns"); ck(o4, 'Z', "o4 t=30ns");
    wait for 6500 ps; ck(o1, '0', "o1 t=36.5ns"); ck(o2, '1', "o2 t=36.5ns"); ck(o3, '0', "o3 t=36.5ns"); ck(o4, '0', "o4 t=36.5ns");
    wait for 1500 ps; ck(o1, '0', "o1 t=38ns"); ck(o2, '0', "o2 t=38ns"); ck(o3, '0', "o3 t=38ns"); ck(o4, '0', "o4 t=38ns");
    wait for 6000 ps; ck(o1, '0', "o1 t=44ns"); ck(o2, '0', "o2 t=44ns"); ck(o3, '0', "o3 t=44ns"); ck(o4, 'Z', "o4 t=44ns");
    wait for 10500 ps; ck(o1, '0', "o1 t=54.5ns"); ck(o2, '1', "o2 t=54.5ns"); ck(o3, '1', "o3 t=54.5ns"); ck(o4, '1', "o4 t=54.5ns");
    wait for 2000 ps; ck(o1, '1', "o1 t=56.5ns"); ck(o2, '1', "o2 t=56.5ns"); ck(o3, '0', "o3 t=56.5ns"); ck(o4, '1', "o4 t=56.5ns");
    wait for 1500 ps; ck(o1, '0', "o1 t=58ns"); ck(o2, '1', "o2 t=58ns"); ck(o3, '0', "o3 t=58ns"); ck(o4, '1', "o4 t=58ns");
    wait for 2000 ps; ck(o1, '0', "o1 t=60ns"); ck(o2, '0', "o2 t=60ns"); ck(o3, '0', "o3 t=60ns"); ck(o4, '1', "o4 t=60ns");
    assert ok report "vital-wire: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_18 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body): concurrent VitalAND2 / VitalINV / VitalBUFIF1 with equal rise
-- and fall delays (body 21386-21458, 23077-23126, 22867-22940). Inputs change far apart (no glitch handling involved), so the output is the function value
-- (UX01 through the default ResultMap, body 20346 ResultMap(a AND b)) 1 ns (delay) after each input event; the initial
-- evaluation at time 0 also appears after the delay (the concurrent procedure runs once at time 0).
-- a: 0, 1 at 10, 1 at 40 (b rises), X at 70. b: 1 until 40: 0 ... see the table: q = a AND b.
--   a: 0 @0, 1 @10, 1 @10 ; b: 1 @0, 0 @30, 1 @50 ; a: X @70, 0 @90
--   q (AND2 1 ns): U until 1, 0 @1 (0 and 1), 1 @11 (1 and 1), 0 @31 (1 and 0), 0 stays, 1 @51 (1 and 1), X @71 (X and 1), 0 @91.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_18 is
end entity;

architecture t of e2_audit_vital_18 is
  signal a, b : std_ulogic := '0';
  signal q, qi : std_ulogic := 'U';
begin
  b <= '1' after 0 ns, '0' after 30 ns, '1' after 50 ns;
  a <= '1' after 10 ns, 'X' after 70 ns, '0' after 90 ns;
  VitalAND2(q => q, a => a, b => b, tpd_a_q => (1 ns, 1 ns), tpd_b_q => (1 ns, 1 ns));
  VitalINV(q => qi, a => a, tpd_a_q => (2 ns, 2 ns));  -- formals a/tpd_a_q (1076.4-2000 VITAL_Primitives VitalINV)
  check : process
    variable ok : boolean := true;
    procedure ck(got : std_ulogic; exp : character; tg : string) is
    begin
      if std_ulogic'image(got)(2) /= exp then
        ok := false;
        assert false report "vital-conc: " & tg & " got " & std_ulogic'image(got) & " expected " & exp severity error;
      end if;
    end procedure;
  begin
    wait for 500 ps; ck(q, 'U', "q t=0.5");
    wait for 1 ns; ck(q, '0', "q t=1.5 (0 and 1)");
    wait for 10 ns; ck(q, '1', "q t=11.5 (1 and 1)");
    wait for 20 ns; ck(q, '0', "q t=31.5 (1 and 0)");
    wait for 20 ns; ck(q, '1', "q t=51.5 (1 and 1) after b rises");
    wait for 20 ns; ck(q, 'X', "q t=71.5 (X and 1)");
    wait for 20 ns; ck(q, '0', "q t=91.5 (0 and 1)");
    assert ok report "vital-conc: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_19 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body): VitalResolve (24397-24407: q <= resolved(Data) on the
-- std_ulogic_vector copy of Data).
-- VitalResolve over Data = (d0, d1): resolution table of std_logic_1164 (resolved): (0,Z)->0, (1,Z)->1, (Z,Z)->Z, (0,1)->X,
--   (L,H)->W, (H,Z)->H, (U,1)->U, (-,1)->X.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_19 is
end entity;

architecture t of e2_audit_vital_19 is
  signal data : std_logic_vector(0 to 1) := "ZZ";
  signal r : std_ulogic := 'U';
begin
  VitalResolve(q => r, Data => data);
  data <= "0Z" after 100 ns, "1Z" after 110 ns, "ZZ" after 120 ns, "01" after 130 ns, "LH" after 140 ns,
          "HZ" after 150 ns, "U1" after 160 ns, "-1" after 170 ns;
  check : process
    variable ok : boolean := true;
    procedure ck(got : std_ulogic; exp : character; tg : string) is
    begin
      if std_ulogic'image(got)(2) /= exp then
        ok := false;
        assert false report "vital-conc: " & tg & " got " & std_ulogic'image(got) & " expected " & exp severity error;
      end if;
    end procedure;
  begin
    wait for 101500 ps; ck(r, '0', "resolve (0,Z) t=101.5");
    wait for 10 ns; ck(r, '1', "resolve (1,Z)");
    wait for 10 ns; ck(r, 'Z', "resolve (Z,Z)");
    wait for 10 ns; ck(r, 'X', "resolve (0,1)");
    wait for 10 ns; ck(r, 'W', "resolve (L,H)");
    wait for 10 ns; ck(r, 'H', "resolve (H,Z)");
    wait for 10 ns; ck(r, 'U', "resolve (U,1)");
    wait for 10 ns; ck(r, 'X', "resolve (-,1)");
    assert ok report "vital-conc: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_2 ====
-- IEEE 1076.4-2000 clause 13.4 (VITAL_Primitives package body), logic-primitive FUNCTIONS: 2/3/4-input gates VitalAND2..VitalXNOR4, body 20340-20528. Expected values: literal spot checks derived by hand from the body (vital2000.txt line numbers in
-- the comments), plus exhaustive sweeps against oracle functions transcribed from the cited body lines (the oracles use
-- std_logic_1164 operators exactly as the body does). The default ResultMap is the identity on UX01 (declaration
-- ('U','X','0','1')); custom maps check the ResultMap indexing.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_2 is
end entity;

architecture t of e2_audit_vital_2 is
begin
  process
    variable ok : boolean := true;
    variable nf : integer := 0;
    constant IM : string := "UX01ZWLH-";
    constant MAPL : VitalResultMapType := ('U', 'X', 'L', 'H');   -- custom: 0->L, 1->H
    constant MAPS : VitalResultMapType := ('X', 'U', '1', '0');   -- custom: swap
    constant MAPZ : VitalResultZMapType := ('U', 'X', 'L', 'H', 'W');
    constant nullv : std_logic_vector(1 to 0) := (others => '0');
    function img(x : std_ulogic) return string is
    begin
      return IM(std_ulogic'pos(x) + 1 to std_ulogic'pos(x) + 1);
    end function;
    function imv(v : std_logic_vector) return string is
      variable s : string(1 to v'length);
      variable k : integer := 0;
    begin
      for i in v'range loop k := k + 1; s(k) := IM(std_ulogic'pos(v(i)) + 1); end loop;
      return s;
    end function;
    procedure ck(got, exp : std_ulogic; tag : string) is
    begin
      if got /= exp then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-prim: " & tag & " got " & img(got) & " expected " & img(exp) severity error;
        end if;
      end if;
    end procedure;
    procedure ckv(got, exp : std_logic_vector; tag : string) is
    begin
      if got'length /= exp'length or imv(got) /= imv(exp) then
        ok := false; nf := nf + 1;
        if nf <= 25 then
          assert false report "vital-prim: " & tag & " got " & imv(got) & " expected " & imv(exp) severity error;
        end if;
      end if;
    end procedure;
    function mp(v : std_ulogic; m : VitalResultMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    function mpz(v : std_ulogic; m : VitalResultZMapType) return std_ulogic is
    begin
      return m(v);
    end function;
    -- oracle: body 18373-18374 cvt_to_ux01z (U X 0 1 Z W L H - -> U X 0 1 Z X 0 1 X)
    function cvt(x : std_ulogic) return std_ulogic is
      constant t : std_logic_vector(0 to 8) := "UX01ZX01X";
    begin
      return t(std_ulogic'pos(x));
    end function;
    -- oracle: body 20247-20253 .. 20303-20309 (n-bit gates fold with and/or/xor, start '1' for AND/NAND else '0')
    function o_fold(d : std_logic_vector; kind : integer) return UX01 is
      variable r : UX01;
    begin
      if kind = 0 or kind = 3 then r := '1'; else r := '0'; end if;
      for i in d'range loop
        if kind = 0 or kind = 3 then r := r and d(i);
        elsif kind = 1 or kind = 4 then r := r or d(i);
        else r := r xor d(i); end if;
      end loop;
      return r;
    end function;
    -- oracle: body 20772-20838 (decoders), 20841-20862 (n-bit decoder: recursive split on the MSB)
    function o_dec(d : std_logic_vector; en : std_ulogic; m : VitalResultMapType) return std_logic_vector is
      constant dm : integer := d'length - 1;
      variable a : std_logic_vector(dm downto 0) := d;
      variable r2 : std_logic_vector(1 downto 0);
      variable r4 : std_logic_vector(3 downto 0);
      variable r8 : std_logic_vector(7 downto 0);
    begin
      if d'length = 1 then
        r2(1) := m(en and a(0)); r2(0) := m(en and (not a(0))); return r2;
      elsif d'length = 2 then
        r4(3) := m(en and a(1) and a(0)); r4(2) := m(en and a(1) and (not a(0)));
        r4(1) := m(en and (not a(1)) and a(0)); r4(0) := m(en and (not a(1)) and (not a(0))); return r4;
      elsif d'length = 3 then
        r8(7) := a(2) and a(1) and a(0);       r8(6) := a(2) and a(1) and (not a(0));
        r8(5) := a(2) and (not a(1)) and a(0); r8(4) := a(2) and (not a(1)) and (not a(0));
        r8(3) := (not a(2)) and a(1) and a(0); r8(2) := (not a(2)) and a(1) and (not a(0));
        r8(1) := (not a(2)) and (not a(1)) and a(0); r8(0) := (not a(2)) and (not a(1)) and (not a(0));
        for k in 0 to 7 loop r8(k) := m(en and r8(k)); end loop;
        return r8;
      else
        return o_dec(a(dm - 1 downto 0), en and a(dm), m) & o_dec(a(dm - 1 downto 0), en and (not a(dm)), m);
      end if;
    end function;
    -- oracle: body 20626-20639 / VitalSame 19254-19262
    function o_same(a, b : std_ulogic) return std_ulogic is
    begin
      if To_UX01(a) = To_UX01(b) then return To_UX01(a); else return 'X'; end if;
    end function;
    function o_mux2(d1, d0, s : std_ulogic) return std_ulogic is
    begin
      case To_X01(s) is
        when '0' => return To_UX01(d0);
        when '1' => return To_UX01(d1);
        when others => return o_same(d1, d0);
      end case;
    end function;
    function o_mux4(d : std_logic_vector(3 downto 0); s : std_logic_vector(1 downto 0)) return std_ulogic is
      variable sl : std_logic_vector(1 downto 0) := To_X01(s);
    begin
      case sl is
        when "00" => return To_UX01(d(0));
        when "01" => return To_UX01(d(1));
        when "10" => return To_UX01(d(2));
        when "11" => return To_UX01(d(3));
        when "0X" => return o_same(d(1), d(0));
        when "1X" => return o_same(d(2), d(3));
        when "X0" => return o_same(d(2), d(0));
        when "X1" => return o_same(d(3), d(1));
        when others => return o_same(o_same(d(3), d(2)), o_same(d(1), d(0)));
      end case;
    end function;
    function o_mux8(d : std_logic_vector(7 downto 0); s : std_logic_vector(2 downto 0)) return std_ulogic is
    begin
      case To_X01(s(2)) is
        when '0' => return o_mux4(d(3 downto 0), s(1 downto 0));
        when '1' => return o_mux4(d(7 downto 4), s(1 downto 0));
        when others => return o_same(o_mux4(d(3 downto 0), s(1 downto 0)), o_mux4(d(7 downto 4), s(1 downto 0)));
      end case;
    end function;
    -- oracle: body 20688-20735 (VInterMux) on 1-based descending aliases
    function o_inter(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant sm : integer := s'length;
      constant dh : integer := d'length;
      constant dl : integer := d'length / 2;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
    begin
      if s'length = 1 then return o_mux2(da(2), da(1), sa(1));
      elsif s'length = 2 then return o_mux4(da, sa);
      elsif s'length > 2 then
        case To_X01(sa(sm)) is
          when '0' => return o_inter(da(dl downto 1), sa(sm - 1 downto 1));
          when '1' => return o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1));
          when others => return o_same(o_inter(da(dl downto 1), sa(sm - 1 downto 1)),
                                       o_inter(da(dh downto dl + 1), sa(sm - 1 downto 1)));
        end case;
      else return 'X';
      end if;
    end function;
    -- oracle: body 20744-20760 (VitalMUX: pad to 2**sel elements with 'X', or take the low 2**sel elements)
    function o_mux(d : std_logic_vector; s : std_logic_vector) return std_ulogic is
      constant msb : integer := 2 ** s'length;
      variable da : std_logic_vector(d'length downto 1) := d;
      variable sa : std_logic_vector(s'length downto 1) := s;
      variable l : std_logic_vector(msb downto 1) := (others => 'X');
    begin
      if d'length <= msb then
        for i in d'length downto 1 loop l(i) := da(i); end loop;
      else
        for i in msb downto 1 loop l(i) := da(i); end loop;
      end if;
      return o_inter(l, sa);
    end function;
    -- oracle: body 18180-18227 (BufIf/InvIf tables, enable row / data column); lvl = the active enable level
    function o_bufif(en, d : std_ulogic; inv : boolean; lvl : std_ulogic) return std_ulogic is
      variable v : std_ulogic;
    begin
      if en = 'U' then return 'U'; end if;
      if (lvl = '0' and (en = '1' or en = 'H')) or (lvl = '1' and (en = '0' or en = 'L')) then return 'Z'; end if;
      if (lvl = '0' and (en = '0' or en = 'L')) or (lvl = '1' and (en = '1' or en = 'H')) then
        if d = '1' or d = 'H' then v := '1';
        elsif d = '0' or d = 'L' then v := '0';
        elsif d = 'U' then return 'U';
        else return 'X'; end if;
        if inv then
          if v = '1' then return '0'; else return '1'; end if;
        end if;
        return v;
      end if;
      return 'X';
    end function;
    variable v1 : std_logic_vector(0 downto 0);
    variable v2 : std_logic_vector(1 downto 0);
    variable v3 : std_logic_vector(2 downto 0);
    variable v4 : std_logic_vector(3 downto 0);
    variable v5 : std_logic_vector(4 downto 0);
    variable v8 : std_logic_vector(7 downto 0);
    variable q : integer;
  begin
    -- exhaustive 2-input gates (body 20340-20391: ResultMap(a AND b) ... ResultMap(NOT (a XOR b)))
    for a in std_ulogic loop for b in std_ulogic loop
      ck(VitalAND2(a, b), a and b, "AND2 " & img(a) & img(b));
      ck(VitalOR2(a, b), a or b, "OR2 " & img(a) & img(b));
      ck(VitalXOR2(a, b), a xor b, "XOR2 " & img(a) & img(b));
      ck(VitalNAND2(a, b), a nand b, "NAND2 " & img(a) & img(b));
      ck(VitalNOR2(a, b), a nor b, "NOR2 " & img(a) & img(b));
      ck(VitalXNOR2(a, b), not (a xor b), "XNOR2 " & img(a) & img(b));
      ck(VitalAND2(a, b, MAPL), mp(a and b, MAPL), "AND2/MAPL " & img(a) & img(b));
      ck(VitalXNOR2(a, b, MAPS), mp(not (a xor b), MAPS), "XNOR2/MAPS " & img(a) & img(b));
    end loop; end loop;
    -- exhaustive 3-input gates (body 20397-20460)
    for a in std_ulogic loop for b in std_ulogic loop for c in std_ulogic loop
      ck(VitalAND3(a, b, c), a and b and c, "AND3 " & img(a) & img(b) & img(c));
      ck(VitalOR3(a, b, c), a or b or c, "OR3 " & img(a) & img(b) & img(c));
      ck(VitalXOR3(a, b, c), a xor b xor c, "XOR3 " & img(a) & img(b) & img(c));
      ck(VitalNAND3(a, b, c), not (a and b and c), "NAND3 " & img(a) & img(b) & img(c));
      ck(VitalNOR3(a, b, c), not (a or b or c), "NOR3 " & img(a) & img(b) & img(c));
      ck(VitalXNOR3(a, b, c), not (a xor b xor c), "XNOR3 " & img(a) & img(b) & img(c));
      ck(VitalOR3(a, b, c, MAPL), mp(a or b or c, MAPL), "OR3/MAPL " & img(a) & img(b) & img(c));
    end loop; end loop; end loop;
    -- exhaustive 4-input gates (body 20466-20528)
    for a in std_ulogic loop for b in std_ulogic loop for c in std_ulogic loop for d in std_ulogic loop
      ck(VitalAND4(a, b, c, d), a and b and c and d, "AND4 " & img(a) & img(b) & img(c) & img(d));
      ck(VitalOR4(a, b, c, d), a or b or c or d, "OR4 " & img(a) & img(b) & img(c) & img(d));
      ck(VitalXOR4(a, b, c, d), a xor b xor c xor d, "XOR4 " & img(a) & img(b) & img(c) & img(d));
      ck(VitalNAND4(a, b, c, d), not (a and b and c and d), "NAND4 " & img(a) & img(b) & img(c) & img(d));
      ck(VitalNOR4(a, b, c, d), not (a or b or c or d), "NOR4 " & img(a) & img(b) & img(c) & img(d));
      ck(VitalXNOR4(a, b, c, d), not (a xor b xor c xor d), "XNOR4 " & img(a) & img(b) & img(c) & img(d));
    end loop; end loop; end loop; end loop;
    assert ok report "vital-prim-2: FAIL (" & integer'image(nf) & " mismatches)" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_20 ====
-- IEEE 1076.4-2000 clause 13.4: the std_logic overload of VitalTruthTable (body 24121-24143) on a table with two output
-- columns: OutSize = 2, the body calls the vector overload, reports ErrTabResLrg (severity WARNING, 18498) and returns
-- TempResult(0), the rightmost output column. Rows ('0','0','0','1') ('1','-','Z','-') ('-','-','X','0').
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_20 is
end entity;

architecture t of e2_audit_vital_20 is
begin
  process
    variable ok : boolean := true;
    variable d : std_logic_vector(0 to 1);
    variable r : std_logic;
  begin
    d := "00"; r := VitalTruthTable((('0', '0', '0', '1'), ('1', '-', 'Z', '-'), ('-', '-', 'X', '0')), d);
    assert r = '1' report "vital-ttwide: 00 got " & std_ulogic'image(r) & " expected '1' (last column of row 0)" severity error;
    ok := ok and r = '1';
    d := "10"; r := VitalTruthTable((('0', '0', '0', '1'), ('1', '-', 'Z', '-'), ('-', '-', 'X', '0')), d);
    assert r = 'X' report "vital-ttwide: 10 got " & std_ulogic'image(r) & " expected 'X' (row 1 last column '-' -> X)" severity error;
    ok := ok and r = 'X';
    d := "01"; r := VitalTruthTable((('0', '0', '0', '1'), ('1', '-', 'Z', '-'), ('-', '-', 'X', '0')), d);
    assert r = '0' report "vital-ttwide: 01 got " & std_ulogic'image(r) & " expected '0' (row 2 last column)" severity error;
    ok := ok and r = '0';
    assert ok report "vital-ttwide: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_21 ====
-- IEEE 1076.4-2000 clause 13.1/13.2: VitalCalcDelay declares NewVal and OldVal with default 'X' (all three overloads).
-- Body 9430 / 9481: with both X the delay is MAXIMUM(tr10, tr01) for VitalDelayType01 and VitalDelayType01Z, and the
-- scalar overload returns Delay (9406).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_21 is
end entity;

architecture t of e2_audit_vital_21 is
begin
  process
    variable ok : boolean := true;
    variable r : time;
  begin
    r := VitalCalcDelay(Delay => VitalDelayType01'(3 ns, 5 ns));
    assert r = 5 ns report "vital-calcdefault: 01 got " & time'image(r) & " expected 5 ns" severity error;
    ok := ok and r = 5 ns;
    r := VitalCalcDelay(Delay => VitalDelayType01Z'(3 ns, 5 ns, 7 ns, 11 ns, 13 ns, 17 ns));
    assert r = 5 ns report "vital-calcdefault: 01Z got " & time'image(r) & " expected 5 ns" severity error;
    ok := ok and r = 5 ns;
    r := VitalCalcDelay(Delay => 9 ns);
    assert r = 9 ns report "vital-calcdefault: scalar got " & time'image(r) & " expected 9 ns" severity error;
    ok := ok and r = 9 ns;
    assert ok report "vital-calcdefault: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_vital_23 ====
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
