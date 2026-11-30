-- SPDX-License-Identifier: Apache-2.0
--
-- VITAL memories (IEEE 1076.4-2000 13.5, VitalDeclareMemory) survive a save
-- and a restart (IEEE 1076-2019 20.7): the run is saved at 25 ns, after both
-- processes declared their memories, and the restart continues each process
-- with its memory handle. The reports after 25 ns are the restart's.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_memory.all;

entity top is
end entity;

architecture rtl of top is
  signal count : natural := 0;
begin
  writer : process
    variable memory : VitalMemoryDataType := VitalDeclareMemory(
        NoOfWords => 16, NoOfBitsPerWord => 8, NoOfBitsPerSubWord => 4,
        MemoryLoadFile => "", BinaryLoadFile => false);
  begin
    for i in 1 to 4 loop
      wait for 10 ns;
      count <= count + 1;
      report "writer " & integer'image(i);
    end loop;
    wait;
  end process;

  reader : process
    variable wide : VitalMemoryDataType := VitalDeclareMemory(4, 65);
    variable small : VitalMemoryDataType := VitalDeclareMemory(2, 8);
  begin
    loop
      wait on count;
      report "count " & integer'image(count);
      exit when count = 4;
    end loop;
    wait;
  end process;
end architecture;
