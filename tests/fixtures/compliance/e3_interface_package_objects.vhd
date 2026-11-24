-- fsim: top=e3_interface_package_objects(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9: names p.m of an interface package of an
-- entity denote the members of the package instance the generic map
-- associates with p. Two interface packages of the SAME template (p1, p2) are
-- bound to different local instances (different actuals and types), and the
-- same entity is instantiated again with other instances in other positions:
-- the constant, the function, and the subtype p.elem used as a port type each
-- follow the association, not a name or the template.
package e3_ip_template is
    generic (type t; init : t; step : integer;
             function nxt (x : t; s : integer) return t);
    subtype elem is t;
    constant start : t := init;
    function advance (x : t) return t;
end package;

package body e3_ip_template is
    function advance (x : t) return t is
    begin
        return nxt(x, step);
    end function;
end package body;

entity e3_ip_leaf is
    generic (package p1 is new work.e3_ip_template generic map (<>);
             package p2 is new work.e3_ip_template generic map (<>));
    port (i1 : in p1.elem; o1 : out p1.elem; st1 : out p1.elem;
          i2 : in p2.elem; o2 : out p2.elem; st2 : out p2.elem);
end entity;

architecture rtl of e3_ip_leaf is
begin
    o1 <= p1.advance(i1);
    o2 <= p2.advance(i2);
    st1 <= p1.start;
    st2 <= p2.start;
end architecture;

entity e3_interface_package_objects is
end entity;

architecture test of e3_interface_package_objects is
    function rplus (x : real; s : integer) return real is
    begin
        return x + real(s);
    end function;
    package ia is new work.e3_ip_template
        generic map (t => integer, init => 10, step => 3, nxt => "+");
    package ib is new work.e3_ip_template
        generic map (t => integer, init => 100, step => 7, nxt => "+");
    package rc is new work.e3_ip_template
        generic map (t => real, init => 1.5, step => 2, nxt => rplus);

    signal a_i1, a_o1, a_st1, a_i2, a_o2, a_st2 : integer := 0;
    signal b_i1, b_o1, b_st1 : real := 0.0;
    signal b_i2, b_o2, b_st2 : integer := 0;
begin
    -- p1 -> ia (init 10, step 3), p2 -> ib (init 100, step 7)
    u1 : entity work.e3_ip_leaf
        generic map (p1 => ia, p2 => ib)
        port map (a_i1, a_o1, a_st1, a_i2, a_o2, a_st2);
    -- p1 -> rc (real, init 1.5, step 2), p2 -> ia
    u2 : entity work.e3_ip_leaf
        generic map (p1 => rc, p2 => ia)
        port map (b_i1, b_o1, b_st1, b_i2, b_o2, b_st2);

    check : process
    begin
        wait for 1 ns;
        assert a_st1 = 10 and a_st2 = 100 severity failure;
        assert a_o1 = 3 and a_o2 = 7 severity failure;
        assert b_st1 = 1.5 and b_st2 = 10 severity failure;
        assert b_o1 = 2.0 and b_o2 = 3 severity failure;
        a_i1 <= 5;
        a_i2 <= 5;
        b_i1 <= 2.5;
        b_i2 <= 1;
        wait for 1 ns;
        assert a_o1 = 8 and a_o2 = 12 severity failure;
        assert b_o1 = 4.5 and b_o2 = 4 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
