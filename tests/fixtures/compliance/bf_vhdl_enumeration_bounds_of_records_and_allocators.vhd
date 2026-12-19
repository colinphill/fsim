-- fsim: top=bf_vhdl_enumeration_bounds_of_records_and_allocators(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An index constraint with bounds known only at run time, of an element of
-- a record object (IEEE 1076-2008 5.3.3, 6.3) or of an allocator (9.3.7),
-- whose index type is an enumeration type: its range is the bounds' (BIT
-- '0' to '1' has two elements; SEVERITY_LEVEL ERROR to FAILURE has two).
entity bf_vhdl_enumeration_bounds_of_records_and_allocators is end;
architecture sim of bf_vhdl_enumeration_bounds_of_records_and_allocators is
  type barr is array (bit range <>) of integer;
  type sarr is array (severity_level range <>) of integer;
  type rb is record n : integer; a : barr; end record;
  type pb is access barr;
  type ps is access sarr;

  impure function record_length(lo, hi : bit) return integer is
    variable r : rb(a(lo to hi));
    variable n : integer := 0;
  begin
    r.a := (others => 5);
    for i in r.a'range loop
      n := n + r.a(i);
    end loop;
    return r.a'length * 100 + n;
  end;

  impure function allocated_length(lo, hi : bit) return integer is
    variable p : pb := new barr(lo to hi);
    variable n : integer := 0;
  begin
    for i in p'range loop
      p(i) := 3;
      n := n + p(i);
    end loop;
    return p'length * 100 + n;
  end;

  impure function severity_allocated(lo, hi : severity_level) return integer is
    variable p : ps := new sarr(lo to hi);
  begin
    p(hi) := 9;
    return p'length * 100 + p(hi);
  end;
begin
  process
    variable lo : bit := '0';
    variable hi : bit := '1';
  begin
    assert record_length(lo, hi) = 210
      report "record_length " & integer'image(record_length(lo, hi)) severity failure;
    assert allocated_length(lo, hi) = 206
      report "allocated_length " & integer'image(allocated_length(lo, hi)) severity failure;
    assert severity_allocated(error, failure) = 209
      report "severity_allocated " & integer'image(severity_allocated(error, failure))
      severity failure;
    report "PASS";
    wait;
  end process;
end;
