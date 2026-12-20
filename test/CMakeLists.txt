# test

add_executable(test_hufile
	hufile/test_hufile.cpp
)

target_link_libraries(test_hufile PRIVATE
	c62dev_hufile
)

add_test(NAME test_hufile COMMAND test_hufile)

add_executable(test_hulib
	hufile/test_hulib.cpp
)

target_link_libraries(test_hulib PRIVATE
	c62dev_hufile
)

add_test(NAME test_hulib COMMAND test_hulib)

add_executable(test_linker
	lk/test_linker.cpp
)

target_link_libraries(test_linker PRIVATE
	c62dev_lk
)

add_test(NAME test_linker COMMAND test_linker)

add_executable(test_outfmt
	lk/test_outfmt.cpp
)

target_link_libraries(test_outfmt PRIVATE
	c62dev_lk
)

add_test(NAME test_outfmt COMMAND test_outfmt)

add_executable(test_mapfile
	lk/test_mapfile.cpp
)

target_link_libraries(test_mapfile PRIVATE
	c62dev_lk
)

add_test(NAME test_mapfile COMMAND test_mapfile)

add_executable(test_cmdline
	lk/test_cmdline.cpp
)

target_link_libraries(test_cmdline PRIVATE
	c62dev_lkcli
)

add_test(NAME test_cmdline COMMAND test_cmdline)

add_executable(test_lkrun
	lk/test_lkrun.cpp
)

target_link_libraries(test_lkrun PRIVATE
	c62dev_lkcli
)

add_test(NAME test_lkrun COMMAND test_lkrun)

# tools/test.sh が、このターゲットだけをビルドする。テストを足したら、ここに加える
add_custom_target(c62dev_tests DEPENDS test_hufile test_hulib test_linker test_outfmt test_mapfile test_cmdline test_lkrun)
