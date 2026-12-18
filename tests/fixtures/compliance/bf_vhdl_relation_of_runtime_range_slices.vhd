-- fsim: top=bf_vhdl_relation_of_runtime_range_slices(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A relation of two slices whose ranges only run time gives (a formal's
-- 'RANGE, written bounds of variables), of objects and function results of
-- static length: each slice has its own index range and elements; = and /=
-- compare lengths and elements, the ordering operators compare
-- lexicographically, a proper prefix ordering before the longer array
-- (IEEE 1076-2008 8.5, 9.2.3).
entity bf_vhdl_relation_of_runtime_range_slices is
end entity;

architecture sim of bf_vhdl_relation_of_runtime_range_slices is
  constant cn : bit_vector(3 to 2) := (others => '1');
  function id(s : bit_vector) return bit_vector is
  begin
    return s;
  end function;

  procedure check(tag : string; got, want : boolean; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & boolean'image(got) & ", want "
        & boolean'image(want) severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable v8 : bit_vector(1 to 8) := "10110100";
    variable w8 : bit_vector(8 downto 1) := "10110100";
    variable iv : integer_vector(0 to 5) := (4, 7, 2, 9, 7, 2);
    variable lo, hi : integer;
    variable calls : natural := 0;

    impure function counted(s : bit_vector) return bit_vector is
    begin
      calls := calls + 1;
      return s;
    end function;

    procedure same(x, y : bit_vector; ok : inout boolean) is
    begin
      -- x'range = 2 to 4 and y'range = 6 to 8: "011" and "100".
      check("v8(x) = v8(x)", v8(x'range) = v8(x'range), true, ok);
      check("v8(x) /= v8(x)", v8(x'range) /= v8(x'range), false, ok);
      check("v8(x) = v8(y)", v8(x'range) = v8(y'range), false, ok);
      check("v8(x) < v8(y)", v8(x'range) < v8(y'range), true, ok);
      check("v8(x) >= v8(y)", v8(x'range) >= v8(y'range), false, ok);
      check("id(v8)(x) = v8(x)", id(v8)(x'range) = v8(x'range), true, ok);
      check("id(v8)(x) /= v8(y)", id(v8)(x'range) /= v8(y'range), true, ok);
      check("v8(y) > id(v8)(x)", v8(y'range) > id(v8)(x'range), true, ok);
      check("id(v8)(x) <= id(v8)(x)", id(v8)(x'range) <= id(v8)(x'range), true, ok);
    end procedure;

    procedure prefixes(x, y : bit_vector; ok : inout boolean) is
    begin
      -- x'range = 1 to 2 ("10"), y'range = 1 to 4 ("1011").
      check("v8(x) = v8(y)", v8(x'range) = v8(y'range), false, ok);
      check("v8(x) < v8(y)", v8(x'range) < v8(y'range), true, ok);
      check("v8(y) <= v8(x)", v8(y'range) <= v8(x'range), false, ok);
    end procedure;

    procedure down(x : bit_vector; ok : inout boolean) is
    begin
      -- x'range = 7 downto 5: w8(7 downto 5) = "011" = v8(2 to 4).
      check("w8(x) = v8(2 to 4)", w8(x'range) = v8(2 to 4), true, ok);
      check("w8(x) = w8(x)", w8(x'range) = w8(x'range), true, ok);
    end procedure;

    procedure nulls(x : bit_vector; ok : inout boolean) is
    begin
      -- A null slice of a result of run-time length: the call is still
      -- evaluated (9.3.4). Of two null arrays neither is less than the
      -- other (9.2.3: a null left operand is less only than a non-null
      -- right operand); xsim agrees, nvc 1.23.1 answers TRUE for `<`.
      check("id(x)(cn) = cn", id(x)(cn'range) = cn, true, ok);
      check("cn /= id(x)(cn)", cn /= id(x)(cn'range), false, ok);
      check("counted(x)(cn) < cn", counted(x)(cn'range) < cn, false, ok);
      check("counted(x)(cn) <= cn", counted(x)(cn'range) <= cn, true, ok);
    end procedure;
  begin
    same(v8(2 to 4), v8(6 to 8), ok);
    nulls(v8(2 to 5), ok);
    if calls /= 2 then
      report "calls: got " & integer'image(calls) & ", want 2" severity error;
      ok := false;
    end if;
    prefixes(v8(1 to 2), v8(1 to 4), ok);
    down(w8(7 downto 5), ok);
    lo := 1;
    hi := 2;
    check("iv(lo to hi) = iv(lo+3 to hi+3)",
      iv(lo to hi) = iv(lo + 3 to hi + 3), true, ok);
    check("iv(lo to hi) < iv(lo-1 to hi-1)",
      iv(lo to hi) < iv(lo - 1 to hi - 1), false, ok);
    check("iv(lo-1 to hi) < iv(lo+2 to hi+3)",
      iv(lo - 1 to hi) < iv(lo + 2 to hi + 3), true, ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
