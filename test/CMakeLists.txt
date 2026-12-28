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

add_executable(test_db
	db/test_db.cpp
)

target_link_libraries(test_db PRIVATE
	c62dev_db
)

add_test(NAME test_db COMMAND test_db)

# huz との通信路
find_package(Threads REQUIRED)
add_executable(test_huzlink
	db/test_huzlink.cpp
)

target_link_libraries(test_huzlink PRIVATE
	c62dev_db
	Threads::Threads
)

add_test(NAME test_huzlink COMMAND test_huzlink)

# アセンブラ
add_executable(test_as
	as/test_as.cpp
)

target_link_libraries(test_as PRIVATE
	c62dev_as
)

add_test(NAME test_as COMMAND test_as)

# アセンブラとリンカーをつないだテスト
add_executable(test_aslk
	as/test_aslk.cpp
)

target_link_libraries(test_aslk PRIVATE
	c62dev_as
	c62dev_lk
)

add_test(NAME test_aslk COMMAND test_aslk)

# ライブラリアン
add_executable(test_lbrun
	lb/test_lbrun.cpp
)

target_link_libraries(test_lbrun PRIVATE
	c62dev_lb
)

add_test(NAME test_lbrun COMMAND test_lbrun)

# C のプリプロセッサ
add_executable(test_cp
	cp/test_cp.cpp
)

target_link_libraries(test_cp PRIVATE
	c62dev_cp
)

add_test(NAME test_cp COMMAND test_cp)

# C コンパイラ
add_executable(test_c
	c/test_c.cpp
)

target_link_libraries(test_c PRIVATE
	c62dev_c
)

add_test(NAME test_c COMMAND test_c)

# C コンパイラで作ったものを、実行する
add_executable(test_gen
	c/test_gen.cpp
)

target_link_libraries(test_gen PRIVATE
	c62dev_c
	c62dev_cp
	c62dev_as
	c62dev_lk
)

target_compile_definitions(test_gen PRIVATE
	C62DEV_INCLUDE_DIR="${CMAKE_SOURCE_DIR}/include"
)

add_test(NAME test_gen COMMAND test_gen)

# コンパイラドライバ
add_executable(test_ccrun
	cc/test_ccrun.cpp
)

target_link_libraries(test_ccrun PRIVATE
	c62dev_cc
)

add_test(NAME test_ccrun COMMAND test_ccrun)

# tools/test.sh が、このターゲットだけをビルドする。テストを足したら、ここに加える
add_custom_target(c62dev_tests DEPENDS test_hufile test_hulib test_linker test_outfmt test_mapfile test_cmdline test_lkrun test_db test_huzlink test_as test_aslk test_lbrun test_cp test_c test_gen test_ccrun)
