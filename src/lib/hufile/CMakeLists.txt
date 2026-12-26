# src/lib/hufile

add_library(c62dev_hufile STATIC
	hufile.h
	hufile.cpp
	hucalc.h
	hucalc.cpp
	hulib.h
	hulib.cpp
)

target_include_directories(c62dev_hufile PUBLIC
	${CMAKE_SOURCE_DIR}/src
)

target_compile_definitions(c62dev_hufile PRIVATE
	$<$<CONFIG:Debug>:C62DEV_DEBUG>
)
