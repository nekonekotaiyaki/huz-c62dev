# c62dev

cmake_minimum_required(VERSION 3.16)
project(c62dev)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MINGW)
	# 静的リンクにするオプション例
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -static-libgcc -static-libstdc++")
	set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")
endif()

# 最適化レベルの設定 
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O0")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O3")

# 出力先 
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

# デバッグ定義 
add_compile_definitions($<$<CONFIG:Debug>:C62DEV_DEBUG>)

# srcディレクトリに移動 
add_subdirectory(src)

# テスト（cmake -DC62DEV_BUILD_TESTS=ON）
option(C62DEV_BUILD_TESTS "Build unit tests" OFF)
if(C62DEV_BUILD_TESTS)
	enable_testing()
	add_subdirectory(test)
endif()

