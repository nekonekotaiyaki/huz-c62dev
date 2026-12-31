# src/db

add_library(c62dev_db STATIC
	link.h
	huzlink.h
	huzlink.cpp
	hostfile.h
	hostfile.cpp
	sjis.h
	sjis.cpp
	console.h
	console.cpp
	symbol.h
	symbol.cpp
	disasm.h
	disasm.cpp
	target.h
	target.cpp
	command.h
	command.cpp
)

target_include_directories(c62dev_db PUBLIC
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/db
)

target_link_libraries(c62dev_db PUBLIC
	c62dev_hufile
)

if(WIN32)
	target_link_libraries(c62dev_db PUBLIC
		ws2_32
	)
else()
	find_package(Iconv REQUIRED)
	target_link_libraries(c62dev_db PUBLIC
		Iconv::Iconv
	)
endif()

# huzdb
add_executable(huzdb
	main.cpp
	version.h
)

target_link_libraries(huzdb PRIVATE
	c62dev_db
)
