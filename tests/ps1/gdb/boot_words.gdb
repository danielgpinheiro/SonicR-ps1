# Example batch script for tools/ps1/gdb_run.sh: stop at the 41st frame (the boot tests are over by then), print
# the boot words, the counter block and where the stack is; then one frame later.
#   tools/ps1/gdb_run.sh tests/ps1/gdb/boot_words.gdb
set pagination off
set confirm off
target remote localhost:3347
break sr::DemoScene::frame
ignore 1 40
continue
printf "GDB boot done %u pass %02x fail %02x crc %08x\n", g_srBootDone, g_srPass, g_srFail, g_srCrc
printf "GDB frame %u vsyncs %u build_lines %u prims %u stack_free %u\n", g_srFrame, g_srPerf[1], g_srPerf[3], g_srPerf[7], g_srPerf[9]
printf "GDB sp %08x, stack array %08x..%08x\n", $sp, (unsigned)&g_ps1Stack[0], (unsigned)&g_ps1Stack[4096]
continue
printf "GDB frame %u (one frame later)\n", g_srFrame
kill
quit
