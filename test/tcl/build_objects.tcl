# What the build of test_tcl_build.c compiles besides build.tcl: an object
# of a class of the module, and a bulb, the class in C of build.tcmd, so
# that the firmware keeps the objects the scripts make, but no class of a
# module below a class in C, nor the methods C calls.
oo::class create spare {}
spare new
bulb create hall -watts 40
hall dim -by 2 half
