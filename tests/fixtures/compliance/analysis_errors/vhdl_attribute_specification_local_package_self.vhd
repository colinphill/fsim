-- fsim-expect: FSIM-VHDL-SEM-118 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2, 4.7: a package declared in a package is a
-- declarative item of that design unit, not a design unit. An attribute
-- specification of entity class package written inside the local package
-- and naming it is not written in the declarative part of the package
-- design unit it names: the design unit holding it is the outer package.
package vhdl_attribute_specification_local_package_self is
  attribute r : integer;
  package lp is
    constant c : integer := 1;
    attribute r of lp : package is 5;
  end package;
end package;
