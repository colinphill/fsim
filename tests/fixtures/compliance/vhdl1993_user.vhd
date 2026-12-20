-- fsim: top=typed_files(sim) top=vhdl_unconstrained_constants(a) top=d8_user_attribute_value_copy(a) top=k4_user_attribute_value_scope(a) top=vhdl_user_attribute_subtype_context(sim) top=be_r5_vhdl_vital_path_delay_aggregate_choices(a) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 6 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_typed_files ====
-- IEEE 1076-1993 3.4 and 14.1: files of TIME, REAL, BOOLEAN, enumeration,
-- BIT_VECTOR and record elements are written and read back unchanged.
entity typed_files is
end entity;

architecture sim of typed_files is
  type colour is (red, green, blue);
  type sample is record
    level : integer;
    flag  : boolean;
    tag   : bit_vector(3 downto 0);
  end record;
  type time_file is file of time;
  type real_file is file of real;
  type colour_file is file of colour;
  type bool_file is file of boolean;
  subtype byte is bit_vector(7 downto 0);
  type word_file is file of byte;
  type sample_file is file of sample;
begin
  process
    file times   : time_file;
    file reals   : real_file;
    file colours : colour_file;
    file bools   : bool_file;
    file words   : word_file;
    file samples : sample_file;
    variable t : time;
    variable r : real;
    variable c : colour;
    variable b : boolean;
    variable w : byte;
    variable s : sample;
    variable failures : natural := 0;
  begin
    file_open(times, "typed_times.dat", write_mode);
    write(times, 15 ns);
    write(times, 2 us);
    file_close(times);
    file_open(reals, "typed_reals.dat", write_mode);
    write(reals, 3.25);
    write(reals, -0.5);
    file_close(reals);
    file_open(colours, "typed_colours.dat", write_mode);
    write(colours, blue);
    write(colours, green);
    file_close(colours);
    file_open(bools, "typed_bools.dat", write_mode);
    write(bools, true);
    file_close(bools);
    file_open(words, "typed_words.dat", write_mode);
    write(words, x"A5");
    file_close(words);
    file_open(samples, "typed_samples.dat", write_mode);
    write(samples, (level => -7, flag => true, tag => "1001"));
    file_close(samples);

    file_open(times, "typed_times.dat", read_mode);
    read(times, t);
    if t /= 15 ns then failures := failures + 1; end if;
    read(times, t);
    if t /= 2 us then failures := failures + 1; end if;
    if not endfile(times) then failures := failures + 1; end if;
    file_close(times);
    file_open(reals, "typed_reals.dat", read_mode);
    read(reals, r);
    if r /= 3.25 then failures := failures + 1; end if;
    read(reals, r);
    if r /= -0.5 then failures := failures + 1; end if;
    file_close(reals);
    file_open(colours, "typed_colours.dat", read_mode);
    read(colours, c);
    if c /= blue then failures := failures + 1; end if;
    read(colours, c);
    if c /= green then failures := failures + 1; end if;
    file_close(colours);
    file_open(bools, "typed_bools.dat", read_mode);
    read(bools, b);
    if not b then failures := failures + 1; end if;
    file_close(bools);
    file_open(words, "typed_words.dat", read_mode);
    read(words, w);
    if w /= x"A5" then failures := failures + 1; end if;
    file_close(words);
    file_open(samples, "typed_samples.dat", read_mode);
    read(samples, s);
    if s.level /= -7 or not s.flag or s.tag /= "1001" then
      failures := failures + 1;
    end if;
    file_close(samples);

    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_unconstrained_constants ====
-- IEEE 1076-2008 5.3.2.2: an unconstrained constant takes its index range
-- from its value; a literal starts at the index subtype's left bound.
entity vhdl_unconstrained_constants is
end entity;

architecture a of vhdl_unconstrained_constants is
  type naturals is array (natural range <>) of integer;
  constant bits : bit_vector := B"111_111_110";
  constant text : string := "Hello";
  constant values : naturals := (10, 20, 30);
begin
  process
  begin
    assert bits'left = 0 and bits'right = 8 report "bits range" severity error;
    assert bits(0) = '1' and bits(7) = '1' and bits(8) = '0'
      report "bits elements" severity error;
    assert text(1) = 'H' and text(5) = 'o' report "text elements" severity error;
    assert values(0) = 10 and values(2) = 30 report "values elements" severity error;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_user_attribute_value_copy ====
-- IEEE 1076-1993 7.2 and 14.1: the value of a user-defined attribute is the
-- expression of its attribute specification, evaluated where the
-- specification is written (12.3, 12.4): the names in it denote what is
-- visible in the package, whatever the context clause of the user says.
package d8_attr_pack is
  type level is (low, mid, high);
  constant base : integer := 20;
  attribute lvl : level;
  attribute num : integer;
  attribute lvl of d8_attr_pack : package is high;
  attribute num of d8_attr_pack : package is base + 1;
end package;

-- The prefix d8_attr_pack is a name resolved by visibility (8.6, 10.4):
-- `use work.d8_attr_pack;` makes the package's simple name visible.
use work.d8_attr_pack;
use work.d8_attr_pack.all;

entity d8_user_attribute_value_copy is
end entity;

architecture a of d8_user_attribute_value_copy is
  constant l : level := d8_attr_pack'lvl;
  constant n : integer := d8_attr_pack'num;
begin
  process
  begin
    assert l = high and n = 21 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_user_attribute_value_scope ====
-- IEEE 1076-1993 5.1, 1076-2019 7.2, 12.3: the value of a user-defined
-- attribute of a package is its specification's expression, whose names
-- (the unit pf of a physical type, an enumeration literal) are those
-- visible where the specification is written. A use of the attribute name
-- in another unit, placed earlier in the file than that unit's use clause
-- would be in force, still denotes them. The prefix of the attribute name
-- is resolved by visibility (8.6, 12.3, 12.4): `use work.k4_uavs_pkg;`
-- makes the package's simple name visible, `use work.k4_uavs_pkg.all;` its
-- declarations. Verified on Vivado xsim.
package k4_uavs_pkg is
  type resistance is range 0 to 1E9
    units
      pf;
      nf = 1000 pf;
    end units;
  type level is (low, mid, high);
  subtype st_res is resistance;
  attribute r : st_res;
  attribute l : level;
  attribute r of k4_uavs_pkg : package is 10000 pf;
  attribute l of k4_uavs_pkg : package is high;
end package;

use work.k4_uavs_pkg;
use work.k4_uavs_pkg.all;
entity k4_user_attribute_value_scope is
end entity;

architecture a of k4_user_attribute_value_scope is
begin
  check : process
  begin
    assert k4_uavs_pkg'r = 10 nf report "r /= 10 nf" severity failure;
    assert work.k4_uavs_pkg'r = 10000 pf report "work. r /= 10000 pf" severity failure;
    assert k4_uavs_pkg'l = high report "l /= high" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_user_attribute_subtype_context_20261013 ====
-- IEEE 1076-1993 7.2: user-defined attribute values retain their declared
-- subtype for package, entity, function, array-index, and aggregate contexts.
package vhdl_user_attribute_subtype_context_types is
  type character_pair is array (1 to 2) of character;
  attribute scalar_bit : bit;
  attribute locations : character_pair;
  attribute scalar_bit of vhdl_user_attribute_subtype_context_types : package is '0';
end package;

use work.vhdl_user_attribute_subtype_context_types.all;
entity vhdl_user_attribute_subtype_context is
  attribute scalar_bit of vhdl_user_attribute_subtype_context : entity is '1';
end entity;

-- The package prefix of an attribute name is resolved by visibility
-- (1076-1993 6.6, 10.4): `use lib.pkg;` makes the package's simple name
-- visible, `use lib.pkg.all;` only its declarations.
use work.vhdl_user_attribute_subtype_context_types;
use work.vhdl_user_attribute_subtype_context_types.all;
architecture sim of vhdl_user_attribute_subtype_context is
  signal payload : integer;

  function function_value return bit is
  begin
    return '0';
  end function;

  attribute scalar_bit of function_value : function is '0';
  attribute locations of payload : signal is ('A', 'B');
begin
  process
  begin
    if vhdl_user_attribute_subtype_context_types'scalar_bit /= '0' then
      report "FAIL package attribute subtype" severity error;
    elsif vhdl_user_attribute_subtype_context'scalar_bit /= '1' then
      report "FAIL entity attribute subtype" severity error;
    elsif function_value'scalar_bit /= '0' then
      report "FAIL function attribute subtype" severity error;
    elsif payload'locations(1) /= 'A'
      or payload'locations /= ('A', 'B') then
      report "FAIL composite attribute subtype" severity error;
    else
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_vital_path_delay_aggregate_choices ====
-- IEEE 1076.4-2000 6.4.3.2 (VitalPathDelay01Z), IEEE 1076-1993 7.3.2.1: in a
-- model that is not VITAL level 1 the path delay of a VitalPathDelay01Z call
-- is any expression of VitalDelayType01Z, here aggregates with `others` and
-- named transitions; tr01 (rise) 2 ns, tr10 (fall) 1 ns (gate BE R5).
-- nvc 1.23.1 prints PASS; Vivado xelab 2025.2.1 crashes (XSIM 43-3316 SIGSEGV)
-- on this design, as on every IEEE VITAL_Timing design of the R5 sample.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
entity be_r5_vhdl_vital_path_delay_aggregate_choices is
end entity;
architecture a of be_r5_vhdl_vital_path_delay_aggregate_choices is
  signal d, q_named, q_others : std_ulogic := '0';
begin
  named : process (d)
    variable glitch : VitalGlitchDataType;
  begin
    VitalPathDelay01Z(OutSignal => q_named, OutSignalName => "q_named",
      OutTemp => d, GlitchData => glitch, Mode => VitalTransport,
      Paths => (0 => (InputChangeTime => d'last_event,
                      PathDelay => (tr01 => 2 ns, others => 1 ns),
                      PathCondition => true)));
  end process;
  all_same : process (d)
    variable glitch : VitalGlitchDataType;
  begin
    VitalPathDelay01Z(OutSignal => q_others, OutSignalName => "q_others",
      OutTemp => d, GlitchData => glitch, Mode => VitalTransport,
      Paths => (0 => (InputChangeTime => d'last_event,
                      PathDelay => (others => 3 ns),
                      PathCondition => true)));
  end process;
  stimulus : process
  begin
    wait for 10 ns;
    d <= '1';
    wait for 1.5 ns;
    assert q_named = '0' report "FAIL rise early" severity failure;
    wait for 1 ns;
    assert q_named = '1' report "FAIL rise late" severity failure;
    assert q_others = '0' report "FAIL others early" severity failure;
    wait for 1 ns;
    assert q_others = '1' report "FAIL others late" severity failure;
    wait for 6.5 ns;
    d <= '0';
    wait for 0.5 ns;
    assert q_named = '1' report "FAIL fall early" severity failure;
    wait for 1 ns;
    assert q_named = '0' report "FAIL fall late" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
