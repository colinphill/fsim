-- fsim: top=k3_block_interface_package(rtl) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.5, 6.5.7.2, 11.2, 4.9: an interface package of a block
-- header's generic clause denotes, inside the block, the package instance
-- its generic map associates, as an interface package of an entity does.
-- `api.apply` written in the block is a member of the interface package's
-- formal copy; the block's actual `sel` (bias 3) makes it `sel.apply`, never
-- the uninstantiated package's (default bias 1). Each case computes
-- apply(2) = 2 + 3 = 5:
--   r_block       a block whose generic clause also has a generic type, with
--                 a port;
--   r_pkgonly     a block whose only generic is the interface package;
--   r_entity      an entity instantiation (the reference);
--   r_nested      a block that passes its interface package on to an inner
--                 block (`api => api`, 6.5.7.2: the actual is the outer
--                 block's interface package, which denotes `sel`);
--   r_forwarded   an entity instantiated inside a block, given the block's
--                 interface package.
package k3_bip_math is
  generic (bias : integer := 1);
  constant offset : integer := bias;
  function apply(value : integer) return integer;
end package;

package body k3_bip_math is
  function apply(value : integer) return integer is
  begin
    return value + offset;
  end function;
end package body;

entity k3_bip_leaf is
  generic (package api is new work.k3_bip_math generic map (<>));
  port (o : out integer);
end entity;

architecture rtl of k3_bip_leaf is
begin
  process
  begin
    o <= api.apply(2);
    wait;
  end process;
end architecture;

entity k3_block_interface_package is
end entity;

architecture rtl of k3_block_interface_package is
  package sel is new work.k3_bip_math generic map (bias => 3);
  signal r_block, r_pkgonly, r_entity, r_nested, r_forwarded : integer := 0;
begin
  b1: block is
    generic (type item_t; package api is new work.k3_bip_math generic map (<>));
    generic map (item_t => integer, api => sel);
    port (o : out integer);
    port map (o => r_block);
  begin
    process
    begin
      o <= api.apply(2);
      wait;
    end process;
  end block;

  b2: block is
    generic (package api is new work.k3_bip_math generic map (<>));
    generic map (api => sel);
  begin
    process
    begin
      r_pkgonly <= api.apply(2);
      wait;
    end process;
  end block;

  u: entity work.k3_bip_leaf generic map (api => sel) port map (o => r_entity);

  outer: block is
    generic (package api is new work.k3_bip_math generic map (<>));
    generic map (api => sel);
  begin
    inner: block is
      generic (package api is new work.k3_bip_math generic map (<>));
      generic map (api => api);
    begin
      process
      begin
        r_nested <= api.apply(2);
        wait;
      end process;
    end block;
  end block;

  holder: block is
    generic (package api is new work.k3_bip_math generic map (<>));
    generic map (api => sel);
  begin
    child: entity work.k3_bip_leaf generic map (api => api) port map (o => r_forwarded);
  end block;

  process
  begin
    wait for 1 ns;
    if r_block = 5 and r_pkgonly = 5 and r_entity = 5 and r_nested = 5
      and r_forwarded = 5 then
      report "PASS";
    else
      report "r_block=" & integer'image(r_block)
        & " r_pkgonly=" & integer'image(r_pkgonly)
        & " r_entity=" & integer'image(r_entity)
        & " r_nested=" & integer'image(r_nested)
        & " r_forwarded=" & integer'image(r_forwarded)
        severity failure;
    end if;
    wait;
  end process;
end architecture;
