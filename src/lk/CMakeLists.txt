# src/lk

add_library(c62dev_lk STATIC
	linker.h
	linker.cpp
	outfmt.h
	outfmt.cpp
	mapfile.h
	mapfile.cpp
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

# コマンドラインとファイルの入出力
add_library(c62dev_lkcli STATIC
	cmdline.h
	cmdline.cpp
	lkrun.h
	lkrun.cpp
)

target_include_directories(c62dev_lkcli PUBLIC
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/lk
)

target_link_libraries(c62dev_lkcli PUBLIC
	c62dev_lk
)

# huzlk
add_executable(huzlk
	main.cpp
)

target_link_libraries(huzlk PRIVATE
	c62dev_lkcli
)
