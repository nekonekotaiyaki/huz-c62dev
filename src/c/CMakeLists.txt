# src/c

add_library(c62dev_c STATIC
	vartype.h
	vartype.cpp
	message.h
	message.cpp
	clexer.h
	clexer.cpp
	ast.h
	expr.h
	expr.cpp
	parser.h
	parser.cpp
	parser_decl.cpp
	parser_init.cpp
	parser_stmt.cpp
	parser_expr.cpp
	ir.h
	ir.cpp
	gen.h
	gen.cpp
	gen_expr.cpp
	flow.h
	flow.cpp
	opt.h
	opt.cpp
	opt_value.cpp
	opt_reduce.cpp
	regalloc.h
	regalloc.cpp
	emit.h
	emit.cpp
	emit_data.cpp
	dump.h
	dump.cpp
	crun.h
	crun.cpp
	version.h
)

target_include_directories(c62dev_c PUBLIC
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/c
)

target_link_libraries(c62dev_c PUBLIC
	c62dev_sjis
)

target_compile_definitions(c62dev_c PRIVATE
	$<$<CONFIG:Debug>:C62DEV_DEBUG>
)

# huzc
add_executable(huzc
	main.cpp
)

target_link_libraries(huzc PRIVATE
	c62dev_c
)
