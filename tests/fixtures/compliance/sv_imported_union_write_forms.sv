// fsim: top=sv_imported_union_write_forms std=2017
// SPDX-License-Identifier: Apache-2.0
// Delayed writes to members of imported objects: an explicit import before a wildcard one, an import of an
// inner block, and an object a package exports from another (IEEE 1800-2017 26.3, 26.6). The lookup self-check
// (FSIM_VERIFY_LOOKUP_INDEXES=1) compares each with the packages' declarations. The compilation-unit scope is
// searched after the module's (26.3): the module's wildcard import of the exported object beats a file-level
// wildcard import of a package declaring the same name, and a package variable the module imports by wildcard
// beats a compilation-unit variable of the same name.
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

import sv_imported_union_forms_e::*;
int unit_value = 7;

module sv_imported_union_write_forms;
    import sv_imported_union_forms_a::cells;
    import sv_imported_union_forms_b::*;
    import sv_imported_union_forms_d::*;
    import sv_imported_union_forms_f::*;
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
        $display("PASS");
        $finish;
    end
endmodule
