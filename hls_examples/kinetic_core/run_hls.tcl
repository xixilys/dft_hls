open_project kinetic_core_prj
set_top kinetic_core
add_files src/kinetic_core.cpp -cflags "-std=c++11 -Isrc"
add_files -tb tb/tb_kinetic_core.cpp -cflags "-std=c++11 -Isrc"
open_solution "sol1" -flow_target vivado
set_part {xcvu9p-flgb2104-2-i}
create_clock -period 4.0 -name default
csim_design
csynth_design
cosim_design
exit
