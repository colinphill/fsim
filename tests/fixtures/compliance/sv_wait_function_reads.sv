// fsim: top=sv_wait_function_reads std=2017
// SPDX-License-Identifier: Apache-2.0
// A wait statement ends when its condition becomes true (IEEE 1800-2017 9.4.3), whatever made it so:
// also when a function the condition calls reads a variable, a string, a queue, an array element, a
// net, an object's member or a static property that no operand of the condition names.
module sv_wait_function_reads;
  class item;
    int count;
    static int total;
    function int get();
      return count;
    endfunction
  endclass

  item a = new;
  int number, queue[$], array[3];
  string text;
  logic [3:0] source;
  wire [3:0] net = source;
  int woken;
  time last;

  function automatic int read_number();
    return number;
  endfunction
  function automatic int through();
    return read_number() + 1;
  endfunction
  function automatic int read_queue();
    return queue.size();
  endfunction
  function automatic bit read_text(string expected);
    return text == expected;
  endfunction
  function automatic int read_element(int index);
    return array[index];
  endfunction
  function automatic logic [3:0] read_net();
    return net;
  endfunction
  function automatic int read_global();
    return a.count;
  endfunction
  function automatic int read_actual(item object);
    return object.get();
  endfunction
  function automatic int read_static();
    return item::total;
  endfunction

  task automatic expect_wake(int total, time when_woken);
    #1;
    if (woken != total || last != when_woken) begin
      $display("FAIL woken %0d of %0d, last %0t of %0t", woken, total, last, when_woken);
      $finish;
    end
  endtask
  task automatic wake();
    woken++;
    last = $time;
  endtask

  initial begin
    fork
      begin wait (read_number() == 1); wake(); end
      begin wait (through() == 3); wake(); end
      begin wait (read_queue() == 1); wake(); end
      begin wait (read_text("go")); wake(); end
      begin wait (read_element(2) == 5); wake(); end
      begin wait (read_net() == 6); wake(); end
      begin wait (read_global() == 7); wake(); end
      begin wait (read_actual(a) == 8); wake(); end
      begin wait (read_static() == 9); wake(); end
      begin wait (read_number() == 3 && read_text("end")); wake(); end
    join_none
    #1 number = 1;
    expect_wake(1, 1);
    number = 2;
    expect_wake(2, 2);
    queue.push_back(0);
    expect_wake(3, 3);
    text = "go";
    expect_wake(4, 4);
    array[2] = 5;
    expect_wake(5, 5);
    source = 6;
    expect_wake(6, 6);
    a.count = 7;
    expect_wake(7, 7);
    a.count = 8;
    expect_wake(8, 8);
    item::total = 9;
    expect_wake(9, 9);
    text = "end";
    expect_wake(9, 9);
    number = 3;
    expect_wake(10, 11);
    $display("PASS");
    $finish;
  end
endmodule
