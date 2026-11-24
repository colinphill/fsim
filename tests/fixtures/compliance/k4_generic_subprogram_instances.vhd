-- fsim: top=k4_generic_subprogram_instances(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.4, 6.5.7.2, 9.3.4: a subprogram instantiation is the
-- generic-mapped copy of its uninstantiated subprogram. Covered: a template
-- declared in a package and completed in the package body (the body copy is
-- made for the instance), templates with their bodies in an architecture,
-- instances used as actuals of formal generic subprograms (overloaded
-- instances chosen by profile, 6.5.7.2), and the implicit instance of a call
-- with a generic map whose type actual is O'SUBTYPE (16.2.2).
package k4_templates is
    function pick generic (type t) parameter (sel : boolean; a, b : t) return t;
end package;

package body k4_templates is
    function pick generic (type t) parameter (sel : boolean; a, b : t) return t is
    begin
        if sel then
            return a;
        else
            return b;
        end if;
    end function;
end package body;

use work.k4_templates.all;

entity k4_generic_subprogram_instances is
end entity;

architecture test of k4_generic_subprogram_instances is
    function pick_int is new pick generic map (t => integer);
    function pick_bit is new pick generic map (t => bit);

    procedure get generic (type t; n : t) parameter (x : out t) is
    begin
        x := n;
    end procedure;
    procedure get_one is new get generic map (t => integer, n => 1);
    procedure get_one is new get generic map (t => real, n => 1.5);

    procedure apply generic (
        procedure pint (value : out integer);
        procedure preal (value : out real)
    ) parameter (i : out integer; r : out real) is
    begin
        pint(i);
        preal(r);
    end procedure;
    procedure apply_one is new apply generic map (get_one, get_one);
begin
    process
        variable i : integer;
        variable r : real;
        variable v : bit_vector(3 downto 0) := "1010";
        variable w : bit_vector(3 downto 0);
    begin
        assert pick_int(true, 3, 4) = 3 report "pick_int" severity failure;
        assert pick_bit(false, '1', '0') = '0' report "pick_bit" severity failure;
        apply_one(i, r);
        assert i = 1 report "apply_one integer actual" severity failure;
        assert r = 1.5 report "apply_one real actual" severity failure;
        w := pick generic map (v'subtype) (false, "0000", v);
        assert w = "1010" report "implicit instance" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
