// fsim-expect: FSIM-ELAB-SVUNION-001 top=sv_imported_tagged_union_delayed_write
// fsim-expect-text: selected union writes require a time-free scalar
// SPDX-License-Identifier: Apache-2.0
// A delayed write to a member of an element of an imported array of tagged unions is refused as one of the module's
// own union is (IEEE 1800-2017 7.3.2, 26.3).
package sv_imported_tagged_union_objects;
    typedef union tagged packed { logic [7:0] A; logic [7:0] B; } tagged_t;
    tagged_t shared [0:1];
endpackage

module sv_imported_tagged_union_delayed_write;
    import sv_imported_tagged_union_objects::*;
    logic [7:0] value = 8'h11;
    initial shared[1].A <= #1 value;
endmodule
