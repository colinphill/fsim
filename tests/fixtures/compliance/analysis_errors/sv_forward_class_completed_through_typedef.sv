// fsim-expect: FSIM-SV-PACKAGE-003 std=2017
// SPDX-License-Identifier: Apache-2.0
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
