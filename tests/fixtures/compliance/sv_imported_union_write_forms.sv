// fsim: top=sv_imported_union_write_forms std=2017
// SPDX-License-Identifier: Apache-2.0
// Delayed writes to members of imported objects: an explicit import before a wildcard one, an import of an
// inner block, and an object a package exports from another (IEEE 1800-2017 26.3, 26.6). The lookup self-check
// (FSIM_VERIFY_LOOKUP_INDEXES=1) compares each with the packages' declarations. The compilation-unit scope is
// searched after the module's (26.3): the module's wildcard import of the exported object beats a file-level
// wildcard import of a package declaring the same name, and a package variable the module imports by wildcard
// beats a compilation-unit variable of the same name. An import written after a reference does not count there:
// the compilation-unit variable stays visible, and a second package declaring the name is no ambiguity. A class
// typedef of a package keeps its actuals' meaning where it is used (6.18, 26.3): `anchor_width` in
// `typedef AC #(anchor_width) ac_t;` is the package's parameter, also in a module with its own `anchor_width`.
// A typedef's actual the package imported (`imported_width`) is read in that package, not where the type is used.
// A module's own class hides an imported typedef of the same name (26.3): `lc #(5)::t` is the module's class.
package sv_imported_union_forms_types;
    typedef union packed { logic [7:0] whole; logic [1:0][3:0] halves; } cell_t;
endpackage

package sv_imported_union_forms_a;
    import sv_imported_union_forms_types::*;
    cell_t cells [0:1];
    cell_t inner [0:1];
endpackage

package sv_imported_union_forms_b;
    import sv_imported_union_forms_types::*;
    cell_t cells [0:1];
    cell_t inner [0:1];
endpackage

package sv_imported_union_forms_c;
    import sv_imported_union_forms_types::*;
    cell_t exported [0:1];
endpackage

package sv_imported_union_forms_d;
    import sv_imported_union_forms_c::*;
    export sv_imported_union_forms_c::exported;
endpackage

package sv_imported_union_forms_e;
    import sv_imported_union_forms_types::*;
    cell_t exported [0:1];
endpackage

package sv_imported_union_forms_f;
    int unit_value = 5;
endpackage

package sv_imported_union_forms_g;
    int later_value = 4;
    int order_value = 6;
endpackage

package sv_imported_union_forms_h;
    int order_value = 8;
endpackage

package sv_imported_union_forms_i;
    parameter int anchor_width = 5;
    class AC #(int W = 2);
        typedef logic [W-1:0] t;
        static function int width();
            return W;
        endfunction
    endclass
    typedef AC #(anchor_width) ac_t;
endpackage

package sv_imported_union_forms_j;
    parameter int imported_width = 6;
endpackage

package sv_imported_union_forms_k;
    import sv_imported_union_forms_j::*;
    class KC #(int W = 2);
        typedef logic [W-1:0] t;
        static function int width();
            return W;
        endfunction
    endclass
    typedef KC #(imported_width) kc_t;
endpackage

package sv_imported_union_forms_l;
    class LX #(int W = 2);
        typedef logic [W-1:0] t;
    endclass
    typedef LX #(7) lc;
endpackage

import sv_imported_union_forms_e::*;
int unit_value = 7;
int later_value = 9;

module sv_imported_union_write_forms;
    import sv_imported_union_forms_a::cells;
    import sv_imported_union_forms_b::*;
    import sv_imported_union_forms_d::*;
    import sv_imported_union_forms_f::*;
    import sv_imported_union_forms_h::*;
    import sv_imported_union_forms_i::*;
    import sv_imported_union_forms_k::*;
    import sv_imported_union_forms_l::*;
    localparam int anchor_width = 9;
    ac_t::t anchored;
    kc_t::t through_import;
    class lc #(int W = 3);
        typedef logic [W-1:0] t;
    endclass
    lc #(5)::t hidden_by_class;
    initial begin
        cells[1].whole <= #1 8'h11;
        inner[1].halves <= #1 8'h22;
        exported[0].whole <= #1 8'h33;
        begin : block
            import sv_imported_union_forms_a::inner;
            inner[0].whole <= #1 8'h44;
        end
        #2;
        if (sv_imported_union_forms_a::cells[1] !== 8'h11 || sv_imported_union_forms_b::cells[1] !== 'x
            || sv_imported_union_forms_b::inner[1] !== 8'h22 || sv_imported_union_forms_a::inner[0] !== 8'h44
            || sv_imported_union_forms_b::inner[0] !== 'x || sv_imported_union_forms_c::exported[0] !== 8'h33)
            $fatal(1, "%h %h %h %h %h %h", sv_imported_union_forms_a::cells[1],
                sv_imported_union_forms_b::cells[1], sv_imported_union_forms_b::inner[1],
                sv_imported_union_forms_a::inner[0], sv_imported_union_forms_b::inner[0],
                sv_imported_union_forms_c::exported[0]);
        if (sv_imported_union_forms_e::exported[0] !== 'x)
            $fatal(1, "a file-level wildcard import beat the module's: e::exported[0] = %h",
                sv_imported_union_forms_e::exported[0]);
        if (unit_value !== 5)
            $fatal(1, "a compilation-unit variable beat the module's wildcard import: unit_value = %0d", unit_value);
        if (later_value !== 9)
            $fatal(1, "a wildcard import after the reference beat a compilation-unit variable: later_value = %0d",
                later_value);
        if (order_value !== 8)
            $fatal(1, "a wildcard import after the reference took part: order_value = %0d", order_value);
        if (ac_t::W != 5 || sv_imported_union_forms_i::ac_t::W != 5 || ac_t::width() != 5 || $bits(anchored) != 5)
            $fatal(1, "an imported class typedef's actual took the module's name: %0d %0d %0d %0d", ac_t::W,
                sv_imported_union_forms_i::ac_t::W, ac_t::width(), $bits(anchored));
        if ($bits(through_import) != 6 || kc_t::width() != 6 || sv_imported_union_forms_k::kc_t::width() != 6)
            $fatal(1, "a class typedef's actual the package imported was read where the typedef is used: %0d %0d %0d",
                $bits(through_import), kc_t::width(), sv_imported_union_forms_k::kc_t::width());
        if (sv_imported_union_forms_i::ac_t::width() != 5)
            $fatal(1, "a package-qualified class typedef's static call took the module's name: %0d",
                sv_imported_union_forms_i::ac_t::width());
        if ($bits(hidden_by_class) != 5)
            $fatal(1, "a module's class did not hide an imported class typedef of its name: %0d",
                $bits(hidden_by_class));
        $display("PASS");
        $finish;
    end
    import sv_imported_union_forms_g::*;
endmodule
