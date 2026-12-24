#pragma once

#include <string>
#include <vector>

#include "graphics/Palette.hpp"

class AssetManager;
class IFileSystem;

namespace bsp
{
struct BspFile;

/**
*\t@brief Palette used for the map's world textures.
*\tGoldSrc BSP textures are palette-less 8-bit mip data; the engine renders them with the
*\thost palette. Asset Manager resolves it from the user's own game data (never from bundled
*\tgame assets): the WAD3 archives the map references, then any WAD3 in the configured game
*\tdirectories, then `gfx/palette.lst`, then a grey ramp.
*/
struct WorldPalette
{
	graphics::RGBPalette Palette;
	/** @brief Where the palette came from, shown in the viewer. */
	std::string Source;
	std::vector<std::string> Warnings;
};

/**
*\t@brief Resolves the palette for the given map.
*\t@param fileSystem Filesystem of the asset, so WADs inside mounted PAK/PXPK archives resolve too.
*\t@param bspFileName Path of the map, used to look next to it as a last resort.
*/
WorldPalette ResolveWorldPalette(AssetManager* application, IFileSystem* fileSystem, const BspFile& file,
	const std::string& bspFileName);

/**
*	@brief Fills the textures the map only refers to with the pixels of the WADs: next to the map, in the
*	directory above, named by worldspawn and in the configured game directories.
*	@return Warnings about textures that were not found.
*/
std::vector<std::string> ResolveExternalTextures(AssetManager* application, IFileSystem* fileSystem, BspFile& file,
	const std::string& bspFileName);
}
