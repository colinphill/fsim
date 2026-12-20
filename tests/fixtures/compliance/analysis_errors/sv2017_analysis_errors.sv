// fsim-expect: FSIM-SV-PACKAGE-003 std=2017 lines=8-21
// fsim-expect: FSIM-SV-PACKAGE-003 std=2017 lines=24-34
// fsim-expect: FSIM-SV-PACKAGE-003 std=2017 lines=37-51
// SPDX-License-Identifier: Apache-2.0
// Topic file: 3 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== sv_forward_class_completed_by_array ====
// The definition that completes `typedef class t;` is a class: an array of class handles is none (IEEE
// 1800-2017 6.18).
module sv_forward_class_completed_by_array;
    class C;
        int x = 4;
    endclass
    typedef class t;
    typedef C t[2];
    t value;
    initial begin
        value[0] = new;
        $display("%0d", value[0].x);
    end
endmodule

// ==== sv_forward_class_completed_by_integer ====
// The definition that completes `typedef class C;` is a class: a type of another basic data type does not
// conform to the forward declaration (IEEE 1800-2017 6.18).
module sv_forward_class_completed_by_integer;
    typedef class C;
    typedef int C;
    C value;
    initial begin
        value = 3;
        $display("%0d", value);
    end
endmodule

// ==== sv_forward_class_completed_through_typedef ====
// The definition that completes `typedef class t;` is a class: a typedef of a queue of class handles is none,
// given through another typedef too (IEEE 1800-2017 6.18).
module sv_forward_class_completed_through_typedef;
    class C;
        int x = 4;
    endclass
    typedef class t;
    typedef C list_t[$];
    typedef list_t again_t;
    typedef again_t t;
    t value;
    initial begin
        $display("%0d", $bits(value));
    end
endmodule
