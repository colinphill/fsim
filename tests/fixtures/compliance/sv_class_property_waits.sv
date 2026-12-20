// SPDX-License-Identifier: Apache-2.0
// fsim: top=sv_class_property_waits std=2017
// Waits and event controls on class properties of every kind (IEEE
// 1800-2017 9.4.2, 9.4.3): packed, string, queue, fixed and associative
// arrays and class handles, of an object and of the class, changed by a
// process or inside a class method, wake when the value changes.
module sv_class_property_waits;
  class item;
    int count;
    string text;
    int queue[$];
    int fixed[2];
    int map[int];
    item next;
    item list[$];
    static string shared_text;
    static int shared_queue[$];
    static item shared_next;

    function void fill(int value);
      queue.push_back(value);
      text = $sformatf("%0d", value);
      shared_queue.push_back(value);
      count = value;
    endfunction

    // Changes a property of the object and one of the class in one call.
    static function void both(item target, int value);
      target.count = value;
      shared_text = "both";
    endfunction
  endclass

  item a, b;
  int woken;
  time last;

  task automatic expect_wake(int total, time when_woken);
    #1;
    if (woken != total || last != when_woken) begin
      $display("FAIL woken %0d of %0d, last %0t of %0t",
        woken, total, last, when_woken);
      $finish;
    end
  endtask

  task automatic wake();
    woken++;
    last = $time;
  endtask

  initial begin
    a = new;
    b = a;
    fork
      begin wait (a.queue.size() == 1); wake(); end
      begin wait (a.text == "go"); wake(); end
      begin wait (a.count == 5); wake(); end
      begin wait (a.fixed[1] == 7); wake(); end
      begin wait (a.map.exists(3)); wake(); end
      begin wait (a.next != null); wake(); end
      begin wait (a.list.size() == 2); wake(); end
      begin wait (item::shared_text == "all"); wake(); end
      begin wait (item::shared_queue.size() == 1); wake(); end
      begin wait (item::shared_next != null); wake(); end
      begin wait (a.queue.size() == 2 && a.text == "9"); wake(); end
      begin wait (a.count == 11 && item::shared_text == "both"); wake(); end
    join_none
    #1 b.queue.push_back(4);
    expect_wake(1, 1);
    b.text = "go";
    expect_wake(2, 2);
    b.count = 5;
    expect_wake(3, 3);
    b.fixed[1] = 7;
    expect_wake(4, 4);
    b.map[3] = 1;
    expect_wake(5, 5);
    b.next = new;
    expect_wake(6, 6);
    b.list.push_back(b.next);
    expect_wake(6, 6);
    b.list.push_back(null);
    expect_wake(7, 8);
    item::shared_text = "all";
    expect_wake(8, 9);
    item::shared_queue.push_back(1);
    expect_wake(9, 10);
    item::shared_next = b;
    expect_wake(10, 11);
    b.fill(9);
    expect_wake(11, 12);
    item::both(b, 11);
    expect_wake(12, 13);
    $display("PASS");
    $finish;
  end
endmodule
