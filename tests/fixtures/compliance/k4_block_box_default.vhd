-- fsim: top=k4_block_box_default(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 11.2, 6.5.6.2, 6.5.7.2: the formal generic subprograms of a
-- block header. Analysis decides each actual where the generic map is
-- written (gate BD2 K4), as for an entity or component instantiation; the
-- profile of a formal is read with the generic type T replaced by its
-- actual INTEGER:
--   g       associated with a named actual (TRIPLE);
--   bump    `is <>`, left unassociated: the subprogram with the formal's
--           designator and a conforming profile directly visible at the
--           place of the generic association list, the actuals of a block
--           header being evaluated in the enclosing declarative region
--           (11.2): BUMP of the architecture, not the block's own BUMP;
--   "+"     `is <>`: no user-declared "+" on INTEGER is visible, so the
--           predefined operator of INTEGER (9.2.5);
--   img     a subprogram-name default (IMAGE_OF);
--   h       `is <>` associated with open: the box default as well;
--   val     `is <>` with a result of a type that is not generic.
-- Block `nested` repeats a box default inside block `outer`, whose own BUMP
-- (x + 70) hides the architecture's there (12.3).
entity k4_block_box_default is
end entity;

architecture a of k4_block_box_default is
    function bump (x : integer) return integer is
    begin
        return x + 1;
    end function;
    function triple (x : integer) return integer is
    begin
        return 3 * x;
    end function;
    function image_of (x : integer) return string is
    begin
        return "<" & integer'image(x) & ">";
    end function;
    function h (x : integer) return integer is
    begin
        return x - 2;
    end function;
    function val (x : integer) return integer is
    begin
        return x;
    end function;
    signal r_g, r_bump, r_plus, r_h, r_nested : integer := 0;
    signal r_img : string(1 to 3) := (others => ' ');
begin
    outer : block is
        generic (type t;
                 function g (x : t) return t;
                 function bump (x : t) return t is <>;
                 function "+" (l, r : t) return t is <>;
                 function img (x : t) return string is image_of;
                 function h (x : t) return t is <>;
                 function val (x : t) return integer is <>;
                 v : t);
        generic map (t => integer, g => triple, h => open, v => 5);
        function bump (x : integer) return integer is
        begin
            return x + 70;
        end function;
    begin
        r_g <= val(g(v));
        r_bump <= val(bump(v));
        r_plus <= val(v + v);
        r_img <= img(v);
        r_h <= val(h(v));

        nested : block is
            generic (function bump (x : integer) return integer is <>; n : integer);
            generic map (n => 1);
        begin
            r_nested <= bump(n);
        end block;
    end block;

    -- Each check stops the run with severity failure when it fails.
    check : process
    begin
        wait for 1 ns;
        assert r_g = 15 report "named actual: " & integer'image(r_g) severity failure;
        assert r_bump = 6 report "box default: " & integer'image(r_bump) severity failure;
        assert r_plus = 10 report "predefined box default: " & integer'image(r_plus)
            severity failure;
        assert r_img = "<5>" report "name default: " & r_img severity failure;
        assert r_h = 3 report "open box default: " & integer'image(r_h) severity failure;
        assert r_nested = 71 report "nested box default: " & integer'image(r_nested)
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
