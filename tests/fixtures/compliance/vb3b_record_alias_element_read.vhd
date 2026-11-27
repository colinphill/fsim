-- fsim: top=vb3b_record_alias_element_read(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
