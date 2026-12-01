// fsim-expect: FSIM-ELAB-SVSYNC-005 top=top
// fsim-expect-text: must have a type equivalent to the mailbox type
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 15.4.9, 6.22.2: get, try_get, peek and try_peek take a
// variable of a type equivalent to the mailbox type; a handle of a class
// derived from the mailbox's class is not (a base handle needs $cast to
// become one, 8.16). (Vivado xsim 2025.2.1 rejects it: VRFC 10-900.)
class Base; endclass
class Derived extends Base; endclass
module top;
  mailbox #(Base) mb = new;
  Derived d;
  initial mb.get(d);
endmodule
