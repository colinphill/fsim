// fsim: top=bf_sv_associative_front_erase std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 7.8, 7.9: associative arrays used as FIFOs (the smallest
// key deleted while larger keys are added) keep their keys, elements,
// order and size; narrow and wide elements, with copies, deletes in the
// middle and delete-all between rounds, checked against a queue model.
module bf_sv_associative_front_erase;
  int unsigned narrow[int];
  bit [129:0] wide[int];
  logic [63:0] fourstate[longint];
  int model[$];
  int errors = 0;
  int next_key = 0;

  function automatic bit [129:0] wide_of(int k);
    return {k[1:0], 64'(k) * 64'h9E37_79B9_7F4A_7C15, 64'(k) ^ 64'hDEAD_BEEF_0000_0001};
  endfunction

  function automatic void check_all(string where);
    int k;
    int i;
    if (narrow.num() != model.size() || wide.num() != model.size()
        || fourstate.num() != model.size()) begin
      $display("FAIL %s size %0d %0d %0d model %0d", where, narrow.num(), wide.num(),
        fourstate.num(), model.size());
      errors++;
      return;
    end
    i = 0;
    if (narrow.first(k)) begin
      do begin
        if (k != model[i] || narrow[k] != 32'(k * 7 + 1) || wide[k] != wide_of(k)
            || fourstate[longint'(k)] !== {32'(k), 32'hXXXX_0000}) begin
          $display("FAIL %s at %0d key %0d model %0d", where, i, k, model[i]);
          errors++;
          return;
        end
        i++;
      end while (narrow.next(k));
    end
    if (i != model.size()) begin
      $display("FAIL %s walked %0d of %0d", where, i, model.size());
      errors++;
    end
  endfunction

  task automatic push(int count);
    repeat (count) begin
      narrow[next_key] = 32'(next_key * 7 + 1);
      wide[next_key] = wide_of(next_key);
      fourstate[longint'(next_key)] = {32'(next_key), 32'hXXXX_0000};
      model.push_back(next_key);
      next_key += 3;
    end
  endtask

  task automatic pop(int count);
    int k;
    repeat (count) begin
      void'(narrow.first(k));
      if (k != model[0]) begin
        $display("FAIL pop first %0d model %0d", k, model[0]);
        errors++;
      end
      narrow.delete(k);
      wide.delete(k);
      fourstate.delete(longint'(k));
      void'(model.pop_front());
    end
  endtask

  task automatic drop_middle();
    int k;
    k = model[model.size() / 2];
    narrow.delete(k);
    wide.delete(k);
    fourstate.delete(longint'(k));
    model.delete(model.size() / 2);
  endtask

  initial begin
    int unsigned narrow_copy[int];
    bit [129:0] wide_copy[int];
    for (int round = 0; round < 3; round++) begin
      push(40);
      check_all("filled");
      for (int step = 0; step < 50; step++) begin
        pop(1 + step % 3);
        push(2);
        if (step % 7 == 0) drop_middle();
        if (step % 11 == 0) check_all("running");
      end
      check_all("drained");
      narrow_copy = narrow;
      wide_copy = wide;
      pop(10);
      if (narrow_copy.num() != model.size() + 10 || wide_copy.num() != model.size() + 10) begin
        $display("FAIL copy size");
        errors++;
      end
      narrow = narrow_copy;
      wide = wide_copy;
      // (The copies keep the popped keys: put them back in the model.)
      model.delete();
      void'(narrow.first(next_key));
      begin
        int k;
        if (narrow.first(k)) begin
          do model.push_back(k); while (narrow.next(k));
        end
        fourstate.delete();
        foreach (model[i]) fourstate[longint'(model[i])] = {32'(model[i]), 32'hXXXX_0000};
        next_key = model[$] + 3;
      end
      check_all("copied back");
      // Insert below the smallest key after the front moved.
      narrow[model[0] - 1] = 32'((model[0] - 1) * 7 + 1);
      wide[model[0] - 1] = wide_of(model[0] - 1);
      fourstate[longint'(model[0] - 1)] = {32'(model[0] - 1), 32'hXXXX_0000};
      model.push_front(model[0] - 1);
      check_all("below front");
      if (round == 1) begin
        narrow.delete();
        wide.delete();
        fourstate.delete();
        model.delete();
        check_all("cleared");
      end
    end
    $display("keys=%0d", model.size());
    if (errors == 0) $display("PASS");
    else $display("FAIL errors=%0d", errors);
    $finish;
  end
endmodule
