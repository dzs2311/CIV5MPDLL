# greatrivershot: offline prototype of a procedural Great River water ribbon drawn with the
# stock river WaterShader (c5r::water::RiverRenderer). Reads the installed game's shaders
# and river art; writes a raw RGBA image that a caller converts to PNG.
c5r_add_tool(greatrivershot
    greatrivershot.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../tests/water/water_util.cpp)
target_include_directories(greatrivershot PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../tests/water)
