idf_component_register(SRCS "main.c")
# res/ of the project, packed into build/dgx_romfs/res.romfs and written to the partition res by idf.py flash
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)
