// fsim: top=sv_container_select_targets std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2, 7.4.3, 7.10.1, 7.10.2, 11.5.1: assignments to parts of
// containers. `$` in the index of a queue that is a property of an object is
// that queue's last index, so `h.q[$+1] = v` appends; an indexed part-select
// at a run-time position of an element of a queue, dynamic or associative
// array changes those bits only; a queue of strings that is a member of a
// structure is assigned whole.
module sv_container_select_targets;
  typedef struct {
    string words[$];
    int q[$];
  } store_t;
  class holder;
    int q[$];
    string names[$];
    function void append(int value);
      q[$+1] = value;
    endfunction
  endclass
  holder h;
  store_t s;
  logic [15:0] items[$];
  logic [15:0] sized[];
  logic [15:0] by_key[int];
  int i;
  int failures;

  task automatic check(string what, string got, string want);
    if (got != want) begin
      $display("FAIL %s: got %s want %s", what, got, want);
      failures++;
    end
  endtask

  initial begin
    h = new;
    h.q[$+1] = 4;
    h.q[$+1] = 5;
    h.append(6);
    check("append", $sformatf("%p", h.q), "'{4,5,6}");
    h.q[$] = 7;
    h.q[$-1] = 8;
    check("last", $sformatf("%p", h.q), "'{4,8,7}");
    h.names[$+1] = "a";
    h.names[$+1] = "b";
    h.names[$] = "c";
    check("strings", $sformatf("%p", h.names), "'{\"a\",\"c\"}");
    i = 6;
    items = '{16'h0000, 16'hffff};
    items[0][i+:4] = 4'hf;
    items[1][i-:4] = 4'h0;
    check("queue part", $sformatf("%h %h", items[0], items[1]), "03c0 ff87");
    sized = new[2];
    sized[1] = 16'h0000;
    sized[1][i+:4] = 4'h5;
    check("dynamic array part", $sformatf("%h", sized[1]), "0140");
    by_key[3] = 16'h0000;
    by_key[3][i+:4] = 4'ha;
    check("associative array part", $sformatf("%h %0d", by_key[3], by_key.num()), "0280 1");
    s.words = '{"m", "n"};
    s.words.push_back("o");
    check("member queue", $sformatf("%p %s", s.words, s.words[1]), "'{\"m\",\"n\",\"o\"} n");
    if (failures == 0)
      $display("PASS");
    else
      $fatal(1, "%0d failures", failures);
    $finish;
  end
endmodule
