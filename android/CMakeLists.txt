# 3D fork, Android: builds libSDL2.so and libmain.so (the game).
#   DEPS  folder with the source code of the libraries (see LEEME.md)
#   PC    a desktop build of this branch; its generated files are used
cmake_minimum_required(VERSION 3.18)
project(armagetron3d C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)

function(opt name value)
    set(${name} ${value} CACHE STRING "" FORCE)
endfunction()

# --- libraries
opt(SDL_SHARED ON)
opt(SDL_STATIC OFF)
opt(SDL_TEST OFF)
add_subdirectory(${DEPS}/SDL2 sdl2 EXCLUDE_FROM_ALL)
# static builds of SDL2_image and SDL2_mixer ask for the static SDL2; Java needs the shared one
add_library(SDL2_shared_alias INTERFACE)
target_link_libraries(SDL2_shared_alias INTERFACE SDL2::SDL2)
add_library(SDL2::SDL2-static ALIAS SDL2_shared_alias)

opt(SDL2IMAGE_SAMPLES OFF)
opt(SDL2IMAGE_INSTALL OFF)
opt(SDL2IMAGE_VENDORED OFF)
opt(SDL2IMAGE_BACKEND_STB ON)
foreach(f AVIF JXL TIF WEBP)
    opt(SDL2IMAGE_${f} OFF)
endforeach()
add_subdirectory(${DEPS}/SDL2_image sdl2_image EXCLUDE_FROM_ALL)

opt(SDL2MIXER_SAMPLES OFF)
opt(SDL2MIXER_INSTALL OFF)
opt(SDL2MIXER_VENDORED OFF)
foreach(f FLAC MOD MIDI OPUS MP3 WAVPACK GME)
    opt(SDL2MIXER_${f} OFF)
endforeach()
opt(SDL2MIXER_VORBIS STB)
add_subdirectory(${DEPS}/SDL2_mixer sdl2_mixer EXCLUDE_FROM_ALL)

opt(STATICLIB ON)
opt(NOX11 ON)
opt(NOEGL ON)
opt(NO_INIT_CONSTRUCTOR ON)
opt(USE_ANDROID_LOG ON)
opt(GBM OFF)
add_subdirectory(${DEPS}/gl4es gl4es EXCLUDE_FROM_ALL)

foreach(f ZLIB BZIP2 PNG HARFBUZZ BROTLI)
    opt(FT_DISABLE_${f} ON)
endforeach()
add_subdirectory(${DEPS}/freetype freetype EXCLUDE_FROM_ALL)

foreach(f ICONV LZMA ZLIB PYTHON TESTS PROGRAMS)
    opt(LIBXML2_WITH_${f} OFF)
endforeach()
add_subdirectory(${DEPS}/libxml2 libxml2 EXCLUDE_FROM_ALL)

foreach(f BUILD_TESTS BUILD_PROTOC_BINARIES WITH_ZLIB INSTALL)
    opt(protobuf_${f} OFF)
endforeach()
add_subdirectory(${DEPS}/protobuf protobuf EXCLUDE_FROM_ALL)

file(GLOB glu_src ${DEPS}/GLU/src/libutil/*.c ${DEPS}/GLU/src/libtess/*.c)
list(FILTER glu_src EXCLUDE REGEX "/(priorityq-heap)\\.c$")
add_library(glu STATIC ${glu_src})
target_compile_options(glu PRIVATE -fsigned-char -DLIBRARYBUILD -w)
target_include_directories(glu PUBLIC ${DEPS}/gl4es/include ${DEPS}/GLU/include PRIVATE ${DEPS}/GLU/src/include)

file(GENERATE OUTPUT ${GEN}/ftgl/config.h CONTENT "#define HAVE_STRNDUP 1\n")
file(GLOB ftgl_src ${DEPS}/ftgl/src/*.cpp ${DEPS}/ftgl/src/FTFont/*.cpp ${DEPS}/ftgl/src/FTGlyph/*.cpp ${DEPS}/ftgl/src/FTLayout/*.cpp)
add_library(ftgl STATIC ${ftgl_src})
target_compile_options(ftgl PRIVATE -w -include ${CMAKE_CURRENT_SOURCE_DIR}/ftgl_fix.h)
# FTGL uses __FUNC__, which clang does not have
target_compile_definitions(ftgl PRIVATE PACKAGE_VERSION="2.4.0" __FUNC__=__func__)
target_include_directories(ftgl PUBLIC ${DEPS}/ftgl/src PRIVATE ${GEN}/ftgl)
target_link_libraries(ftgl PUBLIC freetype glu)

# --- the game
# configuration of the desktop build, without what Android lacks
file(READ ${PC}/aa_config.h config)
foreach(f BR_PTHREAD ENABLE_BINRELOC HAVE_BOOST_SYSTEM HAVE_BOOST_THREAD HAVE_CLEARENV HAVE_EXP10 HAVE_EXP10F
          HAVE_GL_GLEW_H HAVE_LIBGLEW HAVE_LIBRT HAVE_LIBX11 KRAWALL_SERVER LINUX TOP_SOURCE_DIR)
    string(REGEX REPLACE "#define ${f}[^\n]*" "/* no ${f} */" config "${config}")
endforeach()
# GENERATE keeps the file if nothing changed; WRITE would rebuild the whole game every time
file(GENERATE OUTPUT ${GEN}/game/aa_config.h CONTENT "${config}\n#define HAVE_PTHREAD 1\n#define TOP_SOURCE_DIR \"\"\n")
file(MAKE_DIRECTORY ${GEN}/boost)
file(CREATE_LINK /usr/include/boost ${GEN}/boost/boost SYMBOLIC)

# the same source files as the desktop build: its object files name them
file(GLOB_RECURSE objects RELATIVE ${PC}/src ${PC}/src/*.o)
set(game_src)
foreach(o ${objects})
    if(o MATCHES "(unit_tests|chat_prefix_test|libscrap_a)-")
        continue()
    endif()
    string(REGEX REPLACE "[a-z0-9_]+-([^/]*)\\.o$" "\\1" base ${o})
    foreach(candidate ${SRC}/${base}.cpp ${SRC}/${base}.c ${PC}/src/${base}.cc ${PC}/src/${base}.cpp)
        if(EXISTS ${candidate})
            list(APPEND game_src ${candidate})
        endif()
    endforeach()
endforeach()
list(REMOVE_DUPLICATES game_src)
list(LENGTH game_src game_count)
message(STATUS "game source files: ${game_count}")
file(GLOB particle_src ${SRC}/thirdparty/particles/ParticleDLL/*.cpp)
add_library(main SHARED ${game_src})
target_compile_definitions(main PRIVATE HAVE_CONFIG_H main=SDL_main)
target_compile_options(main PRIVATE -O2 -w -fsigned-char)
target_include_directories(main PRIVATE ${GEN}/game ${GEN}/boost ${SRC} ${PC}/src ${PC}/src/protobuf
    ${SRC}/protobuf ${SRC}/thirdparty/binreloc ${SRC}/thirdparty/mathexpr ${SRC}/thirdparty/utf8
    ${SRC}/thirdparty/particles ${SRC}/thirdparty/scrap ${SRC}/thirdparty/shttpd
    ${SRC}/tools ${SRC}/tools/values ${SRC}/resource ${SRC}/network ${SRC}/render ${SRC}/ui
    ${SRC}/engine ${SRC}/engine/sound ${SRC}/engine/sound/sdl_mixer ${SRC}/tron ${SRC}/tron/cockpit ${SRC}/tron/zone)
target_link_libraries(main PRIVATE SDL2::SDL2 SDL2_image SDL2_mixer ftgl glu GL LibXml2 libprotobuf log android GLESv2)
target_link_options(main PRIVATE -Wl,--exclude-libs,ALL -Wl,-z,max-page-size=16384)
target_link_options(SDL2 PRIVATE -Wl,-z,max-page-size=16384)
