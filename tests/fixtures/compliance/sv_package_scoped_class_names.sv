// fsim: top=sv_package_scoped_class_names std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 26.3, 8.25, 6.18, 8.7: classes, specializations and class
// typedefs of a package named through the package, without an import, in
// declarations constructed by `new` and as type actuals; and a forward class
// typedef completed by a typedef in a module.
package sv_package_scoped_class_names_p;
  class item;
    int x = 4;
  endclass
  class big_item;
    int x = 40;
  endclass
  class pool #(type T = item);
    T kept;
    function new(); kept = new; endfunction
    static function int size(); T t; t = new; return t.x; endfunction
  endclass
  typedef pool #(big_item) pool_t;
  typedef pool_t again_t;
  typedef item item_t;
endpackage
module sv_package_scoped_class_names;
  typedef class later_t;
  class node;
    later_t link;
  endclass
  typedef sv_package_scoped_class_names_p::pool
      #(sv_package_scoped_class_names_p::big_item) later_t;
  sv_package_scoped_class_names_p::pool_t typedefd = new;
  sv_package_scoped_class_names_p::again_t again = new;
  sv_package_scoped_class_names_p::item_t single = new;
  sv_package_scoped_class_names_p::pool
      #(sv_package_scoped_class_names_p::big_item) written = new;
  sv_package_scoped_class_names_p::pool
      #(.T(sv_package_scoped_class_names_p::item)) named = new;
  later_t completed = new;
  int failures;
  function automatic void check(string what, int got, int want);
    if (got != want) begin
      failures++;
      $display("%s: %0d, not %0d", what, got, want);
    end
  endfunction
  initial begin
    automatic sv_package_scoped_class_names_p::pool
        #(sv_package_scoped_class_names_p::item) inner = new;
    automatic node n = new;
    n.link = completed;
    check("typedef", typedefd.kept.x, 40);
    check("typedef of a typedef", again.kept.x, 40);
    check("class typedef", single.x, 4);
    check("written", written.kept.x, 40);
    check("named", named.kept.x, 4);
    check("block", inner.kept.x, 4);
    check("forward", n.link.kept.x, 40);
    check("same type", written == typedefd, 0);
    written = typedefd;
    check("assigned", written == typedefd, 1);
    check("static", sv_package_scoped_class_names_p::pool
        #(sv_package_scoped_class_names_p::big_item)::size(), 40);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
