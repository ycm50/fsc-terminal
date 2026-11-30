cmake_minimum_required(VERSION 3.20)
project(fsc VERSION 0.1.0 LANGUAGES CXX)

# Release architectures, single source of truth for CI (the workflow reads
# this line, so adding a target is a one-line change here).
set(FSC_ARCHES x86_64 aarch64)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# ---------------------------------------------------------------------------
# Dependencies
#   libssh2  SSH transport (needs >= 1.10 for ed25519 host keys)
#   OpenSSL  libssh2's crypto backend + AES-GCM for the local vault
#   Win32    GUI (no third party widget toolkit)
# ---------------------------------------------------------------------------
# MSYS2 hands the toolchain root to us through the environment; use it when the
# cache variable was not set explicitly (CI relies on this).
if(NOT MINGW_PREFIX AND DEFINED ENV{MINGW_PREFIX})
  set(MINGW_PREFIX $ENV{MINGW_PREFIX})
endif()

find_package(OpenSSL REQUIRED)

find_path(LIBSSH2_INCLUDE_DIR NAMES libssh2.h HINTS ${MINGW_PREFIX}/include)
# Prefer the static archives so the released binary is self contained.
find_library(LIBSSH2_LIBRARY NAMES libssh2.a ssh2 HINTS ${MINGW_PREFIX}/lib)
if(EXISTS "${MINGW_PREFIX}/lib/libssh2.a")
  set(LIBSSH2_LIBRARY "${MINGW_PREFIX}/lib/libssh2.a")
endif()
if(NOT LIBSSH2_INCLUDE_DIR OR NOT LIBSSH2_LIBRARY)
  message(FATAL_ERROR "libssh2 not found: pacman -S mingw-w64-ucrt-x86_64-libssh2")
endif()

set(FSC_CORE
  src/crypto/des.cpp
  src/crypto/md5.cpp
  src/crypto/base64.cpp
  src/crypto/jrandom.cpp
  src/crypto/fs_crypto.cpp
  src/core/json.cpp
  src/core/models.cpp
  src/core/paths.cpp
  src/core/secret.cpp
  src/core/config.cpp
  src/core/socket.cpp
  src/core/transport.cpp
  src/core/ssh_command.cpp
  src/core/ssh.cpp
  src/core/sftp.cpp
  src/core/monitor.cpp
  src/core/log.cpp
  src/terminal/vt.cpp
  src/terminal/screen.cpp
  src/i18n/i18n.cpp
)

set(FSC_UI
  src/ui/win32_util.cpp
  src/ui/buffer.cpp
  src/ui/theme.cpp
  src/ui/app.cpp
  src/ui/term_view.cpp
  src/ui/tree_view.cpp
  src/ui/file_panel.cpp
  src/ui/monitor_view.cpp
  src/ui/dialogs.cpp
  src/ui/main_window.cpp
)
# Icon + version resource for the main program.
#
# Resolve the resource compiler explicitly: the clang/aarch64 MSYS2 prefix ships
# llvm-windres, while the gcc prefixes ship windres. If neither exists we build
# without the icon rather than failing the whole configure.
if(WIN32)
  if(NOT CMAKE_RC_COMPILER)
    find_program(FSC_WINDRES NAMES windres llvm-windres HINTS ${MINGW_PREFIX}/bin)
    if(FSC_WINDRES)
      set(CMAKE_RC_COMPILER ${FSC_WINDRES})
    endif()
  endif()
  if(NOT CMAKE_RC_COMPILER)
    message(WARNING "no windres found; building without the icon resource")
    set(FSC_RC "")
  else()
    message(STATUS "resource compiler: ${CMAKE_RC_COMPILER}")
    set(FSC_RC ${CMAKE_BINARY_DIR}/fsc.res)
    add_custom_command(
      OUTPUT ${FSC_RC}
      COMMAND ${CMAKE_RC_COMPILER} -I ${CMAKE_SOURCE_DIR}/assets -O coff -o ${FSC_RC}
              ${CMAKE_SOURCE_DIR}/assets/fsc.rc
      DEPENDS ${CMAKE_SOURCE_DIR}/assets/fsc.rc ${CMAKE_SOURCE_DIR}/assets/fsc.ico
      COMMENT "Embedding icon resource"
      VERBATIM)
    # A precompiled .res is only linked when it is declared an external object;
    # otherwise CMake treats it as a build dependency and drops it from the link
    # line, which silently produces an EXE with an empty (0x320 byte) .rsrc
    # section and no icon.
    set_source_files_properties(${FSC_RC} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  endif()
endif()

# Static OpenSSL: link the archives directly instead of the import libraries.
find_library(SSL_STATIC NAMES libssl.a HINTS ${MINGW_PREFIX}/lib)
find_library(CRYPTO_STATIC NAMES libcrypto.a HINTS ${MINGW_PREFIX}/lib)

add_executable(fsc WIN32 src/main.cpp ${FSC_CORE} ${FSC_UI} ${FSC_RC})

target_include_directories(fsc PRIVATE src ${LIBSSH2_INCLUDE_DIR})
target_link_libraries(fsc PRIVATE
  ${LIBSSH2_LIBRARY}
  ${SSL_STATIC}
  ${CRYPTO_STATIC}
  ws2_32 user32 gdi32 comctl32 comdlg32 shell32 ole32 uuid shlwapi msimg32 crypt32
  dbghelp
)
# libssh2.a (built against OpenSSL 3) may pull zlib and bcrypt symbols.
find_library(ZLIB_STATIC NAMES libz.a HINTS ${MINGW_PREFIX}/lib)
if(ZLIB_STATIC)
  target_link_libraries(fsc PRIVATE ${ZLIB_STATIC})
endif()
# bcrypt is a Windows system import library and always present in MinGW;
# libcrypto.a (OpenSSL 3+) resolves BCryptGenRandom from it, so link it
# unconditionally rather than behind a find_library() that may silently fail.
target_link_libraries(fsc PRIVATE bcrypt)
target_compile_definitions(fsc PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  FSC_VERSION="${PROJECT_VERSION}"
)

if(MSVC)
  target_compile_options(fsc PRIVATE /W3 /utf-8 /EHsc)
else()
  target_compile_options(fsc PRIVATE -Wall -Wextra -Wno-unused-parameter
                                        -finput-charset=UTF-8 -fexec-charset=UTF-8)
  target_link_options(fsc PRIVATE -municode -static -static-libgcc -static-libstdc++)
endif()

# ---------------------------------------------------------------------------
# Tests: console binaries per subsystem, run them with ctest.
# ---------------------------------------------------------------------------
enable_testing()

function(fsc_test name)
  add_executable(${name} tests/${name}.cpp ${ARGN})
  target_include_directories(${name} PRIVATE src ${LIBSSH2_INCLUDE_DIR})
  # i18n.cpp needs the version string for the about text.
  target_compile_definitions(${name} PRIVATE FSC_VERSION="${PROJECT_VERSION}")
  # libcrypto.a on Windows pulls BCryptGenRandom from bcrypt (OpenSSL 3+),
  # so every test that links it needs the import library as well.
  target_link_libraries(${name} PRIVATE ${LIBSSH2_LIBRARY} ${SSL_STATIC} ${CRYPTO_STATIC}
                                          ${ZLIB_STATIC} ws2_32 crypt32 bcrypt)
  if(NOT MSVC)
    target_compile_options(${name} PRIVATE -finput-charset=UTF-8 -fexec-charset=UTF-8)
    target_link_options(${name} PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  add_test(NAME ${name} COMMAND ${name})
endfunction()

fsc_test(test_crypto src/crypto/des.cpp src/crypto/md5.cpp src/crypto/base64.cpp
                     src/crypto/jrandom.cpp src/crypto/fs_crypto.cpp)
fsc_test(test_json src/core/json.cpp)
fsc_test(test_path)
fsc_test(test_ssh_command src/core/ssh_command.cpp src/core/models.cpp src/core/json.cpp)
fsc_test(test_vt src/terminal/vt.cpp src/terminal/screen.cpp)
fsc_test(test_config src/core/json.cpp src/core/models.cpp src/core/paths.cpp src/core/secret.cpp
                     src/core/config.cpp src/crypto/des.cpp src/crypto/md5.cpp
                     src/crypto/base64.cpp src/crypto/jrandom.cpp src/crypto/fs_crypto.cpp)
fsc_test(test_monitor src/core/monitor.cpp src/core/models.cpp src/core/json.cpp)
fsc_test(test_import src/core/json.cpp src/core/models.cpp src/core/paths.cpp src/core/secret.cpp
                     src/core/config.cpp src/crypto/des.cpp src/crypto/md5.cpp
                     src/crypto/base64.cpp src/crypto/jrandom.cpp src/crypto/fs_crypto.cpp)

fsc_test(test_ssh src/core/socket.cpp src/core/transport.cpp src/core/ssh.cpp src/core/sftp.cpp
                  src/core/json.cpp src/core/models.cpp src/core/paths.cpp src/core/config.cpp
                  src/core/secret.cpp src/i18n/i18n.cpp src/crypto/base64.cpp
                  src/crypto/des.cpp src/crypto/md5.cpp src/crypto/jrandom.cpp
                  src/crypto/fs_crypto.cpp)
set_tests_properties(test_ssh PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)

fsc_test(test_stress src/terminal/vt.cpp src/terminal/screen.cpp)
target_link_libraries(test_stress PRIVATE psapi)

# ---------------------------------------------------------------------------
# Installer: one self-contained EXE with the program embedded as RCDATA.
# It writes no registry values and never touches PATH — see src/installer.
# ---------------------------------------------------------------------------
set(FSC_INSTALLER_RC ${CMAKE_BINARY_DIR}/installer_generated.rc)
add_custom_command(
  OUTPUT ${FSC_INSTALLER_RC}
  COMMAND ${CMAKE_COMMAND}
          -DFSC_ICON=${CMAKE_SOURCE_DIR}/assets/fsc.ico
          -DFSC_PAYLOAD=$<TARGET_FILE:fsc>
          -DINPUT=${CMAKE_SOURCE_DIR}/build-tools/installer.rc.in
          -DOUTPUT=${FSC_INSTALLER_RC}
          -P ${CMAKE_SOURCE_DIR}/build-tools/make_rc.cmake
  DEPENDS fsc ${CMAKE_SOURCE_DIR}/build-tools/installer.rc.in
          ${CMAKE_SOURCE_DIR}/build-tools/make_rc.cmake
          ${CMAKE_SOURCE_DIR}/assets/fsc.ico
  COMMENT "Generating installer resource (embeds the program)"
  VERBATIM)

add_executable(fsc-setup WIN32 src/ui/win32_util.cpp src/ui/theme.cpp
               src/i18n/i18n.cpp src/core/json.cpp src/core/models.cpp src/core/paths.cpp
               src/core/config.cpp
               src/core/secret.cpp src/core/log.cpp src/crypto/des.cpp src/crypto/md5.cpp
               src/crypto/base64.cpp src/crypto/jrandom.cpp src/crypto/fs_crypto.cpp
               src/installer/installer.cpp
               ${FSC_INSTALLER_RC})
target_include_directories(fsc-setup PRIVATE src ${LIBSSH2_INCLUDE_DIR})
# Same system libraries as the main target, bcrypt included: libcrypto.a on
# Windows resolves BCryptGenRandom from it (OpenSSL 3+).
target_link_libraries(fsc-setup PRIVATE ${SSL_STATIC} ${CRYPTO_STATIC} ${ZLIB_STATIC}
                                         ws2_32 user32 gdi32 comctl32 comdlg32 shell32 ole32 uuid
                                         shlwapi msimg32 crypt32 dbghelp bcrypt)
target_compile_definitions(fsc-setup PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  FSC_VERSION="${PROJECT_VERSION}")
if(NOT MSVC)
  target_compile_options(fsc-setup PRIVATE -Wall -Wextra -Wno-unused-parameter
                                           -finput-charset=UTF-8 -fexec-charset=UTF-8)
  target_link_options(fsc-setup PRIVATE -municode -static -static-libgcc -static-libstdc++)
endif()
