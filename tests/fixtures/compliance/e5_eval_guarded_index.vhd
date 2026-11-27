-- fsim: top=e5_eval_guarded_index(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: "It is an error if an index value does not belong to
-- the range of the corresponding index range of the array" is a condition
-- of the evaluation of the indexed name. Elaboration evaluates the
-- declarations of the elaborated declarative parts (14.4.1, 14.4.2.5), not
-- a subprogram body (14.4.2.2, 14.6) or a sequential statement, which is
-- evaluated when it is executed (10, 14.7.5). Each index a(3) below lies
-- outside BIT_VECTOR(1 downto 0) but is never evaluated: in a procedure of
-- the architecture and of a generic-mapped package (4.9, N => 1) under
-- `if N >= 3`, in a procedure that is never called, and in a process
-- statement part under `if false` and under `if go` with go FALSE. The
-- design is legal and prints PASS. Vivado xsim 2025.2.1 accepts it too.
package e5_eval_guarded_index_g is
  generic (N : integer := 2);
  procedure run(x : out bit);
end package;

package body e5_eval_guarded_index_g is
  procedure run(x : out bit) is
    variable a : bit_vector(N downto 0) := (others => '1');
  begin
    x := '0';
    if N >= 3 then
      x := a(3);
    end if;
  end procedure;
end package body;

package e5_eval_guarded_index_i is
  new work.e5_eval_guarded_index_g generic map (N => 1);

entity e5_eval_guarded_index_child is
  generic (N : integer := 2);
  port (done : out boolean);
end entity;

architecture test of e5_eval_guarded_index_child is
  procedure guarded_read(x : out bit) is
    variable a : bit_vector(N downto 0) := (others => '1');
  begin
    x := '0';
    if N >= 3 then
      x := a(3);
    end if;
  end procedure;
  procedure never_called(x : out bit) is
    variable a : bit_vector(N downto 0);
  begin
    x := a(3);
  end procedure;
begin
  process
    variable x, y : bit;
  begin
    guarded_read(x);
    work.e5_eval_guarded_index_i.run(y);
    assert x = '0' and y = '0' report "guarded index evaluated" severity failure;
    done <= true;
    wait;
  end process;
end architecture;

entity e5_eval_guarded_index is
end entity;

architecture test of e5_eval_guarded_index is
  signal done : boolean := false;
  procedure never_called_literal(x : out bit) is
    variable a : bit_vector(1 downto 0);
  begin
    x := a(3);
  end procedure;
begin
  u : entity work.e5_eval_guarded_index_child generic map (N => 1)
    port map (done => done);
  process
    constant c : bit_vector(1 downto 0) := "00";
    variable a : bit_vector(1 downto 0) := "00";
    variable x : bit := '0';
    variable go : boolean := false;
  begin
    if false then
      x := a(3);
      x := c(3);
    end if;
    if go then
      x := a(3);
    end if;
    wait for 1 ns;
    assert done and x = '0' report "wrong result" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
