-- fsim-expect: FSIM-VHDL-INST-005 std=2008 lines=13-29
-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008 lines=32-45
-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008 lines=48-66
-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008 lines=69-91
-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008 lines=94-117
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=120-141
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=144-168
-- fsim-expect: FSIM-VHDL-NAME-012 std=2008 lines=171-193
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 8 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== k5_block_generic_function_profile ====
-- IEEE 1076-2019 6.5.7.2: the actual of a formal generic subprogram
-- denotes a subprogram whose profile conforms to the formal's; WRONG
-- takes and returns BIT, the formal INTEGER.
entity k5_block_generic_function_profile is
end entity;
architecture rtl of k5_block_generic_function_profile is
  function wrong(x : bit) return bit is
  begin
    return x;
  end function;
begin
  blk: block is
    generic (function f(x : integer) return integer);
    generic map (f => wrong);
  begin
  end block blk;
end architecture;

-- ==== vhdl_elab_signal_read_architecture ====
-- IEEE 1076-2008 14.4.1 and NOTE 1: the value of an object a primary of an
-- expression of a declarative item denotes is defined when it is read; a
-- signal of the architecture has no value while its declarative part is
-- elaborated, so it cannot initialize a constant there.
entity vhdl_elab_signal_read_architecture is
end entity;

architecture a of vhdl_elab_signal_read_architecture is
  signal s : integer := 3;
  constant c : integer := s;
begin
end architecture;
-- Vivado xsim 2025.2.1 (11-25): only WARNING [VRFC 10-3813] (initialization depends on signal 's'),
-- then elaborates and runs; lax against IEEE 1076-2008 14.4.1. fsim follows the LRM.

-- ==== vhdl_elab_signal_read_process ====
-- IEEE 1076-2008 14.4.1 NOTE 1: a signal of a block cannot be referenced in
-- expressions of the declarative items of a process statement within it:
-- the variable's initial value is evaluated during elaboration, before any
-- signal has a value.
entity vhdl_elab_signal_read_process is
end entity;

architecture a of vhdl_elab_signal_read_process is
  signal s : integer := 3;
begin
  process
    variable v : integer := s;
  begin
    report integer'image(v);
    wait;
  end process;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): accepted with no diagnostic (runs, prints 3); lax against
-- IEEE 1076-2008 14.4.1 NOTE 1. fsim follows the LRM.

-- ==== vhdl_elab_signal_read_subprogram_formal ====
-- IEEE 1076-2008 14.4.1 NOTE 1, 14.4.2.1: elaborating a subprogram
-- declaration of an architecture elaborates the subtype indication of each
-- formal, so a signal of the architecture read in a formal's range is read
-- during elaboration, before any signal has a value.
entity vhdl_elab_signal_read_subprogram_formal is
end entity;

architecture a of vhdl_elab_signal_read_subprogram_formal is
  signal sg : integer := 103;
  procedure ap(o : out integer range sg to 9999) is
  begin
  end procedure;
begin
  process
    variable x : integer := -1;
  begin
    ap(x);
    report integer'image(x);
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19): accepted, prints -1 (keeps the actual); Vivado xsim 2025.2.1 (12-19): accepted,
-- prints -2147483648. Both are lax against IEEE 1076-2008 14.4.1 NOTE 1; fsim follows the LRM.

-- ==== vhdl_elaboration_shared_variable_read ====
-- IEEE 1076-2008 14.4.1: it is an error if a primary that denotes a shared
-- variable, or a method of the protected type of a shared variable, is
-- evaluated during the elaboration of a declarative item; the initial value
-- of the constant c calls the method get of the shared variable sv.
entity vhdl_elaboration_shared_variable_read is
end entity;

architecture a of vhdl_elaboration_shared_variable_read is
    type counter is protected
        impure function get return integer;
    end protected;
    type counter is protected body
        variable x : integer := 5;
        impure function get return integer is
        begin
            return x;
        end function;
    end protected body;
    shared variable sv : counter;
    constant c : integer := sv.get;
begin
end architecture;
-- Vivado xsim 2025.2.1 (11-25): accepted with no diagnostic; lax against IEEE 1076-2008 14.4.1.
-- fsim follows the LRM.

-- ==== vhdl_index_constraint_generic_type_actual ====
-- IEEE 1076-2008 5.3.2.2, 6.3, 6.5.7.2: the subtype indication of a generic
-- type actual is a subtype indication like any other; WORD_T is already
-- index constrained, so the actual is an error where the generic map is
-- analyzed. Vivado xsim 2025.2.1 also rejects it (VRFC 10-2904, "'word_t'
-- already imposes an index constraint", reported by xelab).
entity vhdl_index_constraint_generic_type_actual_child is
    generic (type data_t);
end entity;

architecture a of vhdl_index_constraint_generic_type_actual_child is
begin
end architecture;

entity vhdl_index_constraint_generic_type_actual is
end entity;

architecture a of vhdl_index_constraint_generic_type_actual is
    subtype word_t is bit_vector(3 downto 0);
begin
    child: entity work.vhdl_index_constraint_generic_type_actual_child
        generic map (word_t(1 downto 0));
end architecture;

-- ==== vhdl_index_constraint_generic_type_component_actual ====
-- IEEE 1076-2008 5.3.2.2, 6.3, 6.5.7.2: the actual of a component's formal
-- generic type is a subtype indication like any other; WORD_T is already
-- index constrained, so the named association is an error where the generic
-- map is analyzed. Vivado xsim 2025.2.1 also rejects it (VRFC 10-2904,
-- reported by xelab).
entity vhdl_index_constraint_generic_type_component_actual_child is
    generic (type data_t);
end entity;

architecture a of vhdl_index_constraint_generic_type_component_actual_child is
begin
end architecture;

entity vhdl_index_constraint_generic_type_component_actual is
end entity;

architecture a of vhdl_index_constraint_generic_type_component_actual is
    subtype word_t is bit_vector(3 downto 0);
    component vhdl_index_constraint_generic_type_component_actual_child is
        generic (type data_t);
    end component;
begin
    child: vhdl_index_constraint_generic_type_component_actual_child
        generic map (data_t => word_t(1 downto 0));
end architecture;

-- ==== vhdl_interface_list_names_own_formal ====
-- IEEE 1076-2008 6.5.6.1: a name that denotes an interface object of a
-- parameter interface list shall not appear in any interface declaration of
-- that list except to declare the object (its NOTE: `procedure X (Y1, Y2:
-- INTEGER; Y3: INTEGER range Y1 to Y2)` is illegal). VHDL-2019 permits it.
entity vhdl_interface_list_names_own_formal is
end entity;

architecture a of vhdl_interface_list_names_own_formal is
  procedure x(y1, y2 : integer; y3 : out integer range y1 to y2) is
  begin
    y3 := y2;
  end procedure;
begin
  process
    variable v : integer;
  begin
    x(1, 4, v);
    report integer'image(v);
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19): rejected ("no visible declaration for Y1"); Vivado xsim 2025.2.1 (12-19):
-- rejected (VRFC 10-2908 'y1' cannot be used within its own interface list).
