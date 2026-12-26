# src/lib/sjis

add_library(c62dev_sjis STATIC
	sjisenc.h
	sjisenc.cpp
)

target_include_directories(c62dev_sjis PUBLIC
	${CMAKE_SOURCE_DIR}/src
)

if(NOT WIN32)
	find_package(Iconv REQUIRED)
	target_link_libraries(c62dev_sjis PUBLIC
		Iconv::Iconv
	)
endif()
