-- SPDX-License-Identifier: Apache-2.0
package body pbo_gen is
  constant factor : natural := 7;
  function scaled return natural is begin return n * factor; end function;
end package body;
