# Debug 默认使用固定六字节版本；其他配置或显式开启开关时，采用电脑本地构建时间。
if(BUILD_CONFIG STREQUAL "Debug" AND NOT DEBUG_TIMESTAMP)
    set(_version "000000000000")
else()
    # 不指定 UTC，按构建电脑的本地时间生成 BCD 形式的年月日时分秒。
    string(TIMESTAMP _version "%y%m%d%H%M%S")
endif()
set(_content "#ifndef CH32CLOCK_PRESETBUILDVERSION_H\n#define CH32CLOCK_PRESETBUILDVERSION_H\n\n#define PRESET_CONFIG_BUILD_VERSION 0x${_version}ULL\n\n#endif\n")

# 版本不变时保留文件时间，避免固定 Debug 版本或同秒构建造成重复编译。
if(EXISTS "${OUTPUT_FILE}")
    file(READ "${OUTPUT_FILE}" _previous)
    if(_previous STREQUAL _content)
        return()
    endif()
endif()
get_filename_component(_directory "${OUTPUT_FILE}" DIRECTORY)
file(MAKE_DIRECTORY "${_directory}")
file(WRITE "${OUTPUT_FILE}" "${_content}")
