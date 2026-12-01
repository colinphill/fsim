// fsim-expect: FSIM-ELAB-SVSYNC-005 top=top
// fsim-expect-text: must be assignment compatible with the mailbox type
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 15.4.9, 6.22.3, 6.19.3: put takes a value assignment
// compatible with the mailbox type; an int is not assignment compatible
// with an enumeration (it needs a cast). (Vivado xsim 2025.2.1 rejects it:
// VRFC 10-2649.)
typedef enum {R, G} c_t;
module top;
  mailbox #(c_t) me = new;
  int i;
  initial me.put(i);
endmodule
