# An extension: the commands lamp, described in lamp.tcmd, which dgx_tcl_init() adds by lamp_tcl_init(),
# and the commands shade, described in shade.tcmd, which names an enum of lamp.tcmd though it comes before it
idf_build_get_property(dgx TCL_FIRMWARE_DGX)
idf_component_register(SRCS "lamp.c" INCLUDE_DIRS "." REQUIRES ${dgx})
dgx_tcl_commands(shade.tcmd)
dgx_tcl_commands(lamp.tcmd INIT lamp_tcl_init)
