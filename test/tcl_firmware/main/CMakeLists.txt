idf_component_register(SRCS "main.c")
if(TCL_FIRMWARE_DRAW)
    dgx_tcl_need(draw.tcl)
    # a picture the program lends as &icon, whose size the script asks
    dgx_image_need(icon PNG ../../../examples/first_steps_5_pictures/main/icon.png BITS 4 MASK)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TCL_FIRMWARE_DRAW=1)
else()
    dgx_tcl_need(blink.tcl CONSTANTS house.tcmd)
endif()
