// fsim: top=sv_pattern_initializers std=2017
// SPDX-License-Identifier: Apache-2.0
// The items of an assignment pattern convert to the member and element types of the type it
// takes from its context, at every level, also where the value is an elaboration constant: the
// initializers of arrays, queues, parameters and package variables (IEEE 1800-2017 10.9).
package pattern_initializers_pk;
  typedef struct packed { int a; logic [7:0] l; } p;
  typedef struct packed { p x; logic [3:0] n; } nested_p;
  typedef struct { int a; p b; } u;
  typedef struct { int a; string s; } text_u;
  typedef p array_t [2];
  typedef p queue_t [$];
  p pk_array[2] = '{'{1, 2}, '{3, 4}};
  p pk_queue[$] = '{'{1, 2}, '{default: 3}};
  u pk_records[$] = '{'{1, '{2, 3}}};
endpackage

module sv_pattern_initializers;
  import pattern_initializers_pk::*;
  localparam p one = '{1, 2};
  localparam p cast = p'{1, 2};
  localparam logic [39:0] cast_vector = p'{1, 2};
  localparam p parameter_array[2] = '{'{1, 2}, '{3, 4}};
  p fixed[2] = '{'{1, 2}, '{3, 4}};
  p by_index[2] = '{1: '{1, 2}, 0: '{3, 4}};
  int signed_by_index[2] = '{1: 8'shff, 0: 8'hff};
  p keyed_rows[2][1:0] = '{1: '{0: '{1, 2}, 1: '{3, 4}}, 0: '{default: '{5, 6}}};
  int keyed_table[2][2] = '{1: '{7, 8}, default: 9};
  p defaults[3] = '{default: '{1, 2}};
  p casts[2] = '{p'{1, 2}, p'{l: 3, a: 4}};
  p selected[2] = '{one.l == 2 ? '{1, 2} : '{3, 4}, '{default: 5}};
  p repeated[4] = '{4{'{1, 2}}};
  p two[2][2] = '{'{'{1, 2}, '{3, 4}}, '{'{5, 6}, '{7, 8}}};
  p dynamic[] = '{'{1, 2}, '{3, 4}};
  p queue[$] = '{'{1, 2}, '{3, 4}};
  p concatenated[$] = {p'{1, 2}, p'{3, 4}};
  p keyed[int] = '{7: '{1, 2}};
  nested_p nested[$] = '{'{'{1, 2}, 3}};
  array_t named_array = '{'{1, 2}, '{3, 4}};
  queue_t named_queue = '{'{1, 2}};
  logic [1:0][7:0] bytes[2] = '{'{1, 2}, '{default: 3}};
  logic [1:0][1:0][7:0] deep = '{'{1, 2}, '{3, 4}};
  p [1:0] packed_array = '{'{1, 2}, '{3, 4}};
  u records[2] = '{'{1, '{2, 3}}, '{4, '{l: 5, a: 6}}};
  u record_queue[$] = '{'{1, '{2, 3}}, '{4, '{5, 6}}};
  u record_map[string] = '{"k": '{1, '{2, 3}}};
  text_u texts[$] = '{'{1, "x"}, '{3, "yz"}};
  int failures = 0;

  function automatic void check(logic [79:0] actual, logic [79:0] expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %h, expected %h", what, actual, expected);
    end
  endfunction

  function automatic void statics();
    static p kept[2] = '{'{1, 2}, '{3, 4}};
    check(kept[1], 40'h0000000304, "static variable");
  endfunction

  class holder;
    static p shared[2] = '{'{1, 2}, '{3, 4}};
    p own[2] = '{'{1, 2}, '{3, 4}};
  endclass
  holder h = new;

  initial begin
    check(one, 40'h0000000102, "parameter");
    check(cast, 40'h0000000102, "cast");
    check(cast_vector, 40'h0000000102, "cast to a vector");
    check(parameter_array[1], 40'h0000000304, "array parameter");
    check(fixed[0], 40'h0000000102, "array");
    check(by_index[1], 40'h0000000102, "array by index");
    check(signed_by_index[1], -1, "signed value by index");
    check(signed_by_index[0], 255, "unsigned value by index");
    check(keyed_rows[1][0], 40'h0000000102, "row by index");
    check(keyed_rows[1][1], 40'h0000000304, "row by index");
    check(keyed_rows[0][1], 40'h0000000506, "row default");
    check(keyed_table[1][1], 8, "row in order");
    check(keyed_table[0][1], 9, "default of rows");
    check(defaults[2], 40'h0000000102, "array default");
    check(casts[0], 40'h0000000102, "array of casts");
    check(casts[1], 40'h0000000403, "array of casts by name");
    check(selected[0], 40'h0000000102, "selected");
    check(selected[1], 40'h0000000505, "structure default");
    check(repeated[3], 40'h0000000102, "repeated");
    check(two[1][0], 40'h0000000506, "two dimensions");
    check(dynamic[1], 40'h0000000304, "dynamic array");
    check(queue[1], 40'h0000000304, "queue");
    check(concatenated[0], 40'h0000000102, "concatenation");
    check(keyed[7], 40'h0000000102, "associative array");
    check(nested[0], 44'h00000001023, "nested structure");
    check(named_array[0], 40'h0000000102, "array type");
    check(named_queue[0], 40'h0000000102, "queue type");
    check(bytes[0], 16'h0102, "packed array");
    check(bytes[1], 16'h0303, "packed array default");
    check(deep, 32'h01020304, "packed array of arrays");
    check(packed_array, 80'h00000001020000000304, "packed array of structures");
    check(records[0].b, 40'h0000000203, "record member");
    check(records[1].b, 40'h0000000605, "record member by name");
    check(record_queue.size(), 2, "records");
    check(record_queue[1].b, 40'h0000000506, "queue of records");
    check(record_map["k"].b, 40'h0000000203, "map of records");
    check(texts[1].a, 3, "queue of records with text");
    if (texts[1].s != "yz") begin
      failures++;
      $display("FAIL text %s", texts[1].s);
    end
    check(pk_array[1], 40'h0000000304, "package array");
    check(pk_queue[1], 40'h0000000303, "package queue");
    check(pk_records[0].b, 40'h0000000203, "package queue of records");
    check(holder::shared[1], 40'h0000000304, "static property");
    check(h.own[1], 40'h0000000304, "property");
    statics();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
