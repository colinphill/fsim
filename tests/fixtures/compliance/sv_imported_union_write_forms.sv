// fsim: top=sv_imported_union_write_forms std=2017
// SPDX-License-Identifier: Apache-2.0
// Delayed writes to members of imported objects: an explicit import before a wildcard one, an import of an
// inner block, and an object a package exports from another (IEEE 1800-2017 26.3, 26.6). The lookup self-check
// (FSIM_VERIFY_LOOKUP_INDEXES=1) compares each with the packages' declarations. The compilation-unit scope is
// searched after the module's (26.3): the module's wildcard import of the exported object beats a file-level
// wildcard import of a package declaring the same name, and a package variable the module imports by wildcard
// beats a compilation-unit variable of the same name. An import written after a reference does not count there:
// the compilation-unit variable stays visible, and a second package declaring the name is no ambiguity. A class
// typedef of a package keeps its actuals' meaning where it is used (6.18, 26.3): `anchor_width` in
// `typedef AC #(anchor_width) ac_t;` is the package's parameter, also in a module with its own `anchor_width`.
// A typedef's actual the package imported (`imported_width`) is read in that package, not where the type is used.
// A module's own class hides an imported typedef of the same name (26.3): `lc #(5)::t` is the module's class.
// A static call through a class typedef takes the typedef's specialization in a class method (also of a class
// extending another specialization), inside a parameterized class or module, and before a later import; an
// imported typedef of the default specialization is not a module typedef spelled like its class, and a module's
// typedef hides an imported one of its name; a class's member typedef keeps the actuals of the scope that declares it
// (the package's parameter, the class's localparam, the instance's parameter, not a block's name) (8.23, 6.18);
// so do compilation-unit, inherited and module typedefs named in a scope that redeclares an actual's name.
// A member typedef selected through a class specialization (`IufD #(7)::c_t::t`, also through a typedef of it)
// reads that specialization's parameter; an instance in a generate block takes a type actual through a
// compilation-unit typedef with the typedef's actuals (23.10). A static call in a method of a module's class
// through the class's typedef of a specialization over the module's parameter takes each instance's value
// (8.25, 23.2.2).
package sv_imported_union_forms_types;
    typedef union packed { logic [7:0] whole; logic [1:0][3:0] halves; } cell_t;
endpackage

package sv_imported_union_forms_a;
    import sv_imported_union_forms_types::*;
    cell_t cells [0:1];
    cell_t inner [0:1];
endpackage

package sv_imported_union_forms_b;
    import sv_imported_union_forms_types::*;
    cell_t cells [0:1];
    cell_t inner [0:1];
endpackage

package sv_imported_union_forms_c;
    import sv_imported_union_forms_types::*;
    cell_t exported [0:1];
endpackage

package sv_imported_union_forms_d;
    import sv_imported_union_forms_c::*;
    export sv_imported_union_forms_c::exported;
endpackage

package sv_imported_union_forms_e;
    import sv_imported_union_forms_types::*;
    cell_t exported [0:1];
endpackage

package sv_imported_union_forms_f;
    int unit_value = 5;
endpackage

package sv_imported_union_forms_g;
    int later_value = 4;
    int order_value = 6;
    class GC #(int W = 2);
        static function int w();
            return W;
        endfunction
    endclass
    typedef GC #(9) iuf_cu_t;
endpackage

package sv_imported_union_forms_h;
    int order_value = 8;
endpackage

package sv_imported_union_forms_i;
    parameter int anchor_width = 5;
    class AC #(int W = 2);
        typedef logic [W-1:0] t;
        static function int width();
            return W;
        endfunction
    endclass
    typedef AC #(anchor_width) ac_t;
    typedef AC #(6) ac6_t;
    typedef AC dflt_ac_t;
    class ID;
        localparam int id_local = 4;
        typedef AC #(anchor_width) member_t;
        typedef AC #(id_local) local_t;
    endclass
    class ID2 extends ID;
    endclass
endpackage

package sv_imported_union_forms_j;
    parameter int imported_width = 6;
endpackage

package sv_imported_union_forms_k;
    import sv_imported_union_forms_j::*;
    class KC #(int W = 2);
        typedef logic [W-1:0] t;
        static function int width();
            return W;
        endfunction
    endclass
    typedef KC #(imported_width) kc_t;
endpackage

package sv_imported_union_forms_l;
    class LX #(int W = 2);
        typedef logic [W-1:0] t;
    endclass
    typedef LX #(7) lc;
endpackage

import sv_imported_union_forms_e::*;
int unit_value = 7;
int later_value = 9;
class IufC #(int W = 2);
    typedef logic [W-1:0] t;
    static int n = W;
    static function int w();
        return W;
    endfunction
endclass
class IufE #(int V = 1);
    static function int f();
        return V;
    endfunction
endclass
class IufF #(int W = 2);
    typedef IufE #(W) t;
endclass
localparam int iuf_q = 6;
typedef IufC #(iuf_q) iuf_q_t;
typedef IufF #(iuf_q) iuf_f_t;
class IufD #(int V = 1);
    typedef IufC #(V) c_t;
    static function int g();
        return c_t::w();
    endfunction
    static function int tb();
        c_t::t x;
        return $bits(x);
    endfunction
endclass
class IufK;
    localparam int iuf_kq = 4;
    typedef IufC #(iuf_kq) c_t;
endclass
typedef IufC #(6) iuf_cu_t;
typedef IufD #(7) iuf_d7_t;

module iuf_type_sub #(type T = bit, int W = 1);
    initial if ($bits(T) != W)
        $fatal(1, "an instance's type actual through a typedef took the instance's scope: %0d", $bits(T));
endmodule

module iuf_class_sub #(int P = 1);
    class IufCK;
        typedef IufC #(P + 1) kt;
        static function int g();
            return kt::w();
        endfunction
    endclass
    initial if (IufCK::g() != P + 1)
        $fatal(1, "a module class's static call through its typedef took the default: %0d (%0d)", IufCK::g(), P + 1);
endmodule

module iuf_typedef_sub #(int P = 4);
    typedef IufC #(P) c_t;
    class IufM;
        typedef IufC #(P) c_t;
    endclass
    initial begin
        if (c_t::w() != 8)
            $fatal(1, "a typedef of a module parameter's specialization took the default: %0d", c_t::w());
        if (IufM::c_t::w() != 8)
            $fatal(1, "a module class's member typedef of the instance's parameter took the default: %0d",
                IufM::c_t::w());
    end
    initial begin : shadow
        localparam int P = 9;
        if (IufM::c_t::w() != 8)
            $fatal(1, "a module class's member typedef's actual took a block's name: %0d", IufM::c_t::w());
    end
endmodule

module sv_imported_union_write_forms;
    import sv_imported_union_forms_a::cells;
    import sv_imported_union_forms_b::*;
    import sv_imported_union_forms_d::*;
    import sv_imported_union_forms_f::*;
    import sv_imported_union_forms_h::*;
    import sv_imported_union_forms_i::*;
    import sv_imported_union_forms_k::*;
    import sv_imported_union_forms_l::*;
    localparam int anchor_width = 9;
    localparam int id_local = 9;
    localparam int iuf_q = 9;
    localparam int iuf_kq = 9;
    iuf_q_t::t iuf_unit_t;
    IufK::c_t::t iuf_member_t;
    localparam int iuf_bq = 6;
    typedef IufC #(iuf_bq) iuf_b_t;
    typedef IufF #(iuf_bq) iuf_fb_t;
    class IufH extends sv_imported_union_forms_i::ID;
        static function int f();
            return member_t::width();
        endfunction
    endclass
    ac_t::t anchored;
    kc_t::t through_import;
    class lc #(int W = 3);
        typedef logic [W-1:0] t;
    endclass
    lc #(5)::t hidden_by_class;
    IufD #(7)::c_t::t iuf_nested_written;
    iuf_d7_t::c_t::t iuf_nested_typedef;
    typedef sv_imported_union_forms_i::AC #(7) AC;
    typedef sv_imported_union_forms_i::AC ac6_t;
    class IufU;
        function int g();
            return sv_imported_union_forms_i::ac6_t::width();
        endfunction
    endclass
    class IufE extends sv_imported_union_forms_i::AC #(3);
        function int g();
            return sv_imported_union_forms_i::ac6_t::width();
        endfunction
    endclass
    iuf_typedef_sub #(8) typedef_sub();
    iuf_class_sub #(5) class_sub5();
    iuf_class_sub #(6) class_sub6();
    iuf_type_sub #(.T(iuf_b_t::t), .W(6)) type_sub();
    iuf_type_sub #(.T(iuf_q_t::t), .W(6)) unit_type_sub();
    iuf_type_sub #(.T(iuf_d7_t::c_t::t), .W(7)) nested_type_sub();
    if (1) begin : iuf_gen
        iuf_type_sub #(.T(iuf_q_t::t), .W(6)) gen_type_sub();
    end
    initial begin : iuf_shadow
        localparam int iuf_bq = 9;
        if (iuf_b_t::w() != 6 || iuf_b_t::n != 6)
            $fatal(1, "a module typedef's actual took a block's name: %0d %0d", iuf_b_t::w(), iuf_b_t::n);
        if (iuf_fb_t::t::f() != 6)
            $fatal(1, "a class selected through a module typedef took a block's name: %0d", iuf_fb_t::t::f());
    end
    initial begin
        cells[1].whole <= #1 8'h11;
        inner[1].halves <= #1 8'h22;
        exported[0].whole <= #1 8'h33;
        begin : block
            import sv_imported_union_forms_a::inner;
            inner[0].whole <= #1 8'h44;
        end
        #2;
        if (sv_imported_union_forms_a::cells[1] !== 8'h11 || sv_imported_union_forms_b::cells[1] !== 'x
            || sv_imported_union_forms_b::inner[1] !== 8'h22 || sv_imported_union_forms_a::inner[0] !== 8'h44
            || sv_imported_union_forms_b::inner[0] !== 'x || sv_imported_union_forms_c::exported[0] !== 8'h33)
            $fatal(1, "%h %h %h %h %h %h", sv_imported_union_forms_a::cells[1],
                sv_imported_union_forms_b::cells[1], sv_imported_union_forms_b::inner[1],
                sv_imported_union_forms_a::inner[0], sv_imported_union_forms_b::inner[0],
                sv_imported_union_forms_c::exported[0]);
        if (sv_imported_union_forms_e::exported[0] !== 'x)
            $fatal(1, "a file-level wildcard import beat the module's: e::exported[0] = %h",
                sv_imported_union_forms_e::exported[0]);
        if (unit_value !== 5)
            $fatal(1, "a compilation-unit variable beat the module's wildcard import: unit_value = %0d", unit_value);
        if (later_value !== 9)
            $fatal(1, "a wildcard import after the reference beat a compilation-unit variable: later_value = %0d",
                later_value);
        if (order_value !== 8)
            $fatal(1, "a wildcard import after the reference took part: order_value = %0d", order_value);
        if (ac_t::W != 5 || sv_imported_union_forms_i::ac_t::W != 5 || ac_t::width() != 5 || $bits(anchored) != 5)
            $fatal(1, "an imported class typedef's actual took the module's name: %0d %0d %0d %0d", ac_t::W,
                sv_imported_union_forms_i::ac_t::W, ac_t::width(), $bits(anchored));
        if ($bits(through_import) != 6 || kc_t::width() != 6 || sv_imported_union_forms_k::kc_t::width() != 6)
            $fatal(1, "a class typedef's actual the package imported was read where the typedef is used: %0d %0d %0d",
                $bits(through_import), kc_t::width(), sv_imported_union_forms_k::kc_t::width());
        if (sv_imported_union_forms_i::ac_t::width() != 5)
            $fatal(1, "a package-qualified class typedef's static call took the module's name: %0d",
                sv_imported_union_forms_i::ac_t::width());
        begin
            automatic IufU u = new;
            automatic IufE e = new;
            if (u.g() != 6 || e.g() != 6)
                $fatal(1, "a static call through a package typedef in a class method took the class context: %0d %0d",
                    u.g(), e.g());
        end
        if (IufD #(7)::g() != 7)
            $fatal(1, "a typedef of a class parameter's specialization took the default: %0d", IufD #(7)::g());
        if (dflt_ac_t::width() != 2)
            $fatal(1, "a typedef of the default specialization took a module typedef of the class's name: %0d",
                dflt_ac_t::width());
        if (sv_imported_union_forms_i::ID::member_t::width() != 5)
            $fatal(1, "a package class's member typedef's actual took the module's name: %0d",
                sv_imported_union_forms_i::ID::member_t::width());
        if (sv_imported_union_forms_i::ID::local_t::width() != 4)
            $fatal(1, "a package class's member typedef's actual took the module's name for the class's localparam: %0d",
                sv_imported_union_forms_i::ID::local_t::width());
        if ($bits(iuf_unit_t) != 6 || $bits(iuf_q_t::t) != 6)
            $fatal(1, "a compilation-unit typedef's type member took the module's name: %0d %0d",
                $bits(iuf_unit_t), $bits(iuf_q_t::t));
        if ($bits(iuf_member_t) != 4 || $bits(IufK::c_t::t) != 4)
            $fatal(1, "a class's member typedef's type member took the module's name: %0d %0d",
                $bits(iuf_member_t), $bits(IufK::c_t::t));
        if (IufD #(7)::tb() != 7 || IufD #()::tb() != 1)
            $fatal(1, "a type member through a class parameter's typedef took the wrong specialization: %0d %0d",
                IufD #(7)::tb(), IufD #()::tb());
        if (iuf_f_t::t::f() != 6)
            $fatal(1, "a class selected through a compilation-unit typedef took the module's name: %0d",
                iuf_f_t::t::f());
        if (iuf_q_t::w() != 6)
            $fatal(1, "a compilation-unit typedef's actual took the module's name: %0d", iuf_q_t::w());
        if (IufH::f() != 5)
            $fatal(1, "an inherited member typedef's actual took the module's name: %0d", IufH::f());
        if (sv_imported_union_forms_i::ID2::member_t::width() != 5)
            $fatal(1, "a member typedef inherited through a qualified class took the default: %0d",
                sv_imported_union_forms_i::ID2::member_t::width());
        if (ac6_t::width() != 2)
            $fatal(1, "an imported class typedef beat the module's typedef of its name: %0d", ac6_t::width());
        if (iuf_cu_t::w() != 6)
            $fatal(1, "a typedef imported after the static call hid the compilation unit's: %0d", iuf_cu_t::w());
        if ($bits(iuf_nested_written) != 7 || $bits(iuf_nested_typedef) != 7)
            $fatal(1, "a member typedef selected through a class specialization took the default: %0d %0d",
                $bits(iuf_nested_written), $bits(iuf_nested_typedef));
        if ($bits(hidden_by_class) != 5)
            $fatal(1, "a module's class did not hide an imported class typedef of its name: %0d",
                $bits(hidden_by_class));
        $display("PASS");
        $finish;
    end
    import sv_imported_union_forms_g::*;
endmodule
