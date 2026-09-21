# ============================================================
# Eclypse Z7 + Zmod Digitizer 1430-125
# Project Constraints
#
# SYZYGY Port: A
# ADC: AD9648
# ============================================================


# ============================================================
# 1. CLOCK CONSTRAINTS
# ============================================================

# ------------------------------------------------------------
# System / reference clocks
# ------------------------------------------------------------

# create_clock -period 10.000 -name sys_clk -waveform {0.000 5.000} [get_ports clk]


# ------------------------------------------------------------
# ADC DCO clock
# ------------------------------------------------------------

# Physical pin:
set_property PACKAGE_PIN M19 [get_ports ZmodDcoClkIn]
set_property IOSTANDARD LVCMOS18 [get_ports ZmodDcoClkIn]

# Timing definition:
# create_clock -name ZmodDCO -period 8.000 [get_ports {ZmodDcoClkIn}]


# ------------------------------------------------------------
# Generated clocks
# ------------------------------------------------------------

# create_generated_clock ...


# ============================================================
# 2. ZMOD ADC DATA INTERFACE
# ============================================================

# ------------------------------------------------------------
# ADC parallel DDR data bus
# ------------------------------------------------------------

set_property PACKAGE_PIN N22 [get_ports {ZmodADC_Data[0]}]
set_property PACKAGE_PIN L21 [get_ports {ZmodADC_Data[1]}]
set_property PACKAGE_PIN R16 [get_ports {ZmodADC_Data[2]}]
set_property PACKAGE_PIN J18 [get_ports {ZmodADC_Data[3]}]
set_property PACKAGE_PIN K18 [get_ports {ZmodADC_Data[4]}]
set_property PACKAGE_PIN L19 [get_ports {ZmodADC_Data[5]}]
set_property PACKAGE_PIN L18 [get_ports {ZmodADC_Data[6]}]
set_property PACKAGE_PIN L22 [get_ports {ZmodADC_Data[7]}]
set_property PACKAGE_PIN K20 [get_ports {ZmodADC_Data[8]}]
set_property PACKAGE_PIN P16 [get_ports {ZmodADC_Data[9]}]
set_property PACKAGE_PIN K19 [get_ports {ZmodADC_Data[10]}]
set_property PACKAGE_PIN J22 [get_ports {ZmodADC_Data[11]}]
set_property PACKAGE_PIN J21 [get_ports {ZmodADC_Data[12]}]
set_property PACKAGE_PIN P22 [get_ports {ZmodADC_Data[13]}]

# Electrical standard for ADC data bus
set_property IOSTANDARD LVCMOS18 [get_ports {ZmodADC_Data[*]}]


# ============================================================
# 3. ADC CONTROL / SPI / SYNC
# ============================================================

# ------------------------------------------------------------
# ADC SPI
# ------------------------------------------------------------

# SDIO
set_property PACKAGE_PIN R18 [get_ports ZmodADC_SDIO]
set_property IOSTANDARD LVCMOS18 [get_ports ZmodADC_SDIO]

# Chip select
set_property PACKAGE_PIN M21 [get_ports ZmodADC_CS]
set_property IOSTANDARD LVCMOS18 [get_ports ZmodADC_CS]

# SPI clock
set_property PACKAGE_PIN T18 [get_ports ZmodADC_Sclk]
set_property IOSTANDARD LVCMOS18 [get_ports ZmodADC_Sclk]


# ------------------------------------------------------------
# ADC synchronization
# ------------------------------------------------------------

set_property PACKAGE_PIN M22 [get_ports ZmodSync]
set_property IOSTANDARD LVCMOS18 [get_ports ZmodSync]


# ============================================================
# 4. ZMOD CLOCK GENERATOR INTERFACE
# ============================================================

# ------------------------------------------------------------
# Differential FPGA → clock generator reference
# ------------------------------------------------------------

# set_property PACKAGE_PIN N19 [get_ports {CG_InputClk_p}]
# set_property PACKAGE_PIN N20 [get_ports {CG_InputClk_n}]
# set_property IOSTANDARD DIFF_SSTL18_I [get_ports {CG_InputClk_p}]
# set_property IOSTANDARD DIFF_SSTL18_I [get_ports {CG_InputClk_n}]


# ------------------------------------------------------------
# Clock generator status / control
# ------------------------------------------------------------

# CDCE GPIO1
set_property PACKAGE_PIN T16 [get_ports {CDCE_GPIO_1[0]}]
set_property IOSTANDARD LVCMOS18 [get_ports {CDCE_GPIO_1[0]}]

# CDCE GPIO4
set_property PACKAGE_PIN T19 [get_ports {CDCE_GPIO_4[0]}]
set_property IOSTANDARD LVCMOS18 [get_ports {CDCE_GPIO_4[0]}]

# Reference select
set_property PACKAGE_PIN P18 [get_ports REFSEL]
set_property IOSTANDARD LVCMOS18 [get_ports REFSEL]

# Hardware/software control
set_property PACKAGE_PIN N15 [get_ports HW_SW_CTRL]
set_property IOSTANDARD LVCMOS18 [get_ports HW_SW_CTRL]

# Power-down / reset
set_property PACKAGE_PIN P17 [get_ports PDNout_n]
set_property IOSTANDARD LVCMOS18 [get_ports PDNout_n]


# ============================================================
# 5. CDCE CLOCK GENERATOR I2C
# ============================================================

# ------------------------------------------------------------
# I2C clock
# ------------------------------------------------------------

set_property PACKAGE_PIN T17 [get_ports CDCE_IIC_scl_io]
set_property IOSTANDARD LVCMOS18 [get_ports CDCE_IIC_scl_io]


# ------------------------------------------------------------
# I2C data
# ------------------------------------------------------------

set_property PACKAGE_PIN R19 [get_ports CDCE_IIC_sda_io]
set_property IOSTANDARD LVCMOS18 [get_ports CDCE_IIC_sda_io]


# ============================================================
# 6. INPUT / OUTPUT TIMING
# ============================================================

# ------------------------------------------------------------
# ADC DDR data timing relative to DCO
# ------------------------------------------------------------

# set_input_delay -clock ...
# set_input_delay -clock ...


# ------------------------------------------------------------
# Output timing
# ------------------------------------------------------------

# set_output_delay ...


# ============================================================
# 7. DRIVE / SLEW SETTINGS
# ============================================================

# Only add where required / supported by reference design.

# ADC Sync
set_property DRIVE 4 [get_ports ZmodSync]

# ADC SPI
set_property DRIVE 4 [get_ports ZmodADC_SDIO]
set_property DRIVE 4 [get_ports ZmodADC_CS]
set_property DRIVE 4 [get_ports ZmodADC_Sclk]

## FPGA → CDCE differential reference clock
#set_property SLEW SLOW [get_ports {CG_InputClk_p}]
#set_property SLEW SLOW [get_ports {CG_InputClk_n}]

# ============================================================
# 8. CDC / TIMING EXCEPTIONS
# ============================================================

# ------------------------------------------------------------
# False paths
# ------------------------------------------------------------

# set_false_path ...


# ------------------------------------------------------------
# Clock groups
# ------------------------------------------------------------

# set_clock_groups ...


# ============================================================
# 9. NOTES
# ============================================================

# - Verify every PACKAGE_PIN against the Eclypse Z7 schematic.
# - Verify every IOSTANDARD against the Zmod / Digilent reference design.
# - Do not copy timing constraints blindly from a 100 MS/s design if
#   operating the ADC at 125 MS/s.
# - XDC port names must exactly match the generated top-level wrapper.
# - ADC sample data is transferred on ZmodADC_Data[13:0] + ZmodDcoClkIn.
# - SPI and I2C are configuration/control interfaces, not sample-data paths.

set_property C_CLK_INPUT_FREQ_HZ 300000000 [get_debug_cores dbg_hub]
set_property C_ENABLE_CLK_DIVIDER false [get_debug_cores dbg_hub]
set_property C_USER_SCAN_CHAIN 1 [get_debug_cores dbg_hub]
connect_debug_port dbg_hub/clk [get_nets eclypse_test_i/processing_system7_0/inst/FCLK_CLK_unbuffered[0]]
