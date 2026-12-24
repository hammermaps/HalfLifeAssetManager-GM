#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string_view>

#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include "application/AssetManager.hpp"
#include "filesystem/IFileSystem.hpp"
#include "formats/bsp/BspFile.hpp"
#include "formats/wad/WadArchive.hpp"
#include "formats/wad/WadIO.hpp"
#include "settings/GameConfigurationsSettings.hpp"
#include "utility/IOUtils.hpp"

#include "plugins/halflife/bsp/BspTextureResolver.hpp"

namespace bsp
{
namespace
{
constexpr std::size_t PaletteSizeInBytes = 256 * 3;

FilePtr OpenFile(const std::string& fileName)
{
	return FilePtr{std::fopen(fileName.c_str(), "rb")};
}

/**
*\t@brief Takes the palette of the first editable texture in a WAD3 archive.
*/
bool LoadPaletteFromWad(const std::filesystem::path& fileName, FILE* file, graphics::RGBPalette& palette)
{
	wad::WadArchive archive;

	try
	{
		archive = wad::LoadWadArchive(fileName, file);
	}
	catch (const std::exception&)
	{
		return false;
	}

	// The lump palettes differ per texture in some WAD builds (liquids and masked
	// textures carry their own table), so take the most common one instead of the
	// first: that is the host palette shared by the regular textures.
	std::map<std::array<std::uint8_t, PaletteSizeInBytes>, int> votes;

	for (const auto& lump : archive.Lumps)
	{
		if (!lump.IsEditableTexture())
		{
			continue;
		}

		const auto& candidate = lump.Texture->Palette;

		std::array<std::uint8_t, PaletteSizeInBytes> key;

		for (std::size_t i = 0; i < candidate.size(); ++i)
		{
			key[i * 3 + 0] = candidate[i].R;
			key[i * 3 + 1] = candidate[i].G;
			key[i * 3 + 2] = candidate[i].B;
		}

		++votes[key];
	}

	if (votes.empty())
	{
		return false;
	}

	const auto best = std::max_element(votes.begin(), votes.end(),
		[](const auto& lhs, const auto& rhs) { return lhs.second < rhs.second; });

	for (std::size_t i = 0; i < palette.size(); ++i)
	{
		palette[i] = {best->first[i * 3 + 0], best->first[i * 3 + 1], best->first[i * 3 + 2]};
	}

	return true;
}

/**
*\t@brief Reads a raw GoldSrc palette (`gfx/palette.lmp`, 256 RGB triples, no header).
*/
bool LoadPaletteFromGoldSrcPalette(FILE* file, graphics::RGBPalette& palette)
{
	std::array<std::uint8_t, PaletteSizeInBytes> data{};

	if (std::fread(data.data(), 1, data.size(), file) != data.size())
	{
		return false;
	}

	for (std::size_t i = 0; i < palette.size(); ++i)
	{
		palette[i] = {data[i * 3 + 0], data[i * 3 + 1], data[i * 3 + 2]};
	}

	return true;
}

bool LoadPaletteFromGoldSrcPalette(const std::filesystem::path& fileName, graphics::RGBPalette& palette)
{
	const auto file = OpenFile(fileName.string());

	if (!file)
	{
		return false;
	}

	return LoadPaletteFromGoldSrcPalette(file.get(), palette);
}

bool LoadPaletteFromWad(const std::filesystem::path& fileName, graphics::RGBPalette& palette)
{
	const auto file = OpenFile(fileName.string());

	if (!file)
	{
		return false;
	}

	return LoadPaletteFromWad(fileName, file.get(), palette);
}

/**
*\t@brief Reads the first palette of `gfx/palette.lst` (uint16 count, then name[16] + 768 bytes per entry).
*/
bool LoadPaletteFromPaletteList(FILE* file, graphics::RGBPalette& palette)
{
	std::uint16_t count = 0;

	if (std::fread(&count, sizeof(count), 1, file) != 1 || count == 0)
	{
		return false;
	}

	std::array<char, 16> name{};
	std::array<std::byte, PaletteSizeInBytes> data{};

	if (std::fread(name.data(), 1, name.size(), file) != name.size())
	{
		return false;
	}

	if (std::fread(data.data(), 1, data.size(), file) != data.size())
	{
		return false;
	}

	static_assert(sizeof(graphics::RGBPalette) == PaletteSizeInBytes);

	std::memcpy(palette.AsByteArray(), data.data(), data.size());

	return true;
}

void SetGreyPalette(graphics::RGBPalette& palette)
{
	for (std::size_t i = 0; i < palette.size(); ++i)
	{
		const auto value = static_cast<std::uint8_t>(i);

		palette[i] = graphics::RGB24{value, value, value};
	}
}

/**
*\t@brief Basename of a WAD path as stored in the worldspawn "wad" key
*\t("C:\Half-Life\valve\halflife.wad" or "valve/halflife.wad").
*/
std::string GetWadBaseName(const std::string& path)
{
	auto name = path;

	std::replace(name.begin(), name.end(), '\\', '/');

	const auto slash = name.find_last_of('/');

	if (slash != std::string::npos)
	{
		name = name.substr(slash + 1);
	}

	return name;
}
}

WorldPalette ResolveWorldPalette(AssetManager* application, IFileSystem* fileSystem, const BspFile& file,
	const std::string& bspFileName)
{
	WorldPalette result;

	if (const auto* worldspawn = file.FindFirstEntity("worldspawn"); worldspawn)
	{
		if (const auto* wad = worldspawn->FindValue("wad"); wad)
		{
			auto list = QString::fromStdString(*wad).split(QLatin1Char(';'), Qt::SkipEmptyParts);

			for (const auto& entry : list)
			{
				const auto baseName = GetWadBaseName(entry.trimmed().toStdString());

				if (baseName.empty())
				{
					continue;
				}

				// TryOpen also resolves files inside mounted PAK/PXPK archives.
				if (!fileSystem)
				{
					continue;
				}

				auto handle = fileSystem->TryOpen(baseName, true);

				if (handle && LoadPaletteFromWad(baseName, handle.get(), result.Palette))
				{
					result.Source = baseName;
					return result;
				}
			}

			result.Warnings.push_back(
				"The map references WAD files that are not available for the texture palette");
		}
	}

	// Configured game directories: any WAD3 there carries the host palette.
	if (application)
	{
		if (auto* configurations = application->GetGameConfigurations(); configurations)
		{
			for (const auto* configuration : configurations->GetConfigurations())
			{
				for (const auto& directory : {configuration->ModDirectory, configuration->BaseGameDirectory})
				{
					if (directory.isEmpty())
					{
						continue;
					}

					auto entries = QDir{directory}.entryList({QStringLiteral("*.wad")}, QDir::Filter::Files,
						QDir::SortFlag::Name);

					// halflife.wad carries the host palette; prefer it over decals/liquids/addon WADs.
					std::stable_partition(entries.begin(), entries.end(), [](const QString& name)
						{
							return name.compare(QStringLiteral("halflife.wad"), Qt::CaseInsensitive) == 0;
						});

					for (const auto& entry : entries)
					{
						const auto path = QDir{directory}.absoluteFilePath(entry);

						if (LoadPaletteFromWad(path.toStdString(), result.Palette))
						{
							result.Source = entry.toStdString();
							return result;
						}
					}
				}
			}
		}
	}

	// The map's own directory (compile output next to the WADs) and the directory above it,
	// which is where a mod keeps its WAD3 files relative to its maps folder.
	{
		// halflife.wad carries the host palette; prefer it over decals/liquids/addon WADs.
		const auto loadFromDirectory = [&result](const QString& directory) -> bool
		{
			if (directory.isEmpty())
			{
				return false;
			}

			auto entries = QDir{directory}.entryList({QStringLiteral("*.wad")}, QDir::Filter::Files,
				QDir::SortFlag::Name);

			std::stable_partition(entries.begin(), entries.end(), [](const QString& name)
				{
					return name.compare(QStringLiteral("halflife.wad"), Qt::CaseInsensitive) == 0;
				});

			for (const auto& entry : entries)
			{
				const auto path = QDir{directory}.absoluteFilePath(entry);

				if (LoadPaletteFromWad(path.toStdString(), result.Palette))
				{
					result.Source = path.toStdString();
					return true;
				}
			}

			return false;
		};

		const auto mapPath = QFileInfo{QString::fromStdString(bspFileName)};

		if (loadFromDirectory(mapPath.absolutePath()) || loadFromDirectory(mapPath.dir().absolutePath()))
		{
			return result;
		}

		if (loadFromDirectory(QDir{mapPath.absolutePath()}.absoluteFilePath(QStringLiteral(".."))))
		{
			return result;
		}
	}

	// Last WAD-independent option: the engine palette next to the game data.
	{
		const auto mapPath = QFileInfo{QString::fromStdString(bspFileName)};

		const auto mapDirectory = mapPath.absolutePath();

		QStringList candidates{mapDirectory + QStringLiteral("/gfx/palette.lmp")};

		const auto parentDirectory = QDir{mapDirectory}.absoluteFilePath(QStringLiteral(".."));

		candidates << parentDirectory + QStringLiteral("/gfx/palette.lmp")
			<< parentDirectory + QStringLiteral("/valve/gfx/palette.lmp");

		for (const auto& candidate : candidates)
		{
			if (LoadPaletteFromGoldSrcPalette(candidate.toStdString(), result.Palette))
			{
				result.Source = candidate.toStdString();
				return result;
			}
		}
	}

	if (fileSystem)
	{
		if (auto handle = fileSystem->TryOpen("gfx/palette.lmp", true); handle
			&& LoadPaletteFromGoldSrcPalette(handle.get(), result.Palette))
		{
			result.Source = "gfx/palette.lmp";
			return result;
		}
	}

	// palette.lst fallback.
	if (fileSystem)
	{
		if (auto handle = fileSystem->TryOpen("gfx/palette.lst", true); handle
			&& LoadPaletteFromPaletteList(handle.get(), result.Palette))
		{
			result.Source = "gfx/palette.lst";
			return result;
		}
	}

	SetGreyPalette(result.Palette);

	result.Source = "grey ramp";
	result.Warnings.push_back("No palette found in the game data; textures are shown in greyscale");

	return result;
}

std::vector<std::string> ResolveExternalTextures(AssetManager* application, IFileSystem* fileSystem, BspFile& file,
	const std::string& bspFileName)
{
	std::size_t missing = 0;

	for (const auto& texture : file.Textures)
	{
		missing += texture.External ? 1 : 0;
	}

	const auto total = missing;

	const auto loadArchive = [&](const std::filesystem::path& fileName, FILE* wadFile)
	{
		wad::WadArchive archive;

		try
		{
			archive = wad::LoadWadArchive(fileName, wadFile);
		}
		catch (const std::exception&)
		{
			return;
		}

		for (auto& texture : file.Textures)
		{
			if (!texture.External || !texture.Mip0.empty())
			{
				continue;
			}

			for (const auto& lump : archive.Lumps)
			{
				if (!lump.IsEditableTexture() || !wad::WadLumpNamesEqual(lump.Name, texture.Name))
				{
					continue;
				}

				const auto& source = *lump.Texture;
				const auto& pixels = source.Mipmaps[0];

				// Texture coordinates were compiled for the size stored in the map.
				if (source.Width != static_cast<int>(texture.Width) || source.Height != static_cast<int>(texture.Height)
					|| pixels.size() != source.GetMipPixelCount(0))
				{
					continue;
				}

				texture.Mip0.resize(pixels.size());
				std::memcpy(texture.Mip0.data(), pixels.data(), pixels.size());
				texture.Palette = source.Palette;
				texture.HasPalette = true;
				texture.ExternalSource = fileName.filename().string();
				--missing;
				break;
			}
		}
	};

	QStringList visited;

	const auto loadDirectory = [&](const QString& directory)
	{
		const auto canonical = QDir{directory}.canonicalPath();

		if (missing == 0 || directory.isEmpty() || canonical.isEmpty() || visited.contains(canonical))
		{
			return;
		}

		visited.push_back(canonical);

		for (const auto& entry : QDir{canonical}.entryList({QStringLiteral("*.wad")}, QDir::Filter::Files,
			QDir::SortFlag::Name))
		{
			if (missing == 0)
			{
				return;
			}

			const auto path = QDir{canonical}.absoluteFilePath(entry).toStdString();

			if (const auto handle = OpenFile(path); handle)
			{
				loadArchive(path, handle.get());
			}
		}
	};

	// The WADs named by the map come first, they decide between equal names.
	if (const auto* worldspawn = file.FindFirstEntity("worldspawn"); worldspawn && fileSystem)
	{
		if (const auto* wad = worldspawn->FindValue("wad"); wad)
		{
			for (const auto& entry : QString::fromStdString(*wad).split(QLatin1Char(';'), Qt::SkipEmptyParts))
			{
				const auto baseName = GetWadBaseName(entry.trimmed().toStdString());

				if (missing == 0 || baseName.empty())
				{
					continue;
				}

				if (auto handle = fileSystem->TryOpen(baseName, true); handle)
				{
					loadArchive(baseName, handle.get());
				}
			}
		}
	}

	const auto mapDirectory = QFileInfo{QString::fromStdString(bspFileName)}.absolutePath();

	loadDirectory(mapDirectory);
	loadDirectory(mapDirectory + QStringLiteral("/.."));

	if (application)
	{
		if (auto* configurations = application->GetGameConfigurations(); configurations)
		{
			for (const auto* configuration : configurations->GetConfigurations())
			{
				loadDirectory(configuration->ModDirectory);
				loadDirectory(configuration->BaseGameDirectory);
			}
		}
	}

	std::vector<std::string> warnings;

	if (missing > 0)
	{
		std::string names;

		for (const auto& texture : file.Textures)
		{
			if (texture.External && texture.Mip0.empty())
			{
				names += (names.empty() ? "" : ", ") + texture.Name;
			}
		}

		warnings.push_back(std::to_string(missing) + " of " + std::to_string(total)
			+ " WAD textures were not found and are drawn as a checkerboard: " + names);
	}

	return warnings;
}
}
