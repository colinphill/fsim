-- fsim: top=bf_uvvm_protected_self_parameter(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.2: only a method (a subprogram declared in the protected
-- type declaration) is barred from access and file parameters; a subprogram
-- declared only in the protected type body may take an access parameter, and
-- a method may take a parameter of a protected type, including its own,
-- whose name is visible from `is` (12.3). Within the body the type's name
-- denotes the protected type: the body declares no second named entity
-- (5.6.1, 5.6.3; 12.3 homographs), so Merge's body conforms to its
-- declaration (4.10). UVVM 2026.10.27 func_cov_pkg (add_cross) and
-- generic_queue_pkg / rand_pkg use both; nvc issue589 is the first.
-- fsim reported FSIM-FE-VHSTD-003 and FSIM-FE-VHDECL-005.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 deviates: on an access-free variant
-- it gives 3 for Left.Merge(Right) (Other.Get read from Left, not Right; the
-- LRM gives 3 + 4 = 7), and on this fixture its kernel stops with a fatal
-- error; the LRM values are kept. (The cell is allocated on first use: xsim
-- also does not run an allocator initializer of a protected body variable.)
package bf_uvvm_protected_self_p is
  type Counter is protected
    procedure Add(N : integer);
    procedure Merge(variable Other : inout Counter);
    impure function Get return integer;
  end protected Counter;
end package;

package body bf_uvvm_protected_self_p is
  type Int_Ptr is access integer;
  type Counter is protected body
    variable Value : Int_Ptr;
    procedure Bump(variable Cell : inout Int_Ptr; N : integer) is
    begin
      if Cell = null then
        Cell := new integer'(0);
      end if;
      Cell.all := Cell.all + N;
    end procedure;
    procedure Add(N : integer) is
    begin
      Bump(Value, N);
    end procedure;
    procedure Merge(variable Other : inout Counter) is
    begin
      Bump(Value, Other.Get);
    end procedure;
    impure function Get return integer is
    begin
      if Value = null then
        return 0;
      end if;
      return Value.all;
    end function;
  end protected body Counter;
end package body;

use work.bf_uvvm_protected_self_p.all;
entity bf_uvvm_protected_self_parameter is
end entity;

architecture t of bf_uvvm_protected_self_parameter is
  shared variable Left, Right : Counter;
begin
  process
  begin
    Left.Add(3);
    Right.Add(4);
    Left.Merge(Right);
    assert Left.Get = 7 report "FAIL: merge" severity failure;
    assert Right.Get = 4 report "FAIL: other changed" severity failure;
    Right.Merge(Left);
    assert Right.Get = 11 report "FAIL: reverse merge" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
