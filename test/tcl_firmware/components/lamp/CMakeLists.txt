# An extension: the commands lamp, described in lamp.tcmd, which dgx_tcl_init() adds by lamp_tcl_init()
idf_build_get_property(dgx TCL_FIRMWARE_DGX)
idf_component_register(SRCS "lamp.c" INCLUDE_DIRS "." REQUIRES ${dgx})
dgx_tcl_commands(lamp.tcmd INIT lamp_tcl_init)
