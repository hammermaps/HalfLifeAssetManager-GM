// Standalone mounted-PAK filesystem regression test.
// Build (from utils/hlam, after configuring the HLAM build):
// g++ -std=c++20 -O0 -g -fPIC -DFMT_HEADER_ONLY -DMINIZ_STATIC_DEFINE -Isrc/hlam \
//   -I../../build/hlam -I../../build/hlam/vcpkg_installed/x64-linux/include \
//   -I../../build/hlam/vcpkg_installed/x64-linux/include/miniz \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5 \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtGui \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtCore \
//   tests/filesystem_mount_test.cpp \
//   src/hlam/filesystem/FileSystem.cpp src/hlam/formats/pak/PakMount.cpp \
//   src/hlam/formats/pak/PakArchive.cpp src/hlam/formats/pak/PakIO.cpp \
//   src/hlam/utility/IOUtils.cpp \
//   ../../build/hlam/vcpkg_installed/x64-linux/lib/libminiz.a \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Core.so.5 \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Gui.so.5 \
//   -Wl,-rpath,$HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu -o filesystem_mount_test \
//   && ./filesystem_mount_test

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "application/AssetIO.hpp"
#include "filesystem/FileSystem.hpp"
#include "formats/pak/PakArchive.hpp"
#include "formats/pak/PakIO.hpp"
#include "utility/IOUtils.hpp"

using namespace pak;

namespace
{
const std::filesystem::path TestDirectory = std::filesystem::temp_directory_path() / "hlam_filesystem_mount_test";

std::string Utf8String(const std::filesystem::path& path)
{
	const std::u8string value = path.u8string();
	return std::string{reinterpret_cast<const char*>(value.data()), value.size()};
}

std::vector<std::byte> Bytes(std::string_view text)
{
	std::vector<std::byte> result(text.size());
	std::memcpy(result.data(), text.data(), text.size());
	return result;
}

std::string ReadFile(const std::filesystem::path& path)
{
	std::ifstream input{path, std::ios::binary};
	return std::string{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

void WriteFile(const std::filesystem::path& path, std::string_view data)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream output{path, std::ios::binary | std::ios::trunc};
	output.write(data.data(), static_cast<std::streamsize>(data.size()));
}

std::string ReadOpened(const FilePtr& file)
{
	if (!file)
	{
		return {};
	}

	std::string result;
	std::byte buffer[4096];
	while (true)
	{
		const std::size_t count = std::fread(buffer, 1, sizeof(buffer), file.get());
		if (count == 0)
		{
			break;
		}
		result.append(reinterpret_cast<const char*>(buffer), count);
	}
	return result;
}

std::string OpenRelative(const FileSystem& fileSystem, std::string_view path)
{
	return ReadOpened(fileSystem.TryOpen(path, true));
}

std::string OpenAbsolute(const FileSystem& fileSystem, const std::string& path)
{
	return ReadOpened(fileSystem.TryOpenAbsolute(path, true));
}

PakArchive LoadedArchive(const std::filesystem::path& path)
{
	std::FILE* file = utf8_fopen(path.u8string().c_str(), "rb");
	assert(file);
	try
	{
		auto archive = LoadPakArchive(path, file);
		std::fclose(file);
		return archive;
	}
	catch (...)
	{
		std::fclose(file);
		throw;
	}
}

void MakeArchive(const std::filesystem::path& path, PakFormat format,
	std::initializer_list<std::pair<std::string, std::string>> entries, bool compress = true)
{
	std::filesystem::create_directories(path.parent_path());

	PakArchive archive;
	archive.Format = format;

	for (const auto& [entryPath, text] : entries)
	{
		PakEntry entry;
		entry.Path = entryPath;
		entry.Data = Bytes(text);
		entry.Type = ClassifyPakAsset(entry.Path);
		archive.Entries.push_back(std::move(entry));
	}

	PakSaveOptions options;
	options.CompressEntries = compress;
	SavePakArchive(path, archive, options);
}

void TestAutoMountAndPriority()
{
	const auto gameDir = TestDirectory / "game";
	std::filesystem::create_directories(gameDir / "models");
	WriteFile(gameDir / "shared.txt", "loose");

	MakeArchive(gameDir / "a.pak", PakFormat::QuakePak,
		{{"archive_only.txt", "a_pak"}, {"shared.txt", "a_pak"}}, false);
	MakeArchive(gameDir / "z.pak", PakFormat::QuakePak,
		{{"archive_only.txt", "z_pak"}, {"shared.txt", "z_pak"}}, false);
	MakeArchive(gameDir / "a.pxpak", PakFormat::PrimeXtPak,
		{{"archive_only.txt", "a_pxpak"}, {"shared.txt", "a_pxpak"}}, true);
	MakeArchive(gameDir / "z.pxpak", PakFormat::PrimeXtPak,
		{{"archive_only.txt", "z_pxpak"}, {"shared.txt", "z_pxpak"},
		 {"models/externalT.mdl", "external-model"}, {"sound/from_pxpak.wav", "RIFF-wav"}}, true);
	WriteFile(gameDir / "broken.pak", "not an archive");

	FileSystem fileSystem;
	fileSystem.AddSearchPath(Utf8String(gameDir));

	const auto mounted = fileSystem.GetArchiveSearchPaths();
	assert(mounted.size() == 4);
	assert(mounted[0].find("z.pxpak") != std::string::npos);
	assert(mounted[1].find("a.pxpak") != std::string::npos);
	assert(mounted[2].find("z.pak") != std::string::npos);
	assert(mounted[3].find("a.pak") != std::string::npos);
	assert(!fileSystem.GetMountWarnings().empty());

	// Loose files beat every archive.
	assert(OpenRelative(fileSystem, "shared.txt") == "loose");
	// Among archives: pxpak beats pak, and higher file names win.
	assert(OpenRelative(fileSystem, "archive_only.txt") == "z_pxpak");
	// Case-insensitive internal path lookup inside archives.
	assert(OpenRelative(fileSystem, "ARCHIVE_ONLY.TXT") == "z_pxpak");

	// External resource resolution from an absolute disk-model path maps into
	// the mounted archives rooted at the game directory.
	const std::string gameDirString = Utf8String(gameDir);
	assert(OpenAbsolute(fileSystem, gameDirString + "/models/externalT.mdl") == "external-model");
	assert(fileSystem.FileExists("models/externalT.mdl"));
	assert(!fileSystem.FileExists("models/does_not_exist.mdl"));

	// Sound playback fallback: materialize only one entry as an absolute file.
	const std::string materialized = fileSystem.GetAbsolutePath("sound/from_pxpak.wav");
	assert(!materialized.empty());
	assert(ReadFile(std::filesystem::u8path(materialized)) == "RIFF-wav");

	// Removing a search directory also removes its auto-mounted archives.
	fileSystem.RemoveSearchPath(gameDirString);
	assert(fileSystem.GetArchiveSearchPaths().empty());
	assert(OpenRelative(fileSystem, "archive_only.txt").empty());
}

void TestExplicitMountOrder()
{
	const auto externalDir = TestDirectory / "external";
	MakeArchive(externalDir / "one.pxpak", PakFormat::PrimeXtPak,
		{{"override.txt", "one"}, {"models/ext.mdl", "ext-model"}}, true);
	MakeArchive(externalDir / "two.pxpak", PakFormat::PrimeXtPak,
		{{"override.txt", "two"}}, true);

	const std::string onePath = Utf8String(externalDir / "one.pxpak");
	const std::string twoPath = Utf8String(externalDir / "two.pxpak");
	const std::string invalidPath = Utf8String(externalDir / "missing.pxpak");

	FileSystem fileSystem;
	assert(!fileSystem.AddArchiveSearchPath(std::string{invalidPath}));
	assert(fileSystem.AddArchiveSearchPath(std::string{onePath}));
	assert(fileSystem.AddArchiveSearchPath(std::string{onePath}));
	assert(fileSystem.HasArchiveSearchPath(onePath));
	assert(fileSystem.AddArchiveSearchPath(std::string{twoPath}));
	assert(fileSystem.GetArchiveSearchPaths().size() == 2);

	// The first explicitly mounted archive has higher priority.
	assert(OpenRelative(fileSystem, "override.txt") == "one");
	assert(OpenRelative(fileSystem, "models/ext.mdl") == "ext-model");

	const std::string externalDirString = Utf8String(externalDir);
	assert(OpenAbsolute(fileSystem, externalDirString + "/models/ext.mdl") == "ext-model");

	fileSystem.RemoveArchiveSearchPath(onePath);
	assert(!fileSystem.HasArchiveSearchPath(onePath));
	assert(OpenRelative(fileSystem, "override.txt") == "two");
	assert(OpenRelative(fileSystem, "models/ext.mdl").empty());

	// Re-adding appends at the end, so 'two' keeps priority until it is removed.
	assert(fileSystem.AddArchiveSearchPath(std::string{onePath}));
	assert(OpenRelative(fileSystem, "override.txt") == "two");
	fileSystem.RemoveArchiveSearchPath(twoPath);
	assert(OpenRelative(fileSystem, "override.txt") == "one");
}

void TestGameDirectoryBeatsExplicitMount()
{
	const auto gameDir = TestDirectory / "game_priority";
	const auto externalDir = TestDirectory / "external_priority";

	MakeArchive(gameDir / "game.pxpak", PakFormat::PrimeXtPak,
		{{"archive_only.txt", "game-archive"}}, true);
	MakeArchive(externalDir / "explicit.pxpak", PakFormat::PrimeXtPak,
		{{"archive_only.txt", "explicit-archive"}}, true);

	FileSystem fileSystem;
	fileSystem.AddSearchPath(Utf8String(gameDir));
	assert(fileSystem.AddArchiveSearchPath(Utf8String(externalDir / "explicit.pxpak")));
	assert(OpenRelative(fileSystem, "archive_only.txt") == "game-archive");
}

void TestLazyMountCorruptEntry()
{
	const auto lazyDir = TestDirectory / "lazy";
	std::filesystem::create_directories(lazyDir);
	const auto archivePath = lazyDir / "lazy.pxpak";

	MakeArchive(archivePath, PakFormat::PrimeXtPak,
		{{"good.bin", "good-data-0123456789"}, {"bad.bin", "bad-data-0123456789"}}, true);

	auto loaded = LoadedArchive(archivePath);
	const auto badIt = std::find_if(loaded.Entries.begin(), loaded.Entries.end(),
		[](const PakEntry& entry) { return entry.Path == "bad.bin"; });
	assert(badIt != loaded.Entries.end());
	assert(badIt->OriginalOffset < std::filesystem::file_size(archivePath));

	// Corrupt the payload without touching the directory. Mounting parses only
	// header and directory, so it must still succeed; only reading the bad
	// entry should fail.
	std::string raw = ReadFile(archivePath);
	assert(badIt->OriginalOffset < raw.size());
	raw[static_cast<std::size_t>(badIt->OriginalOffset)] ^= 0x5A;
	WriteFile(archivePath, raw);

	FileSystem fileSystem;
	assert(fileSystem.AddArchiveSearchPath(Utf8String(archivePath)));
	assert(OpenRelative(fileSystem, "good.bin") == "good-data-0123456789");
	assert(OpenRelative(fileSystem, "bad.bin").empty());
	assert(fileSystem.FileExists("good.bin"));
	assert(!fileSystem.FileExists("bad.bin"));
}
}

int main()
{
	std::filesystem::remove_all(TestDirectory);
	std::filesystem::create_directories(TestDirectory);

	TestAutoMountAndPriority();
	TestExplicitMountOrder();
	TestGameDirectoryBeatsExplicitMount();
	TestLazyMountCorruptEntry();

	std::filesystem::remove_all(TestDirectory);
	std::cout << "filesystem_mount_test passed\n";
	return 0;
}
