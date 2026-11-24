-- fsim: top=e3_interface_package_nested(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.5, 6.5.7.2: an interface package whose template has its
-- own generic package: `c.parent.t` and `c.parent.parent_k` denote the members
-- of the instance associated with the nested package generic of the instance
-- c is bound to (nvc issue1528). Two bindings of the same entity use
-- different parent instances (k = 42 and k = 7) and different conversions.
package e3_ip_parent is
    generic (type t; k : t);
    constant parent_k : t := k;
end package;

package e3_ip_child is
    generic (type t;
             package parent is new work.e3_ip_parent generic map (<>);
             function conv (x : t) return integer);
    function child_val (x : t) return integer;
end package;

package body e3_ip_child is
    function child_val (x : t) return integer is
    begin
        return conv(x) + 1;
    end function;
end package body;

entity e3_ip_dummy is
    generic (package c is new work.e3_ip_child generic map (<>));
    port (a : in c.t; r : out integer; pk : out c.parent.t);
end entity;

architecture rtl of e3_ip_dummy is
begin
    r <= c.child_val(a);
    pk <= c.parent.parent_k;
end architecture;

entity e3_interface_package_nested is
end entity;

architecture test of e3_interface_package_nested is
    function twice (x : integer) return integer is
    begin
        return x * 2;
    end function;
    function negate (x : integer) return integer is
    begin
        return -x;
    end function;
    package par1 is new work.e3_ip_parent generic map (t => integer, k => 42);
    package par2 is new work.e3_ip_parent generic map (t => integer, k => 7);
    package ch1 is new work.e3_ip_child
        generic map (t => par1.t, parent => par1, conv => twice);
    package ch2 is new work.e3_ip_child
        generic map (t => par2.t, parent => par2, conv => negate);
    signal a, r1, r2, pk1, pk2 : integer := 0;
begin
    d1 : entity work.e3_ip_dummy generic map (c => ch1) port map (a, r1, pk1);
    d2 : entity work.e3_ip_dummy generic map (c => ch2) port map (a, r2, pk2);

    check : process
    begin
        a <= 5;
        wait for 1 ns;
        assert r1 = 11 and pk1 = 42 severity failure;
        assert r2 = -4 and pk2 = 7 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
