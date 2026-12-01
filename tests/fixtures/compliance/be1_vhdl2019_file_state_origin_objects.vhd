-- fsim: top=be1_vhdl2019_file_state_origin_objects(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.3, 5.3.3.2: FILE_OPEN_STATE, FILE_ORIGIN_KIND and
-- RANGE_DIRECTION are enumeration types of STD.STANDARD; objects of them
-- hold their literals and 'IMAGE gives the literal (16.2.2). The printed
-- standard names the direction type RANGE_DIRECTION (IEEE's shipped
-- standard.vhdl says DIRECTION; owner 11-30: the printed text wins).
entity be1_vhdl2019_file_state_origin_objects is end;
architecture a of be1_vhdl2019_file_state_origin_objects is begin
  process
    variable s : file_open_state := state_closed;
    variable k : file_origin_kind := file_origin_begin;
    variable d : range_direction := descending;
  begin
    k := file_origin_end;
    assert file_open_state'image(s) = "state_closed"
      and file_origin_kind'image(k) = "file_origin_end"
      and file_origin_kind'image(file_origin_current) = "file_origin_current"
      and range_direction'image(ascending) = "ascending"
      and range_direction'image(d) = "descending"
      and state_open /= state_closed
      and file_origin_kind'pos(k) = 2
      report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end;
