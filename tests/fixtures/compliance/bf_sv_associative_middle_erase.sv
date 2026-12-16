// fsim: top=bf_sv_associative_middle_erase std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 7.8, 7.9: an associative array of wide elements loses keys
// in its middle, mostly nearer its smallest key (the kernel moves the
// shorter side of its element array), between insertions of larger keys;
// its keys, elements, order and size stay those of a plain array model.
module bf_sv_associative_middle_erase;
  bit [199:0] wide[int];
  bit [199:0] model[0:1199];
  bit live[0:1199];
  int errors = 0;
  int count;
  int key;
  int previous;

  function automatic bit [199:0] value_of(int k, int round);
    return {k[31:0], round[31:0], ~k[31:0], 40'h12_3456_789a, k[31:0] ^ 32'h5a5a_a5a5,
      k[7:0], 24'hc0ffee};
  endfunction

  initial begin
    for (int i = 0; i < 600; i++) begin
      wide[i] = value_of(i, 0);
      model[i] = value_of(i, 0);
      live[i] = 1;
    end
    for (int round = 1; round <= 4; round++) begin
      // Deletes mostly in the older half, some in the newer.
      for (int step = 0; step < 60; step++) begin
        key = (step * 37 + round * 11) % 300 + (step % 7) * 40;
        if (key != 0 && live[key]) begin
          wide.delete(key);
          live[key] = 0;
        end
      end
      // Larger keys arrive.
      for (int step = 0; step < 30; step++) begin
        key = 600 + round * 100 + step;
        wide[key] = value_of(key, round);
        model[key] = value_of(key, round);
        live[key] = 1;
      end
      // Keys, elements and order.
      count = 0;
      previous = -1;
      foreach (wide[k]) begin
        if (k <= previous || !live[k] || wide[k] != model[k])
          errors++;
        previous = k;
        count++;
      end
      for (int i = 0; i < 1200; i++)
        if (live[i] && (!wide.exists(i) || wide[i] != model[i]))
          errors++;
      if (count != wide.num())
        errors++;
    end
    if (errors == 0)
      $display("PASS");
    else
      $display("FAIL errors=%0d", errors);
  end
endmodule
