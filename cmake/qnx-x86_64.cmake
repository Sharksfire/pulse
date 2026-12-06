set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_CXX_COMPILER "$ENV{QNX_HOST}/usr/bin/q++.exe")
set(CMAKE_CXX_COMPILER_TARGET gcc_ntox86_64)
set(CMAKE_SYSROOT "$ENV{QNX_TARGET}")

# QNX static library tools
set(CMAKE_AR "$ENV{QNX_HOST}/usr/bin/ntox86_64-ar.exe" CACHE FILEPATH "QNX archiver" FORCE)
set(CMAKE_RANLIB "$ENV{QNX_HOST}/usr/bin/ntox86_64-ranlib.exe" CACHE FILEPATH "QNX ranlib" FORCE)
