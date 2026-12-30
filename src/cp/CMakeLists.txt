# src/cp

add_library(c62dev_cp STATIC
	lexer.h
	lexer.cpp
	cpexpr.h
	cpexpr.cpp
	preproc.h
	preproc.cpp
	cprun.h
	cprun.cpp
	version.h
)

target_include_directories(c62dev_cp PUBLIC
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/cp
)

target_link_libraries(c62dev_cp PUBLIC
	c62dev_sjis
	c62dev_toolhome
)

target_compile_definitions(c62dev_cp PRIVATE
	$<$<CONFIG:Debug>:C62DEV_DEBUG>
)

# huzcp
add_executable(huzcp
	main.cpp
)

target_link_libraries(huzcp PRIVATE
	c62dev_cp
)
