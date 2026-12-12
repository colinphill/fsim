-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8, audit C2): a package procedure
-- that names a signal by its hierarchy path. What the path resolves to
-- depends on units no key names, so its body is not cached.
package path_pkg is
  procedure read_probe(variable value : out integer);
end package;

package body path_pkg is
  procedure read_probe(variable value : out integer) is
    alias probe is <<signal .tb_path.probe : integer>>;
  begin
    value := probe;
  end procedure;
end package body;
