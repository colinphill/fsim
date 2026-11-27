-- fsim: top=k4_param_open_rows_runtime_shape(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- K4 past the parameter-unit budget: a function returning an array of
-- unconstrained arrays from an aggregate whose row has an index range
-- known only at run time (IEEE 1076-2008 9.3.3.3, 5.3.2.2: the element
-- subtype is the row's), ascending and descending rows.
entity k4_param_open_rows_runtime_shape is end entity;
architecture test of k4_param_open_rows_runtime_shape is
    type MemBlockType is array (integer range <>) of integer_vector;
    function RowD(w : integer) return integer_vector is
        variable r : integer_vector(w - 1 downto 0);
    begin
        for i in r'range loop r(i) := 10 * i + 1; end loop;
        return r;
    end function;
    function RowA(w : integer) return integer_vector is
        variable r : integer_vector(0 to w - 1);
    begin
        for i in r'range loop r(i) := 10 * i + 2; end loop;
        return r;
    end function;
    function BlockD(n, w : integer) return MemBlockType is
        constant row : integer_vector(w - 1 downto 0) := RowD(w);
    begin
        return MemBlockType'(n - 1 downto 0 => row);
    end function;
    function BlockA(n, w : integer) return MemBlockType is
        constant row : integer_vector(0 to w - 1) := RowA(w);
    begin
        return MemBlockType'(0 to n - 1 => row);
    end function;
    signal d : MemBlockType(1 to 4)(1 to 3) := BlockD(4, 3);
    signal a : MemBlockType(1 to 4)(1 to 3) := BlockA(4, 3);
begin
    process
    begin
        for i in 1 to 4 loop
            -- BlockD rows are (2 downto 0) = 21,11,1 left to right
            assert d(i)(1) = 21 and d(i)(2) = 11 and d(i)(3) = 1
                report "d row " & integer'image(i) & " = " & integer'image(d(i)(1)) & "," & integer'image(d(i)(2)) & "," & integer'image(d(i)(3)) severity error;
            assert a(i)(1) = 2 and a(i)(2) = 12 and a(i)(3) = 22
                report "a row " & integer'image(i) & " = " & integer'image(a(i)(1)) & "," & integer'image(a(i)(2)) & "," & integer'image(a(i)(3)) severity error;
        end loop;
        report "PASS";
        wait;
    end process;
end architecture;
