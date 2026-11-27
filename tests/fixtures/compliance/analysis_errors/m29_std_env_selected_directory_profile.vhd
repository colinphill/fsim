-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.5.7, 10.7, 12.5: DIR_OPEN of STD.ENV takes a DIRECTORY,
-- a path and a status (procedure) or is a function of DIRECTORY and path
-- returning a status; the procedure call STD.ENV.DIR_OPEN(DIR, "fixture")
-- matches neither profile.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8875).
entity m29_std_env_selected_directory_profile is
end entity;

architecture test of m29_std_env_selected_directory_profile is
begin
  process
    variable dir : std.env.directory;
  begin
    std.env.dir_open(dir, "fixture");
    wait;
  end process;
end architecture;
