# src/lk

add_library(c62dev_lk STATIC
	linker.h
	linker.cpp
)

target_include_directories(c62dev_lk PUBLIC
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(c62dev_lk PUBLIC
	c62dev_hufile
)

target_compile_definitions(c62dev_lk PRIVATE
	$<$<CONFIG:Debug>:C62DEV_DEBUG>
)
