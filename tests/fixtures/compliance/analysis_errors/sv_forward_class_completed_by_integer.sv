// fsim-expect: FSIM-SV-PACKAGE-003 std=2017
// SPDX-License-Identifier: Apache-2.0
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
