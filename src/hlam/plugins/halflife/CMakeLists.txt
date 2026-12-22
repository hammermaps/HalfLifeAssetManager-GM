target_sources(HLAM
	PRIVATE
		HalfLifeAssetManagerPlugin.cpp
		HalfLifeAssetManagerPlugin.hpp)

add_subdirectory(studiomodel)
add_subdirectory(wad)
add_subdirectory(pak)
add_subdirectory(spr)
add_subdirectory(bsp)
