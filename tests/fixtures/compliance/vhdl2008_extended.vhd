-- fsim: top=e5_eval_guarded_division(test) top=e5_eval_guarded_index(test) top=e5_eval_guarded_slice(test) top=vhdl_exhaustive_selected_assignment_batch59(test) top=vhdl_expanded_name_signal_identity(t) top=vhdl_expanded_standard_type_attribute_20261126(rtl) top=be_r5_vhdl_extended_identifier_declarations(a) top=m45_extended_identifier_alias(t) top=m45_extended_identifier_deferred_constant(a) top=m45_extended_identifier_parameterless_call(a) top=m45_extended_identifier_path_names(t) top=m45_extended_identifier_physical_units(a) top=vhdl_extended_identifier_distinct_signal_20261127(sim) top=vhdl_extended_identifier_local_package_20261128(sim) top=vhdl_extended_identifier_regions_20261128(sim) top=bf_vhdl_extremum_null_constants top=bf_file_open_kind_runtime(test) top=vhdl_file_formal_design_files_20261126(test) top=vhdl_file_formal_package_file_20261126(test) top=be_r5_vhdl_fixed_null_operations(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== e5_eval_guarded_division ====
-- IEEE 1076-2008 9.2.7, 5.2.3.1: a division by zero is an error of the
-- evaluation of the operation ("an error if the operation cannot deliver the
-- correct result"). With N => 0 each division below has the static divisor
-- zero but is never evaluated: under `if N /= 0` in a process statement
-- part, under `if false`, and in a function that is never called. The
-- design is legal and prints PASS. Vivado xsim 2025.2.1 accepts it too.
entity e5_eval_guarded_division_child is
  generic (N : integer := 2);
  port (done : out boolean);
end entity;

architecture test of e5_eval_guarded_division_child is
  function never_called return integer is
  begin
    return 10 / N;
  end function;
begin
  process
    variable k : integer := -1;
  begin
    if N /= 0 then
      k := 10 / N;
    end if;
    if false then
      k := 1 / 0;
    end if;
    assert k = -1 report "guarded division evaluated" severity failure;
    done <= true;
    wait;
  end process;
end architecture;

entity e5_eval_guarded_division is
end entity;

architecture test of e5_eval_guarded_division is
  signal done : boolean := false;
begin
  u : entity work.e5_eval_guarded_division_child generic map (N => 0)
    port map (done => done);
  process
  begin
    wait for 1 ns;
    assert done report "child did not run" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e5_eval_guarded_index ====
-- IEEE 1076-2008 8.4: "It is an error if an index value does not belong to
-- the range of the corresponding index range of the array" is a condition
-- of the evaluation of the indexed name. Elaboration evaluates the
-- declarations of the elaborated declarative parts (14.4.1, 14.4.2.5), not
-- a subprogram body (14.4.2.2, 14.6) or a sequential statement, which is
-- evaluated when it is executed (10, 14.7.5). Each index a(3) below lies
-- outside BIT_VECTOR(1 downto 0) but is never evaluated: in a procedure of
-- the architecture and of a generic-mapped package (4.9, N => 1) under
-- `if N >= 3`, in a procedure that is never called, and in a process
-- statement part under `if false` and under `if go` with go FALSE. The
-- design is legal and prints PASS. Vivado xsim 2025.2.1 accepts it too.
package e5_eval_guarded_index_g is
  generic (N : integer := 2);
  procedure run(x : out bit);
end package;

package body e5_eval_guarded_index_g is
  procedure run(x : out bit) is
    variable a : bit_vector(N downto 0) := (others => '1');
  begin
    x := '0';
    if N >= 3 then
      x := a(3);
    end if;
  end procedure;
end package body;

package e5_eval_guarded_index_i is
  new work.e5_eval_guarded_index_g generic map (N => 1);

entity e5_eval_guarded_index_child is
  generic (N : integer := 2);
  port (done : out boolean);
end entity;

architecture test of e5_eval_guarded_index_child is
  procedure guarded_read(x : out bit) is
    variable a : bit_vector(N downto 0) := (others => '1');
  begin
    x := '0';
    if N >= 3 then
      x := a(3);
    end if;
  end procedure;
  procedure never_called(x : out bit) is
    variable a : bit_vector(N downto 0);
  begin
    x := a(3);
  end procedure;
begin
  process
    variable x, y : bit;
  begin
    guarded_read(x);
    work.e5_eval_guarded_index_i.run(y);
    assert x = '0' and y = '0' report "guarded index evaluated" severity failure;
    done <= true;
    wait;
  end process;
end architecture;

entity e5_eval_guarded_index is
end entity;

architecture test of e5_eval_guarded_index is
  signal done : boolean := false;
  procedure never_called_literal(x : out bit) is
    variable a : bit_vector(1 downto 0);
  begin
    x := a(3);
  end procedure;
begin
  u : entity work.e5_eval_guarded_index_child generic map (N => 1)
    port map (done => done);
  process
    constant c : bit_vector(1 downto 0) := "00";
    variable a : bit_vector(1 downto 0) := "00";
    variable x : bit := '0';
    variable go : boolean := false;
  begin
    if false then
      x := a(3);
      x := c(3);
    end if;
    if go then
      x := a(3);
    end if;
    wait for 1 ns;
    assert done and x = '0' report "wrong result" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e5_eval_guarded_slice ====
-- IEEE 1076-2008 8.5: "It is an error if the direction of the discrete
-- range is not the same as that of the index range of the array denoted by
-- the prefix of the slice name" and "It is an error if either of the bounds
-- of the discrete range does not belong to the index range of the prefixing
-- array, unless the slice is a null slice" are conditions of the
-- evaluation of the slice name. A sequential statement is evaluated when it
-- is executed (10, 14.7.5): each slice below, of a user array type with
-- locally static bounds, lies under `if go` with go FALSE or `if false`,
-- after the first if statement of the process, so it is never evaluated and
-- the design runs (owner decision 11-26: only an expression evaluated
-- before the run reports the error early).
entity e5_eval_guarded_slice is
end entity;

architecture test of e5_eval_guarded_slice is
begin
  process
    type bits is array (integer range <>) of bit;
    variable b : bits(1 to 8);
    variable c : bits(0 to 2);
    variable go : boolean := false;
  begin
    if go then
      c := b(4 downto 2);
    end if;
    if go then
      c := b(7 to 9);
    end if;
    if false then
      c := b(0 to 2);
    end if;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_exhaustive_selected_assignment_batch59 ====
-- IEEE 1076-2008 10.5.4: exhaustive choices need no others alternative.

entity vhdl_exhaustive_selected_assignment_batch59 is end entity;
architecture test of vhdl_exhaustive_selected_assignment_batch59 is
  type state_t is (first, second);
  signal state : state_t := first;
  signal bits : bit_vector(1 downto 0) := "00";
  signal enum_value, packed_value : integer := 0;
begin
  with state select enum_value <= 11 when first, 22 when second;
  with bits select packed_value <=
    0 when "00", 1 when "01", 2 when "10", 3 when "11";
  process
  begin
    wait for 1 ns;
    assert enum_value = 11 and packed_value = 0 severity failure;
    state <= second;
    bits <= "10";
    wait for 1 ns;
    assert enum_value = 22 and packed_value = 2 severity failure;
    bits <= "01";
    wait for 1 ns;
    assert packed_value = 1 severity failure;
    bits <= "11";
    wait for 1 ns;
    assert packed_value = 3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_expanded_name_signal_identity ====
-- IEEE 1076-2008 8.3, 12.3, 6.5.6.3, 6.5.7.1, 6.6.2, 11.2: an expanded name
-- (`pkg.sig`, `t.outer`) denotes the object declared in the region its
-- prefix names, even where a declaration of an inner region with the same
-- simple name hides that object from direct visibility. So a block port
-- associated with an expanded name reads or drives that object, not the
-- homograph of the enclosing region; and so do an entity port so
-- associated, a concurrent statement of a block reading the expanded name,
-- and an alias of it declared in the block.
-- Verified on Vivado xsim 2025.2.1: xelab crashes (SIGSEGV) on block ports
-- whose actuals are expanded names, so the block-port values were verified
-- with the same design written with entity instances in place of the
-- blocks (`pin`, `pout`, `ib`); the entity instance, the concurrent read
-- and the alias run on xsim as written here. Every check passes there.
package vhdl_expanded_name_signal_identity_pkg is
    signal sig : bit_vector(0 to 1) := "10";
    signal osig : bit := '1';
end package;

entity vhdl_expanded_name_signal_identity_echo is
    port (i : in bit; o : out bit);
end entity;

architecture a of vhdl_expanded_name_signal_identity_echo is
begin
    o <= i;
end architecture;

use work.vhdl_expanded_name_signal_identity_pkg;

entity vhdl_expanded_name_signal_identity is
end entity;

architecture t of vhdl_expanded_name_signal_identity is
    -- Homographs of the package's signals (the package itself is visible
    -- only by its name, 12.4).
    signal sig : bit_vector(0 to 1) := "01";
    signal osig : bit := '1';
    signal outer : bit := '1';
    signal drv : bit := '0';
    signal pin_i : bit_vector(0 to 1);
    signal ib_i, ob_read, ob_alias, ob_drv, inst_o : bit;
begin
    -- An input port associated with a package signal hidden by `sig`.
    pin : block
        port (i : in bit_vector(0 to 1));
        port map (i => vhdl_expanded_name_signal_identity_pkg.sig);
    begin
        pin_i <= i;
    end block;

    -- An output port driving the package signal, not the local `osig`.
    pout : block
        port (o : out bit := '1');
        port map (o => vhdl_expanded_name_signal_identity_pkg.osig);
    begin
        o <= '0' after 1 ns;
    end block;

    ob : block
        signal outer : bit := '0';
        signal drv : bit := '0';
        alias ao is t.outer;
    begin
        -- Ports associated with the architecture's signals that `outer`
        -- and `drv` of this block hide.
        ib : block
            port (i : in bit; o : out bit := '0');
            port map (i => t.outer, o => t.drv);
        begin
            ib_i <= i;
            o <= '1' after 1 ns;
        end block;
        u : entity work.vhdl_expanded_name_signal_identity_echo
            port map (i => t.outer, o => inst_o);
        ob_read <= t.outer;
        ob_alias <= ao;
        ob_drv <= drv;
    end block;

    check : process
    begin
        sig <= "00";
        wait for 3 ns;
        assert pin_i = "10"
            report "block input port read the local homograph of pkg.sig"
            severity failure;
        assert sig = "00" severity failure;
        assert osig = '1'
            report "block output port drove the local homograph of pkg.osig"
            severity failure;
        assert vhdl_expanded_name_signal_identity_pkg.osig = '0'
            report "block output port did not drive pkg.osig"
            severity failure;
        assert ib_i = '1'
            report "block input port t.outer read the inner outer"
            severity failure;
        assert drv = '1'
            report "block output port t.drv did not drive t.drv"
            severity failure;
        assert ob_drv = '0'
            report "block output port t.drv drove the inner drv"
            severity failure;
        assert inst_o = '1'
            report "entity port t.outer read the inner outer"
            severity failure;
        assert ob_read = '1'
            report "a read of t.outer in the block read the inner outer"
            severity failure;
        assert ob_alias = '1'
            report "alias of t.outer in the block denotes the inner outer"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_expanded_standard_type_attribute_20261126 ====
-- The prefix of a scalar type attribute may be an expanded name of a type
-- or subtype declared in STD.STANDARD (IEEE 1076-2008 8.3, 16.2.2, 16.3):
-- `std.standard.time'low` denotes the same value as `time'low`, in a
-- constant initializer and in a variable assignment.
entity vhdl_expanded_standard_type_attribute_20261126 is
end entity;

architecture rtl of vhdl_expanded_standard_type_attribute_20261126 is
  constant c_low : std.standard.integer := std.standard.integer'low;
begin
  process
    variable low : std.standard.time;
    variable n : std.standard.natural;
  begin
    low := std.standard.time'low;
    n := std.standard.natural'high;
    assert low = time'low
      report "std.standard.time'low differs from time'low" severity failure;
    assert std.standard.time'high = time'high
      report "std.standard.time'high differs from time'high" severity failure;
    assert n = integer'high
      report "std.standard.natural'high differs from integer'high" severity failure;
    assert c_low = integer'low
      report "std.standard.integer'low differs from integer'low" severity failure;
    assert std.standard.boolean'high and not std.standard.boolean'low
      report "std.standard.boolean'high/'low wrong" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_extended_identifier_declarations ====
-- IEEE 1076-2008 15.4.3: an extended identifier is distinct from every basic
-- identifier and keeps its case, so `\K\` and `k` are two constants and a
-- formal `\X\`, a protected method `\Inc\` or a loop parameter `\I\` is
-- found by its own identifier wherever a name or a named association
-- denotes it (gate BE R5: analysis compares the declarations' symbols, not
-- their folded names). Vivado xsim 2025.2.1 and nvc 1.23.1 print PASS.
package be_r5_xid_pkg is
  constant k : integer := 1;
  constant \K\ : integer;
  function f(\X\ : integer; y : integer) return integer;
  function \F\(x : integer) return integer;
end package;

package body be_r5_xid_pkg is
  constant \K\ : integer := 7;
  function f(\X\ : integer; y : integer) return integer is
  begin
    return \X\ * 10 + y;
  end function;
  function \F\(x : integer) return integer is
  begin
    return x + 100;
  end function;
end package body;

use work.be_r5_xid_pkg.all;

entity be_r5_vhdl_extended_identifier_declarations is
end entity;

architecture a of be_r5_vhdl_extended_identifier_declarations is
  type counter is protected
    procedure \Inc\;
    impure function \Get\ return integer;
  end protected;
  type counter is protected body
    variable n : integer := 0;
    procedure \Inc\ is
    begin
      n := n + 1;
    end procedure;
    impure function \Get\ return integer is
    begin
      return n;
    end function;
  end protected body;
  shared variable c : counter;
begin
  process
    variable s : integer := 0;
  begin
    for \I\ in 1 to 3 loop
      s := s + \I\;
      c.\Inc\;
    end loop;
    assert f(\X\ => 4, y => 2) = 42 and s = 6 and c.\Get\ = 3
      and k = 1 and \K\ = 7 and \F\(1) = 101
      report "FAIL f=" & integer'image(f(\X\ => 4, y => 2)) & " s="
        & integer'image(s) & " c=" & integer'image(c.\Get\) & " k="
        & integer'image(k) & " K=" & integer'image(\K\) & " F="
        & integer'image(\F\(1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_extended_identifier_alias ====
-- IEEE 1076-2008 15.4.3, 6.6.2: an extended identifier is distinct from
-- every basic identifier, so the object alias \al\ of s2 and the signal al
-- are two named entities of one declarative region: each name denotes its
-- own object, read and written. F-K-V155. Vivado xsim 2025.2.1 passes.
entity m45_extended_identifier_alias is
end entity m45_extended_identifier_alias;

architecture t of m45_extended_identifier_alias is
  signal al : bit_vector(3 downto 0) := "0101";
  signal s2 : bit_vector(3 downto 0) := "1100";
  alias \al\ : bit_vector(3 downto 0) is s2;
  alias \AL\ : bit is al(3);
begin
  process
  begin
    wait for 1 ns;
    assert al = "0101" and \al\ = "1100" and \AL\ = '0'
      report "FAIL: reads at 1 ns" severity failure;
    \al\(0) <= '1';
    wait for 1 ns;
    assert s2 = "1101" and al = "0101" and \al\ = "1101"
      report "FAIL: write through the alias" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;


-- ==== m45_extended_identifier_deferred_constant ====
-- IEEE 1076-2019 15.4, 4.8: the deferred constant c and the constant \c\
-- are different identifiers; the body's constant c is the full declaration
-- of c, not a redeclaration of \c\ (F-K-V162: the package checks paired
-- declarations by the decoded name). Verified on Vivado xsim 2025.2.1:
-- c=2 ec=4, PASS.
package m45_extended_identifier_deferred_constant_p is
  constant c : integer;
  constant \c\ : integer := 4;
end package;

package body m45_extended_identifier_deferred_constant_p is
  constant c : integer := 2;
end package body;

use work.m45_extended_identifier_deferred_constant_p.all;

entity m45_extended_identifier_deferred_constant is
end entity;

architecture a of m45_extended_identifier_deferred_constant is
begin
  process
  begin
    assert c = 2 report "c = " & integer'image(c) severity failure;
    assert \c\ = 4 report "\c\ = " & integer'image(\c\) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_extended_identifier_parameterless_call ====
-- IEEE 1076-2019 15.4, 8.3: `f` and `\f\` are different identifiers, so
-- `f.x` selects element x of the result of the parameterless function f
-- even with a signal \f\ declared (F-K-V162: the parser's classification
-- sets were keyed by the decoded name and took f.x for a selected name of
-- the signal). Verified on Vivado xsim 2025.2.1: call=9 sig=1, PASS.
entity m45_extended_identifier_parameterless_call is
end entity;

architecture a of m45_extended_identifier_parameterless_call is
  type r is record
    x : integer;
  end record;
  function f return r is
  begin
    return (x => 9);
  end function;
  signal \f\ : r := (x => 1);
begin
  process
  begin
    assert f.x = 9 report "f.x = " & integer'image(f.x) severity failure;
    assert \f\.x = 1 report "\f\.x = " & integer'image(\f\.x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_extended_identifier_path_names ====
-- IEEE 1076-2008 16.2.5, 15.4.3: 'SIMPLE_NAME, 'PATH_NAME and
-- 'INSTANCE_NAME give a basic identifier in lower case and an extended
-- identifier exactly as written, backslashes included; \al\ and al are two
-- named entities with two paths. F-K-V155 (m45). Vivado xsim 2025.2.1
-- prints ":t:l\" for \al\'PATH_NAME (it drops the leading backslash and
-- first character): an xsim defect, so these values follow the LRM text.
entity m45_extended_identifier_path_names is
end entity m45_extended_identifier_path_names;

architecture t of m45_extended_identifier_path_names is
  signal al : bit := '0';
  signal \al\ : bit := '1';
  signal \Q\ : bit := '1';
  signal Mixed : bit := '0';
begin
  process
  begin
    assert al'simple_name = "al" report "FAIL: al'simple_name" severity failure;
    assert \al\'simple_name = "\al\" report "FAIL: \al\'simple_name" severity failure;
    assert Mixed'simple_name = "mixed" report "FAIL: Mixed'simple_name" severity failure;
    assert al'path_name = ":m45_extended_identifier_path_names:al"
      report "FAIL: al'path_name" severity failure;
    assert \al\'path_name = ":m45_extended_identifier_path_names:\al\"
      report "FAIL: \al\'path_name" severity failure;
    assert \Q\'path_name = ":m45_extended_identifier_path_names:\Q\"
      report "FAIL: \Q\'path_name" severity failure;
    assert \al\'instance_name = ":m45_extended_identifier_path_names(t):\al\"
      report "FAIL: \al\'instance_name" severity failure;
    assert al = '0' and \al\ = '1' report "FAIL: values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;


-- ==== m45_extended_identifier_physical_units ====
-- IEEE 1076-2019 15.4, 5.2.4: u, \u\ and \U\ are three units of one
-- physical type (F-K-V162: they were one decoded name: a duplicate unit,
-- then a duplicate local, then u denoting \u\). 'IMAGE gives the primary
-- unit (16.2.2). Verified on Vivado xsim 2025.2.1: u=1 eu=10 big=100
-- x=200 img=200 u, PASS.
entity m45_extended_identifier_physical_units is
end entity;

architecture a of m45_extended_identifier_physical_units is
  type dist is range 0 to 1000000 units
    u;
    \u\ = 10 u;
    \U\ = 100 u;
  end units;
  constant x : dist := 2 \U\;
begin
  process
  begin
    assert dist'pos(u) = 1 report "u" severity failure;
    assert dist'pos(\u\) = 10 report "\u\" severity failure;
    assert dist'pos(\U\) = 100 report "\U\" severity failure;
    assert dist'pos(3 \u\) = 30 report "3 \u\" severity failure;
    assert dist'pos(x) = 200 report "x" severity failure;
    assert dist'image(x) = "200 u" report "image " & dist'image(x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_extended_identifier_distinct_signal_20261127 ====
-- IEEE 1076-2008 15.4.3: an extended identifier is distinct from every basic
-- identifier, so the signals s and \S\ are two declarations (the second
-- one used to be rejected as a duplicate signal declaration). A block and
-- a generate statement each declare their own s, which hides the outer one
-- (12.3). Vivado xsim 2025.2.1 passes every check.
entity vhdl_extended_identifier_distinct_signal_20261127 is
end entity;

architecture sim of vhdl_extended_identifier_distinct_signal_20261127 is
  signal s : integer := 1;
  signal \S\ : integer := 5;
begin
  b : block
    signal s : integer := 2;
  begin
    process
    begin
      assert s = 2 report "FAIL: block s" severity failure;
      assert \S\ = 5 report "FAIL: extended S" severity failure;
      wait;
    end process;
  end block;
  g : for i in 0 to 0 generate
    signal s : integer := 3;
  begin
    process
    begin
      assert s = 3 report "FAIL: generate s" severity failure;
      wait;
    end process;
  end generate;
  process
  begin
    assert s = 1 report "FAIL: outer s" severity failure;
    assert \S\ = 5 report "FAIL: outer extended S" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_extended_identifier_local_package_20261128 ====
-- IEEE 1076-2019 15.4.3, 12.3, 4.7: a package declared in an architecture
-- declares \s\ and \t\; the architecture declares s and t after it. \s\ and
-- s are different identifiers, so neither declaration is a homograph of the
-- other, lp.\s\ selects the package's declaration and s the architecture
-- signal (8.3, 12.4), and a use clause of the package makes \t\ directly
-- visible beside the architecture's t (12.4). Vivado xsim 2025.2.1 does not
-- simulate a package declared in an architecture body (XSIM 43-4187); the
-- values are those the LRM rules above give.
entity vhdl_extended_identifier_local_package_20261128 is
end entity;

architecture sim of vhdl_extended_identifier_local_package_20261128 is
  package lp is
    constant \s\ : bit := '1';
    constant \t\ : integer := 70;
  end package;
  use lp.all;
  signal s : bit := '0';
  constant t : integer := 3;
begin
  process
  begin
    wait for 1 ns;
    assert s = '0' report "FAIL: signal s" severity failure;
    assert lp.\s\ = '1' report "FAIL: lp.\s\" severity failure;
    assert t = 3 report "FAIL: constant t" severity failure;
    assert \t\ = 70 report "FAIL: package \t\" severity failure;
    report "s=" & bit'image(s) & bit'image(lp.\s\) & " t="
      & integer'image(t) & integer'image(\t\);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_extended_identifier_regions_20261128 ====
-- IEEE 1076-2019 15.4.3: an extended identifier is distinct from every
-- basic identifier and from every extended identifier of another letter
-- case, so declarations of s, \s\ and \S\ in one declarative region are not
-- homographs (12.3) and each name denotes the declaration of the
-- identifier it writes (12.4). Forms: three signals s, \S\ and \s\ of one
-- architecture (each driven and read), generics g and \G\, an entity
-- generic \g\ beside a port g, a block signal \s\ beside the architecture
-- s, a function \f\ beside a constant f, a type \word\ beside a signal word,
-- a generate statement labelled \gen\ with parameter \k\ beside a signal
-- gen and a constant k, and a record aggregate choice \F\ (9.3.3.2) naming
-- the only element \F\ of a record type beside the constant f. One
-- assertion per form. Vivado xsim 2025.2.1 passes every check.
entity vhdl_extended_identifier_regions_child_20261128 is
  generic (\g\ : integer := 5);
  port (g : in integer := 3; o : out integer);
end entity;

architecture sim of vhdl_extended_identifier_regions_child_20261128 is
begin
  o <= g * 10 + \g\;
end architecture;

entity vhdl_extended_identifier_regions_20261128 is
  generic (g : integer := 3; \G\ : integer := 5);
end entity;

architecture sim of vhdl_extended_identifier_regions_20261128 is
  signal s : bit := '0';
  signal \S\ : bit := '1';
  signal \s\ : bit := '0';
  constant f : integer := 1;
  function \f\(v : integer) return integer is
  begin
    return v + 10;
  end function;
  type \word\ is range 0 to 99;
  signal word : integer := 4;
  signal gen : integer := 6;
  constant k : integer := 100;
  type sums_t is array (0 to 1) of integer;
  signal sums : sums_t;
  signal child_o : integer;
  type erec_t is record
    \F\ : integer;
  end record;
  constant ev : erec_t := (\F\ => 9);
  signal block_seen : bit;
begin
  child : entity work.vhdl_extended_identifier_regions_child_20261128
    generic map (\g\ => 2)
    port map (g => 4, o => child_o);

  b : block
    signal \s\ : bit := '1';
  begin
    block_seen <= \s\;
  end block;

  \gen\ : for \k\ in 0 to 1 generate
    sums(\k\) <= \k\ + k + gen;
  end generate;

  process
    variable w : \word\ := 42;
  begin
    s <= '1';
    \s\ <= '0';
    \S\ <= '0';
    wait for 1 ns;
    assert s = '1' report "FAIL: signal s" severity failure;
    assert \s\ = '0' report "FAIL: signal \s\" severity failure;
    assert \S\ = '0' report "FAIL: signal \S\" severity failure;
    assert g = 3 report "FAIL: generic g" severity failure;
    assert \G\ = 5 report "FAIL: generic \G\" severity failure;
    assert child_o = 42 report "FAIL: generic \g\ beside port g" severity failure;
    assert block_seen = '1' report "FAIL: block signal \s\" severity failure;
    assert f = 1 report "FAIL: constant f" severity failure;
    assert \f\(2) = 12 report "FAIL: function \f\" severity failure;
    assert w = 42 report "FAIL: type \word\" severity failure;
    assert word = 4 report "FAIL: signal word" severity failure;
    assert sums(0) = 106 report "FAIL: generate parameter \k\ (0)" severity failure;
    assert sums(1) = 107 report "FAIL: generate parameter \k\ (1)" severity failure;
    assert ev.\F\ = 9 report "FAIL: record choice \F\" severity failure;
    report "s=" & bit'image(s) & bit'image(\S\) & bit'image(\s\)
      & " g=" & integer'image(g) & integer'image(\G\)
      & " child=" & integer'image(child_o) & " block=" & bit'image(block_seen)
      & " f=" & integer'image(f) & integer'image(\f\(2))
      & " word=" & integer'image(word) & " sums=" & integer'image(sums(0))
      & integer'image(sums(1)) & " ev=" & integer'image(ev.\F\);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_extremum_null_constants ====
-- A constant initialized with MAXIMUM or MINIMUM has the index range of the
-- operand returned, a null one too (IEEE 1076-2008 5.3.2.4, 6.4.2.2): MAXIMUM
-- of equal operands returns the left one, MINIMUM the right one.
entity bf_vhdl_extremum_null_constants is
end entity;

architecture test of bf_vhdl_extremum_null_constants is
  constant up : string(5 to 4) := "";
  constant down : string(9 downto 12) := "";
  constant word : string(3 to 4) := "ab";
  constant larger : string := maximum(up, down);
  constant smaller : string := minimum(up, down);
  constant least : string := minimum(word, up);
  constant most : string := maximum(up, word);
begin
  process
  begin
    assert larger'left = 5 and larger'right = 4 and larger'length = 0 and larger'ascending
      report "maximum " & integer'image(larger'left) & ":" & integer'image(larger'right)
      severity failure;
    assert smaller'left = 9 and smaller'right = 12 and smaller'length = 0 and not smaller'ascending
      report "minimum " & integer'image(smaller'left) & ":" & integer'image(smaller'right)
      severity failure;
    assert least'left = 5 and least'right = 4 and least'length = 0
      report "least " & integer'image(least'left) & ":" & integer'image(least'right)
      severity failure;
    assert most'left = 3 and most'right = 4 and most = "ab"
      report "most " & integer'image(most'left) & ":" & integer'image(most'right)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_file_open_kind_runtime ====
-- IEEE 1076-2008 5.5.2: FILE_OPEN's OPEN_KIND is an ordinary in-mode
-- constant parameter, so its actual need not be static; the file opens in
-- the mode the actual's value names when the call executes (a variable
-- here, and a formal in a subprogram body lowered once for all its calls,
-- gate BF P2). nvc 1.23.1 and Vivado xsim 2025.2.1 read back "second" and
-- give OPEN_OK.
use std.textio.all;

entity bf_file_open_kind_runtime is
end entity;

architecture test of bf_file_open_kind_runtime is
  procedure open_as(file f : text; name : string; kind : file_open_kind) is
  begin
    file_open(f, name, kind);
  end procedure;
begin
  process
    file f : text;
    variable kind : file_open_kind := write_mode;
    variable l : line;
    variable status : file_open_status;
  begin
    file_open(f, "bf_file_open_kind_runtime.txt", kind);
    write(l, string'("first"));
    writeline(f, l);
    file_close(f);
    kind := append_mode;
    open_as(f, "bf_file_open_kind_runtime.txt", kind);
    write(l, string'("second"));
    writeline(f, l);
    file_close(f);
    kind := read_mode;
    file_open(status, f, "bf_file_open_kind_runtime.txt", kind);
    assert status = open_ok report "FAIL status " & file_open_status'image(status)
      severity failure;
    readline(f, l);
    assert l.all = "first" report "FAIL first line '" & l.all & "'"
      severity failure;
    readline(f, l);
    assert l.all = "second" report "FAIL appended line '" & l.all & "'"
      severity failure;
    file_close(f);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_file_formal_design_files_20261126 ====
-- IEEE 1076-2008 4.2.2.1, 6.5.2, 6.5.7.1: the actual of a formal of class
-- file is a file name; a file declared in a package or an architecture, and
-- an alias of one, are such actuals, and the subprogram writes the file the
-- actual denotes. FILE_CLOSE through the formal closes the actual's file.
-- Expected values from the LRM; also run on Vivado xsim 2025.2.1 (PASS).
use std.textio.all;

package vhdl_file_formal_design_files_20261126_pkg is
    file pf : text open write_mode is "vhdl_file_formal_design_files_pkg.txt";
end package;

use std.textio.all;
use work.vhdl_file_formal_design_files_20261126_pkg.all;

entity vhdl_file_formal_design_files_20261126 is
end entity;

architecture test of vhdl_file_formal_design_files_20261126 is
    procedure put(file f : text; s : string) is
        variable l : line;
    begin
        write(l, s);
        writeline(f, l);
    end procedure;
    procedure done(file f : text) is
    begin
        file_close(f);
    end procedure;
    file af : text open write_mode is "vhdl_file_formal_design_files_arch.txt";
    alias ap is pf;
begin
    process
        file rf : text;
        variable l : line;
        variable status : file_open_status;
    begin
        put(pf, "package file");
        put(ap, "alias of package file");
        put(af, "architecture file");
        done(pf);
        done(af);
        file_open(status, rf, "vhdl_file_formal_design_files_pkg.txt",
            read_mode);
        assert status = open_ok severity error;
        readline(rf, l);
        assert l.all = "package file" report l.all severity error;
        readline(rf, l);
        assert l.all = "alias of package file" report l.all severity error;
        file_close(rf);
        file_open(status, rf, "vhdl_file_formal_design_files_arch.txt",
            read_mode);
        assert status = open_ok severity error;
        readline(rf, l);
        assert l.all = "architecture file" report l.all severity error;
        file_close(rf);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_file_formal_package_file_20261126 ====
-- IEEE 1076-2008 4.2.2.1, 6.5.7.1: the actual of a formal of class file is
-- a file name: STD.TEXTIO's OUTPUT, declared in a package, and an alias of
-- it are such actuals (a file has no mode, 6.5.2). Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (prints both lines, then PASS).
use std.textio.all;

entity vhdl_file_formal_package_file_20261126 is
end entity;

architecture test of vhdl_file_formal_package_file_20261126 is
    procedure put(file f : text; s : string) is
        variable l : line;
    begin
        write(l, s);
        writeline(f, l);
    end procedure;
    alias screen is output;
begin
    process
    begin
        put(output, "file formal: OUTPUT");
        put(screen, "file formal: alias of OUTPUT");
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== be_r5_vhdl_fixed_null_operations ====
-- IEEE 1076-2019 G.4 (fixed_generic_pkg body), 5.3.2.2: the operations of
-- the fixed-point package whose body defines a null argument's result:
-- IS_X is FALSE, the reductions are their neutral elements ('1' for and,
-- '0' for or and xor), FIND_LEFTMOST and FIND_RIGHTMOST return ARG'LOW-1 and
-- ARG'HIGH+1, and STD_MATCH of arguments of different lengths is FALSE
-- (gate BE R5: the fixed lowering owns these natives). Vivado xsim 2025.2.1
-- and nvc 1.23.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity be_r5_vhdl_fixed_null_operations is
end entity;

architecture a of be_r5_vhdl_fixed_null_operations is
begin
  process
    variable n : ufixed(-1 downto 0);
    variable sn : sfixed(-1 downto 0);
    variable v : ufixed(3 downto 0) := "0101";
    variable ok : boolean := true;
  begin
    ok := ok and not is_x(n) and not is_x(sn);
    ok := ok and (and n) = '1' and (or sn) = '0' and (xor n) = '0';
    ok := ok and find_leftmost(n, '1') = -1 and find_rightmost(sn, '1') = 0;
    ok := ok and not std_match(n, v) and std_match(v, v);
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
