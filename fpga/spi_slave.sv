// SPI slave for FPGA (iCESugar-pro, ECP5 LFE5U-25F)
//
// Receives 8 bits MSB-first in SPI mode 0 (CPOL=0, CPHA=0: data sampled
// on SCK rising edge, idle SCK low). On CS_n rising edge (end of byte),
// the lower 4 bits are latched to the LEDs.
//
// Port names are uppercase to match the .lpf; the iCESugar-pro has a
// 25 MHz crystal wired to ball P6, used as the system clock for the
// synchronizer.
//
// Note: the on-board RGB LEDs on the iCESugar-pro are active-low. The
// `LED` outputs in this module are active-high (1 = lit). For external
// LEDs wired through 220 ohm resistors to GND that's the right polarity.
// If you instead want to drive the on-board RGB, invert before assigning.

module top (
    input  wire CLK,         // 25 MHz onboard crystal (ball P6)
    input  wire SCK,         // from master Pico GPIO 18
    input  wire MOSI,        // from master Pico GPIO 19
    input  wire CS_n,        // from master Pico GPIO 16 (active low)
    output reg  [3:0] LED    // 4 external LEDs (with 220 ohm resistors)
);

    // -----------------------------------------------------------------
    // Synchronize async SPI signals into the CLK domain to dodge
    // metastability and let us detect edges.
    // -----------------------------------------------------------------
    reg [2:0] sck_sync;
    reg [2:0] cs_sync;
    reg [1:0] mosi_sync;

    always @(posedge CLK) begin
        sck_sync  <= {sck_sync[1:0],  SCK};
        cs_sync   <= {cs_sync[1:0],   CS_n};
        mosi_sync <= {mosi_sync[0],   MOSI};
    end

    wire sck_rising = (sck_sync[2:1] == 2'b01);
    wire cs_rising  = (cs_sync[2:1]  == 2'b01);  // CS_n going high = end of byte
    wire cs_active  = ~cs_sync[1];               // CS_n low (synchronized)

    // -----------------------------------------------------------------
    // Shift register: shift in MSB-first while CS is active and SCK rises.
    // -----------------------------------------------------------------
    reg [7:0] shift_reg;
    reg [3:0] bit_count;

    always @(posedge CLK) begin
        if (~cs_active) begin
            bit_count <= 4'd0;
        end else if (sck_rising) begin
            shift_reg <= {shift_reg[6:0], mosi_sync[1]};
            bit_count <= bit_count + 1'b1;
        end
    end

    // -----------------------------------------------------------------
    // Latch lower nibble to LEDs on CS rising edge (full byte received).
    // -----------------------------------------------------------------
    always @(posedge CLK) begin
        if (cs_rising) begin
            LED <= shift_reg[3:0];
        end
    end

    initial begin
        LED       = 4'b0000;
        shift_reg = 8'b0;
        bit_count = 4'b0;
        sck_sync  = 3'b0;
        cs_sync   = 3'b111;  // CS_n idle high
        mosi_sync = 2'b0;
    end

endmodule