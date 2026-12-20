// fsim-expect: FSIM-SV-PACKAGE-003 std=2017
// SPDX-License-Identifier: Apache-2.0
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
