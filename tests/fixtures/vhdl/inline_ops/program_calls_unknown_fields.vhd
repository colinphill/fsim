-- SPDX-License-Identifier: Apache-2.0
-- A function reads one INTEGER field of an element of an array of records
-- passed to it 200000 times (IEEE 1076-2019 4.2.1). The records' other
-- fields keep their 'U' default (6.4.2.2: a variable of STD_ULOGIC starts
-- at 'U'), which the function never reads. Its two-state code reads the
-- array with its X planes and hands over only a result that would hold X
-- or 'U', so once the process's code compiles every call runs the
-- function's code directly, never through the kernel's helper or bytecode.
-- The expected values are nvc 1.23.1's.
library ieee;
use ieee.std_logic_1164.all;

package program_calls_unknown_fields_pkg is
    type rec_t is record
        cnt : integer;
        data : std_logic_vector(31 downto 0);
        flag : std_logic;
    end record;
    type arr_t is array (0 to 255) of rec_t;
    function peek(a : arr_t; i : natural) return integer;
end package;

package body program_calls_unknown_fields_pkg is
    function peek(a : arr_t; i : natural) return integer is
    begin
        return a(i).cnt;
    end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.program_calls_unknown_fields_pkg.all;

entity top is
end entity;

architecture test of top is
begin
    process
        variable v : arr_t;
        variable s : integer := 0;
    begin
        for i in v'range loop
            v(i).cnt := i * 7;
        end loop;
        for k in 1 to 200000 loop
            s := (s + peek(v, k mod 256)) mod 65521;
        end loop;
        report "calls unknown fields s=" & integer'image(s)
            & " data(3)=" & to_string(v(3).data) & " flag(3)=" & std_logic'image(v(3).flag);
        wait;
    end process;
end architecture;
