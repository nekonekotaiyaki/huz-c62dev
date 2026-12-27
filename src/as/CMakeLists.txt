# src/as

add_library(c62dev_as STATIC
	expr.h
	expr.cpp
	optable.h
	optable.cpp
	symtab.h
	symtab.cpp
	reloc.h
	reloc.cpp
	source.h
	source.cpp
	assembler.h
	assembler.cpp
	assembler_inst.cpp
	assembler_pre.cpp
	assembler_flow.cpp
	assembler_frame.cpp
	asrun.h
	asrun.cpp
	version.h
)

target_include_directories(c62dev_as PUBLIC
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/as
)

target_link_libraries(c62dev_as PUBLIC
	c62dev_hufile
	c62dev_sjis
)

target_compile_definitions(c62dev_as PRIVATE
	$<$<CONFIG:Debug>:C62DEV_DEBUG>
)

# huzas
add_executable(huzas
	main.cpp
)

target_link_libraries(huzas PRIVATE
	c62dev_as
)
