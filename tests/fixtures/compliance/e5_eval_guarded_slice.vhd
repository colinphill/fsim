-- fsim: top=e5_eval_guarded_slice(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: "It is an error if the direction of the discrete
-- range is not the same as that of the index range of the array denoted by
-- the prefix of the slice name" and "It is an error if either of the bounds
-- of the discrete range does not belong to the index range of the prefixing
-- array, unless the slice is a null slice" are conditions of the
-- evaluation of the slice name. A sequential statement is evaluated when it
-- is executed (10, 14.7.5): each slice below, of a user array type with
-- locally static bounds, lies under `if go` with go FALSE or `if false`,
-- after the first if statement of the process, so it is never evaluated and
-- the design runs (owner decision 11-26: only an expression evaluated
-- before the run reports the error early).
entity e5_eval_guarded_slice is
end entity;

architecture test of e5_eval_guarded_slice is
begin
  process
    type bits is array (integer range <>) of bit;
    variable b : bits(1 to 8);
    variable c : bits(0 to 2);
    variable go : boolean := false;
  begin
    if go then
      c := b(4 downto 2);
    end if;
    if go then
      c := b(7 to 9);
    end if;
    if false then
      c := b(0 to 2);
    end if;
    report "PASS";
    wait;
  end process;
end architecture;
