-- fsim-expect: FSIM-ELAB-VHRESOLVE-005 top=bf_vhdl_guarded_signal_unresolved std=2008
-- fsim-expect-text: guarded signal 's' must be of a resolved subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.3: a guarded signal of a scalar type is a resolved signal.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_guarded_signal_unresolved is
end entity;

architecture sim of bf_vhdl_guarded_signal_unresolved is
  signal enable : boolean;
  signal s : std_ulogic bus;
begin
  drivers : block (enable) is
  begin
    s <= guarded '1';
  end block;
end architecture;
