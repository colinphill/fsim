// fsim: top=sv_imported_union_member_writes std=2017
// SPDX-License-Identifier: Apache-2.0
// A delayed write to a member of an object an import makes visible (IEEE 1800-2017 26.3, 7.3, 9.4.5), an
// element of an array of packed unions or structures. The lookup self-check (FSIM_VERIFY_LOOKUP_INDEXES=1)
// stopped on these; a normal run was right before.
package sv_imported_union_objects;
    typedef union packed { logic [7:0] whole; logic [1:0][3:0] halves; } cell_t;
    typedef struct packed { logic [3:0] high; logic [3:0] low; } pair_t;
    cell_t cells [0:2];
    pair_t pairs [0:1];
endpackage

module sv_imported_union_member_writes;
    import sv_imported_union_objects::*;
    logic [7:0] value = 8'hA5;
    initial begin
        cells[1].whole <= #1 value;
        cells[2].halves <= #2 8'h3C;
        pairs[1].low <= #1 4'h9;
        pairs[1].high <= #2 4'h6;
        value = 8'h00;
        #3;
        if (cells[0] !== 'x || cells[1] !== 8'hA5 || cells[2] !== 8'h3C
            || pairs[1] !== 8'h69)
            $fatal(1, "%h %h %h %h", cells[0], cells[1], cells[2], pairs[1]);
        $display("PASS");
        $finish;
    end
endmodule
