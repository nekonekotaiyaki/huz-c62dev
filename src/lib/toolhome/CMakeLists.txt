# src/lib/toolhome

add_library(c62dev_toolhome STATIC
	toolhome.h
	toolhome.cpp
)

target_include_directories(c62dev_toolhome PUBLIC
	${CMAKE_SOURCE_DIR}/src
)
