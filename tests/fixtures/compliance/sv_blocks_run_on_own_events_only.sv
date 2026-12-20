// SPDX-License-Identifier: Apache-2.0
// fsim: top=sv_blocks_run_on_own_events_only std=2017
//
// A process runs only on its own events (IEEE 1800-2023 9.4.2). Each module
// below joins such a process to other combinational logic of its module, so
// an event of that logic must not run it too.

// `c` and `b` are not in the event list of y: y keeps the b of a's event.
module partial_list(input logic a, c, input logic [3:0] b, output logic [3:0] y, z);
    always @(a) y = b;
    always @(c) z = y;
endmodule

// The same between continuous assignments.
module between_assigns(input logic a, input logic [3:0] x, output logic [3:0] y,
    output wire [3:0] z);
    wire [3:0] w;
    assign w = x;
    always @(a) y = w;
    assign z = y;
endmodule

// Bits of b outside the listed part-select are no event (9.4.2).
module listed_part(input logic c, input logic [7:0] b, output logic [7:0] y, z);
    always @(b[3:0]) y = b;
    always @(c) z = y;
endmodule

// An always block waits first (9.2.2.1): b never changes, y stays x.
module waits_first(input logic c, output logic [3:0] y1, y2, output wire [3:0] z1, z2);
    logic [3:0] b = 4'd1;
    always @(b) y1 = b;
    always @* y2 = b;
    assign z1 = y1 ^ {4{c}};
    assign z2 = y2 ^ {4{c}};
endmodule

// An array element that no event names.
module listed_array(input logic a, c, input logic [3:0] v, input logic w,
    output logic [3:0] y, z);
    logic [3:0] m[4];
    always @(w) m[1] = v;
    always @(a) y = m[1];
    always @(c) z = y;
endmodule

// Counters in the elements of one array.
module counters(input logic a, b, output int n0, n1);
    int cnt[4];
    always @(a) cnt[0]++;
    always @(b) cnt[1] += 1;
    assign n0 = cnt[0];
    assign n1 = cnt[1];
endmodule

// Blocks that do react to all they read, with a temporary and a latch.
module full_lists(input logic en, input logic [7:0] a, output logic [7:0] y, q,
    output wire [7:0] z);
    logic [7:0] t;
    always_comb begin
        t[3:0] = a[7:4];
        t[7:4] = a[3:0];
        if (t[4]) y = t;
        else y = t + 8'd1;
    end
    always_latch if (en) q = y;
    assign z = q ^ 8'd1;
endmodule

module sv_blocks_run_on_own_events_only;
    logic a = 0, c = 0, w = 0, en = 1;
    logic [3:0] b = 1;
    logic [7:0] wide = 8'h11;
    logic [3:0] py, pz, by, ay, az, wy1, wy2;
    wire [3:0] bz, wz1, wz2;
    logic [7:0] ly, lz, fy, fq;
    wire [7:0] fz;
    int n0, n1, errors = 0;
    partial_list u_partial(.a, .c, .b, .y(py), .z(pz));
    between_assigns u_between(.a, .x(b), .y(by), .z(bz));
    listed_part u_part(.c, .b(wide), .y(ly), .z(lz));
    waits_first u_first(.c, .y1(wy1), .y2(wy2), .z1(wz1), .z2(wz2));
    listed_array u_array(.a, .c, .v(b), .w, .y(ay), .z(az));
    counters u_counters(.a, .b(c), .n0, .n1);
    full_lists u_full(.en, .a(wide), .y(fy), .q(fq), .z(fz));

    task check(input string name, input logic [31:0] got, want);
        if (got !== want) begin
            errors++;
            $display("%s: got %h, want %h", name, got, want);
        end
    endtask

    initial begin
        #1 w = 1;
        check("waits_first y1 at start", {28'b0, wy1}, 32'h0000000x);
        check("waits_first y2 at start", {28'b0, wy2}, 32'h0000000x);
        #1 a = 1;
        #1 b = 7;
        wide[0] = 0;
        #1 w = 0;
        #1 wide[7] = 1;
        #1 c = 1;
        #1;
        check("partial_list y", {28'b0, py}, 32'd1);
        check("partial_list z", {28'b0, pz}, 32'd1);
        check("between_assigns y", {28'b0, by}, 32'd1);
        check("between_assigns z", {28'b0, bz}, 32'd1);
        check("listed_part y", {24'b0, ly}, 32'h10);
        check("listed_part z", {24'b0, lz}, 32'h10);
        check("waits_first y1", {28'b0, wy1}, 32'h0000000x);
        check("waits_first y2", {28'b0, wy2}, 32'h0000000x);
        check("waits_first z1", {28'b0, wz1}, 32'h0000000x);
        check("waits_first z2", {28'b0, wz2}, 32'h0000000x);
        check("listed_array y", {28'b0, ay}, 32'd1);
        check("listed_array z", {28'b0, az}, 32'd1);
        check("counters n0", n0, 1);
        check("counters n1", n1, 1);
        check("full_lists y", {24'b0, fy}, 32'h0a);
        check("full_lists q", {24'b0, fq}, 32'h0a);
        check("full_lists z", {24'b0, fz}, 32'h0b);
        en = 0;
        #1 wide = 8'h25;
        #1;
        check("full_lists y later", {24'b0, fy}, 32'h52);
        check("full_lists q later", {24'b0, fq}, 32'h0a);
        if (errors == 0) $display("PASS");
        else $fatal(1, "%0d wrong values", errors);
        $finish;
    end
endmodule
