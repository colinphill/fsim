-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 6 legal type-analysis cases of VHDL-2019; the file must compile (run_type_case.cmake).

-- ==== t35_file_state_origin_2019_legal ====
-- IEEE 1076-2019 16.3 (p. 303): FILE_OPEN_STATE is (STATE_OPEN, STATE_CLOSED) and FILE_ORIGIN_KIND is (FILE_ORIGIN_BEGIN, FILE_ORIGIN_CURRENT, FILE_ORIGIN_END).
-- Expected: success.
-- fsim-standard: 2019
entity t35 is
end entity;
architecture a of t35 is
  constant a : file_open_state := state_open;
  constant b : file_open_state := state_closed;
  constant c : boolean := a < b;
  constant d : file_origin_kind := file_origin_current;
  constant e : boolean := d = file_origin_end and file_origin_begin < d;
  constant f : file_open_state := file_open_state'right;
begin
end architecture;

-- ==== t39_read_write_mode_legal ====
-- IEEE 1076-2019 16.3 (p. 301-302): FILE_OPEN_KIND is (READ_MODE, WRITE_MODE, APPEND_MODE, READ_WRITE_MODE).
-- Expected: success.
-- fsim-standard: 2019
entity t39 is
end entity;
architecture a of t39 is
  constant a : file_open_kind := read_write_mode;
  constant b : boolean := a > append_mode;
begin
end architecture;

-- ==== t41_range_direction_2019_legal ====
-- IEEE 1076-2019 16.3 (p. 288): type RANGE_DIRECTION is (ASCENDING, DESCENDING); the 2019 STANDARD names no type DIRECTION.
-- Expected: success.
-- fsim-standard: 2019
entity t41 is
end entity;
architecture a of t41 is
  constant a : range_direction := ascending;
  constant b : boolean := a /= descending;
begin
end architecture;

-- ==== t45_to_bstring_aliases_2019_legal ====
-- IEEE 1076-2019 5.3.2.4 (p. 65) and 16.3 (p. 300): TO_BSTRING, TO_BINARY_STRING, TO_OCTAL_STRING and TO_HEX_STRING are aliases of BIT_VECTOR's TO_STRING, TO_OSTRING, TO_HSTRING.
-- Expected: success.
-- fsim-standard: 2019
entity t45 is
end entity;
architecture a of t45 is
  constant v : bit_vector(1 to 6) := "101110";
  constant a : string := to_bstring(v);
  constant b : string := to_binary_string(v);
  constant c : string := to_octal_string(v);
  constant d : string := to_hex_string(v & "00");
begin
end architecture;

-- ==== t56_interface_type_parts_legal ====
-- IEEE 1076-2019 5.8.8, 5.8.9: the parts of array and access interface
-- types: "=" of a private element part (5.8.2), ordering, MINIMUM and "&"
-- of a one-dimensional scalar array, the element type of 'ELEMENT, the
-- designated part of a dereferenced access interface type.
-- Expected: success.
-- fsim-standard: 2019
package t56 is
  generic (
    type vec is array (natural range <>) of type is (<>);
    type items is array (natural range <>) of type is private;
    type item_ptr is access type is private);
  function first_is (v : vec; x : vec'element) return boolean;
  function same_first (a, b : items) return boolean;
  function smaller (l, r : vec) return boolean;
  function joined (l, r : vec) return vec;
  function same_target (p, q : item_ptr) return boolean;
end package;
package body t56 is
  function first_is (v : vec; x : vec'element) return boolean is
  begin
    return v(v'left) = x;
  end function;
  function same_first (a, b : items) return boolean is
  begin
    return a(a'left) = b(b'left);
  end function;
  function smaller (l, r : vec) return boolean is
  begin
    return l < r and minimum(l, r) = l;
  end function;
  function joined (l, r : vec) return vec is
  begin
    return l & r(r'left) & r;
  end function;
  function same_target (p, q : item_ptr) return boolean is
  begin
    return p.all = q.all;
  end function;
end package body;

-- ==== t61_record_basic_extended_elements_legal ====
-- IEEE 1076-2019 15.4.3, 5.3.3, 6.5.2: an extended identifier is distinct
-- from every basic identifier, so f, \f\ and \F\ are three record elements
-- and three mode view elements (no duplicate declaration), and each
-- selected name and element-name choice below names one of them. Vivado
-- xsim 2025.2.1 analyzes this source.
-- Expected: OK.
-- fsim-standard: 2019
package t61_pkg is
  type rec is record
    f : integer;
    \f\ : integer;
    \F\ : integer;
  end record;
  view rec_v of rec is
    f : in;
    \f\ : out;
    \F\ : in;
  end view;
end package;

use work.t61_pkg.all;
entity t61 is
end entity;
architecture rtl of t61 is
  signal r : rec := (f => 1, \f\ => 2, \F\ => 3);
  signal s : integer;
begin
  s <= r.f + r.\f\ + r.\F\;
end architecture;
