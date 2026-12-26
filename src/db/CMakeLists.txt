# src/db

add_library(c62dev_db STATIC
	link.h
	huzlink.h
	huzlink.cpp
	hostfile.h
	hostfile.cpp
	symbol.h
	symbol.cpp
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
endif()

# huzdb
add_executable(huzdb
	main.cpp
	version.h
)

target_link_libraries(huzdb PRIVATE
	c62dev_db
)
