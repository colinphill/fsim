-- SPDX-License-Identifier: Apache-2.0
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
