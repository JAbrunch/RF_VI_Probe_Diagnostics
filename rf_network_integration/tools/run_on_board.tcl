# xsdb script: program the PL, initialise the PS and start rf_network.elf over JTAG.
# Run through tools/run_on_board.sh, which checks the bitstream hash first.
#
#   xsdb run_on_board.tcl <bit> <ps7_init.tcl> <elf>
#   xsdb run_on_board.tcl --regs              (read S2MM registers of the running app)

proc dma_regs {} {
    targets -set -nocase -filter {name =~ "APU*"}
    set names {CR 0x40400030 SR 0x40400034 DA 0x40400048 LENGTH 0x40400058}
    foreach {name addr} $names {
        puts [format "S2MM_%-6s %s = 0x%08x" $name $addr [mrd -force -value $addr]]
    }
    # GIC distributor: ID 61 (IRQ_F2P[0]) enable / pending bits
    set en [mrd -force -value 0xF8F01104]
    set pend [mrd -force -value 0xF8F01204]
    puts [format "GIC id61 enabled=%d pending=%d" [expr {($en >> 29) & 1}] [expr {($pend >> 29) & 1}]]
}

connect
if {[lindex $argv 0] eq "--regs"} {
    dma_regs
    disconnect
    exit
}

lassign $argv bit ps7 elf

targets -set -nocase -filter {name =~ "APU*"}
rst -system
after 2000

targets -set -nocase -filter {name =~ "xc7z*"}
fpga -file $bit
puts "programmed $bit"

targets -set -nocase -filter {name =~ "APU*"}
source $ps7
ps7_init
ps7_post_config

targets -set -nocase -filter {name =~ "*A9*#0"}
rst -processor
dow $elf
con
puts "started $elf"
disconnect
exit
