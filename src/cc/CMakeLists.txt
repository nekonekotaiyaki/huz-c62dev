# src/cc

add_library(c62dev_cc STATIC
	ccrun.h
	ccrun.cpp
	version.h
)

target_include_directories(c62dev_cc PUBLIC
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/cc
)

target_link_libraries(c62dev_cc PUBLIC
	c62dev_cp
	c62dev_c
	c62dev_as
	c62dev_lkcli
	c62dev_toolhome
)

target_compile_definitions(c62dev_cc PRIVATE
	$<$<CONFIG:Debug>:C62DEV_DEBUG>
)

# huzcc
add_executable(huzcc
	main.cpp
)

target_link_libraries(huzcc PRIVATE
	c62dev_cc
)
