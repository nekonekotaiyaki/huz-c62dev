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

# tools/test.sh が、このターゲットだけをビルドする。テストを足したら、ここに加える
add_custom_target(c62dev_tests DEPENDS test_hufile test_hulib)
