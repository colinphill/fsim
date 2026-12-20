-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 9 legal name-analysis cases of VHDL-2008; the file must compile (run_type_case.cmake).

-- ==== n02_process_use_scope_legal ====
-- IEEE 1076-2019 12.4: control for n02: the use clause serves the process that contains it.
package pk is
  constant KP : integer := 3;
end package;
entity n02l is
end entity;
architecture a of n02l is
begin
  p1 : process
    use work.pk.all;
    variable v : integer := KP;
  begin
    wait;
  end process;
end architecture;

-- ==== n03_use_effective_after_legal ====
-- IEEE 1076-2019 12.4: control for n03: the name after the use clause resolves.
package pq is
  constant KQ : integer := 3;
end package;
entity n03l is
end entity;
architecture a of n03l is
  use work.pq.all;
  constant late : integer := KQ;
begin
end architecture;

-- ==== n04_hidden_legal ====
-- IEEE 1076-2019 12.3: a local declaration of K hides both use-visible Ks. Expected: success.
package p1 is
  constant K : integer := 1;
end package;
package p2 is
  constant K : integer := 2;
end package;
use work.p1.all;
use work.p2.all;
entity n04b is
end entity;
architecture a of n04b is
  constant K : integer := 5;
  constant c : integer := K;
begin
end architecture;

-- ==== n04_expanded_legal ====
-- IEEE 1076-2019 8.3: an expanded name selects one K though both are use-visible. Expected: success.
package p1_c1 is
  constant K : integer := 1;
end package;
package p2_c2 is
  constant K : integer := 2;
end package;
use work.p1_c1.all;
use work.p2_c2.all;
entity n04c is
end entity;
architecture a of n04c is
  constant c : integer := work.p1_c1.K;
  constant d : integer := work.p2_c2.K;
begin
end architecture;

-- ==== n05_overload_homographs_legal ====
-- IEEE 1076-2019 12.4: use-visible overloadable declarations with different profiles are all visible.
-- Expected: success (both calls resolve).
package pf1 is
  function F(x : integer) return integer;
end package;
package body pf1 is
  function F(x : integer) return integer is begin return x; end function;
end package body;
package pf2 is
  function F(x : boolean) return integer;
end package;
package body pf2 is
  function F(x : boolean) return integer is begin return 1; end function;
end package body;
use work.pf1.all;
use work.pf2.all;
entity n05 is
end entity;
architecture a of n05 is
  constant a1 : integer := F(3);
  constant a2 : integer := F(true);
begin
end architecture;

-- ==== n06_expanded_legal ====
-- IEEE 1076-2019 8.3: expanded names with a process-label prefix, entity prefix and package prefix. Expected: success.
package p6 is
  constant PC : integer;
end package;
package body p6 is
  constant PC : integer := 4;
  constant PD : integer := p6.PC;
end package body;
entity n06b is
  generic (G : integer := 2);
  port (pin : in integer := 0);
end entity;
architecture a of n06b is
  constant e1 : integer := n06b.G;
begin
  proc : process
    variable v : integer := 0;
  begin
    proc.v := 1;
    v := pin;
    wait;
  end process;
end architecture;

-- ==== n08_to_string ====
-- IEEE 1076-2019 TO_STRING is predefined from VHDL-2008 on. Compiled with --standard 2008: success.
-- With --standard 1993 expected: FSIM-VHDL-NAME-001 at line 7.
entity n08 is
end entity;
architecture a of n08 is
  constant s : string := to_string(42);
begin
end architecture;

-- ==== n09_user_equality_hides_predefined ====
-- IEEE 1076-2019 12.3 b): an explicit "=" with the same profile hides the implicit predefined "=". Expected: success.
package p9 is
  type rec is record
    a : integer;
  end record;
  function "=" (l, r : rec) return boolean;
end package;
package body p9 is
  function "=" (l, r : rec) return boolean is begin return true; end function;
end package body;
use work.p9.all;
entity n09 is
end entity;
architecture a of n09 is
  signal x, y : rec := (a => 1);
  signal b : boolean;
begin
  b <= (x = y);
end architecture;

-- ==== n10_ieee_with_library_clause_legal ====
-- IEEE 1076-2019 13.2: control for n10 with the library clause. Expected: success.
library ieee;
entity n10l is
end entity;
architecture a of n10l is
  signal s : ieee.std_logic_1164.std_logic;
begin
end architecture;
