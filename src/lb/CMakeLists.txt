# src/lb

add_library(c62dev_lb STATIC
	lbrun.h
	lbrun.cpp
	version.h
)

target_include_directories(c62dev_lb PUBLIC
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/lb
)

target_link_libraries(c62dev_lb PUBLIC
	c62dev_hufile
)

target_compile_definitions(c62dev_lb PRIVATE
	$<$<CONFIG:Debug>:C62DEV_DEBUG>
)

# huzlib
add_executable(huzlib
	main.cpp
)

target_link_libraries(huzlib PRIVATE
	c62dev_lb
)
