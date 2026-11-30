-- fsim: top=m45_extended_identifier_path_names(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.5, 15.4.3: 'SIMPLE_NAME, 'PATH_NAME and
-- 'INSTANCE_NAME give a basic identifier in lower case and an extended
-- identifier exactly as written, backslashes included; \al\ and al are two
-- named entities with two paths. F-K-V155 (m45). Vivado xsim 2025.2.1
-- prints ":t:l\" for \al\'PATH_NAME (it drops the leading backslash and
-- first character): an xsim defect, so these values follow the LRM text.
entity m45_extended_identifier_path_names is
end entity m45_extended_identifier_path_names;

architecture t of m45_extended_identifier_path_names is
  signal al : bit := '0';
  signal \al\ : bit := '1';
  signal \Q\ : bit := '1';
  signal Mixed : bit := '0';
begin
  process
  begin
    assert al'simple_name = "al" report "FAIL: al'simple_name" severity failure;
    assert \al\'simple_name = "\al\" report "FAIL: \al\'simple_name" severity failure;
    assert Mixed'simple_name = "mixed" report "FAIL: Mixed'simple_name" severity failure;
    assert al'path_name = ":m45_extended_identifier_path_names:al"
      report "FAIL: al'path_name" severity failure;
    assert \al\'path_name = ":m45_extended_identifier_path_names:\al\"
      report "FAIL: \al\'path_name" severity failure;
    assert \Q\'path_name = ":m45_extended_identifier_path_names:\Q\"
      report "FAIL: \Q\'path_name" severity failure;
    assert \al\'instance_name = ":m45_extended_identifier_path_names(t):\al\"
      report "FAIL: \al\'instance_name" severity failure;
    assert al = '0' and \al\ = '1' report "FAIL: values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;
