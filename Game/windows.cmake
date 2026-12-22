# Builds the Windows program on Linux. MSVC_ROOT is a folder with Microsoft's SDK and C++ libraries, made by
# xwin splat --use-winsysroot-style --preserve-ms-arch-notation
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(CMAKE_C_COMPILER clang-20)
set(CMAKE_CXX_COMPILER clang++-20)
set(CMAKE_C_COMPILER_TARGET x86_64-pc-windows-msvc)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-windows-msvc)
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES MSVC_ROOT)
set(CMAKE_C_FLAGS_INIT "-Xmicrosoft-windows-sys-root ${MSVC_ROOT}")
set(CMAKE_CXX_FLAGS_INIT "-Xmicrosoft-windows-sys-root ${MSVC_ROOT}")
set(CMAKE_RC_COMPILER llvm-rc-20)
set(CMAKE_AR llvm-ar-20)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)  # xwin leaves the debug libraries out
