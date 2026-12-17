idf_component_register(SRCS "main.c")
# the script, compiled with the firmware into the module dgx_asset_hello; the firmware keeps only the commands it calls
dgx_tcl_need(hello.tcl)
