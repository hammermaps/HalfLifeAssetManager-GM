#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/std.h>

#include "application/AssetIO.hpp"
#include "filesystem/FileSystem.hpp"
#include "formats/pak/PakMount.hpp"

#include "utility/IOUtils.hpp"
#include "utility/Platform.hpp"

namespace
{
std::string PathToUtf8(const std::filesystem::path& path)
{
	const std::u8string u8 = path.u8string();
	return std::string{reinterpret_cast<const char*>(u8.data()), u8.size()};
}

FilePtr TryOpenPhysicalFile(const std::string& fileName, bool binary, bool exclusive)
{
	FilePtr file;

	if (exclusive)
	{
		file.reset(utf8_exclusive_read_fopen(fileName.c_str(), binary));
	}
	else
	{
		file.reset(utf8_fopen(fileName.c_str(), binary ? "rb" : "r"));
	}

	return file;
}

std::string LowerAscii(std::string_view value)
{
	std::string result;
	result.reserve(value.size());

	for (const unsigned char ch : value)
	{
		result.push_back(static_cast<char>(std::tolower(ch)));
	}

	return result;
}

FilePtr MakeReadOnlyMemoryFile(std::vector<std::byte>&& data)
{
#if defined(__GLIBC__)
	struct Cookie
	{
		std::vector<std::byte> Data;
		std::size_t Position = 0;
	};

	auto readCookie = [](void* rawCookie, char* buffer, std::size_t size) -> ssize_t
	{
		auto* cookie = static_cast<Cookie*>(rawCookie);
		const std::size_t remaining = cookie->Position <= cookie->Data.size()
			? cookie->Data.size() - cookie->Position
			: 0;
		const std::size_t count = std::min(size, remaining);
		if (count > 0)
		{
			std::memcpy(buffer, cookie->Data.data() + cookie->Position, count);
			cookie->Position += count;
		}
		return static_cast<ssize_t>(count);
	};

	auto seekCookie = [](void* rawCookie, off64_t* offset, int whence) -> int
	{
		auto* cookie = static_cast<Cookie*>(rawCookie);
		const off64_t size = static_cast<off64_t>(cookie->Data.size());
		off64_t base = 0;

		switch (whence)
		{
		case SEEK_SET: base = 0; break;
		case SEEK_CUR: base = static_cast<off64_t>(cookie->Position); break;
		case SEEK_END: base = size; break;
		default: return -1;
		}

		const off64_t newPosition = base + *offset;
		if (newPosition < 0)
		{
			return -1;
		}

		cookie->Position = static_cast<std::size_t>(std::min<off64_t>(newPosition, size));
		*offset = newPosition;
		return 0;
	};

	auto closeCookie = [](void* rawCookie) -> int
	{
		delete static_cast<Cookie*>(rawCookie);
		return 0;
	};

	cookie_io_functions_t functions{};
	functions.read = readCookie;
	functions.write = nullptr;
	functions.seek = seekCookie;
	functions.close = closeCookie;

	auto* cookie = new Cookie{std::move(data), 0};
	std::FILE* file = fopencookie(cookie, "r", functions);
	if (!file)
	{
		delete cookie;
	}

	return FilePtr{file};
#else
	std::FILE* file = std::tmpfile();
	if (!file)
	{
		return {};
	}

	if (!data.empty() && std::fwrite(data.data(), 1, data.size(), file) != data.size())
	{
		std::fclose(file);
		return {};
	}

	std::rewind(file);
	return FilePtr{file};
#endif
}

std::string SanitizeFileComponent(std::string_view value)
{
	std::string result;
	result.reserve(value.size());

	for (const unsigned char ch : value)
	{
		if (std::isalnum(ch) || ch == '.' || ch == '_' || ch == '-')
		{
			result.push_back(static_cast<char>(ch));
		}
		else
		{
			result.push_back('_');
		}
	}

	if (result.empty())
	{
		result = "entry";
	}

	return result;
}
}

bool FileSystem::IsSamePath(std::string_view lhs, std::string_view rhs)
{
	if (lhs == rhs)
	{
		return true;
	}

#if defined(WIN32)
	return LowerAscii(lhs) == LowerAscii(rhs);
#else
	return false;
#endif
}

std::string FileSystem::NormalizeAbsolutePath(std::string_view path)
{
	if (path.empty())
	{
		return {};
	}

	std::error_code error;
	const auto input = std::filesystem::u8path(std::string{path});
	auto absolute = std::filesystem::weakly_canonical(input, error);
	if (error)
	{
		error.clear();
		absolute = std::filesystem::absolute(input, error);
	}
	if (error)
	{
		absolute = input;
	}

	return PathToUtf8(absolute.lexically_normal());
}

std::string FileSystem::NormalizeInternalPath(std::string_view path)
{
	std::string result{path};
	std::replace(result.begin(), result.end(), '\\', '/');

	while (result.rfind("./", 0) == 0)
	{
		result.erase(0, 2);
	}

	while (!result.empty() && result.front() == '/')
	{
		result.erase(0, 1);
	}

	return result;
}

bool FileSystem::HasSearchPath(std::string_view path) const
{
	if (path.empty())
	{
		return false;
	}

	const std::string normalized = NormalizeAbsolutePath(path);

	for (const auto& entry : _searchEntries)
	{
		if (IsSamePath(entry.Path, path) || IsSamePath(entry.AbsolutePath, normalized))
		{
			return true;
		}
	}

	return false;
}

void FileSystem::AddDirectoryEntry(std::string&& path, std::string&& absolutePath)
{
	for (const auto& entry : _searchEntries)
	{
		if (entry.Archive == nullptr && (IsSamePath(entry.Path, path) || IsSamePath(entry.AbsolutePath, absolutePath)))
		{
			return;
		}
	}

	SearchEntry newEntry;
	newEntry.Path = std::move(path);
	newEntry.AbsolutePath = std::move(absolutePath);
	_searchEntries.push_back(std::move(newEntry));
}

void FileSystem::AddSearchPath(std::string&& path)
{
	if (path.empty())
	{
		return;
	}

	std::string absolutePath = NormalizeAbsolutePath(path);
	if (HasSearchPath(absolutePath))
	{
		return;
	}

	const std::string storedPath = path;
	const std::string scanAbsolute = absolutePath;
	AddDirectoryEntry(std::move(path), std::move(absolutePath));
	ScanDirectoryArchives(storedPath, scanAbsolute);
}

void FileSystem::ScanDirectoryArchives(const std::string& directoryPath, const std::string& directoryAbsolute)
{
	std::error_code error;
	std::filesystem::directory_iterator iterator;
	try
	{
		iterator = std::filesystem::directory_iterator{std::filesystem::u8path(directoryPath), error};
	}
	catch (const std::filesystem::filesystem_error&)
	{
		return;
	}

	if (error)
	{
		return;
	}

	struct Candidate
	{
		std::string Name;
		std::filesystem::path Path;
	};

	std::vector<Candidate> paks;
	std::vector<Candidate> pxpaks;

	for (const auto& entry : iterator)
	{
		std::error_code statusError;
		if (!entry.is_regular_file(statusError) || statusError)
		{
			continue;
		}

		std::string extension = PathToUtf8(entry.path().extension());
		std::transform(extension.begin(), extension.end(), extension.begin(),
			[](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

		const std::string name = PathToUtf8(entry.path().filename());
		if (extension == ".pak")
		{
			paks.push_back({name, entry.path()});
		}
		else if (extension == ".pxpak")
		{
			pxpaks.push_back({name, entry.path()});
		}
	}

	auto sortAscending = [](std::vector<Candidate>& candidates)
	{
		std::sort(candidates.begin(), candidates.end(), [](const Candidate& lhs, const Candidate& rhs)
		{
			return LowerAscii(lhs.Name) < LowerAscii(rhs.Name);
		});
	};

	sortAscending(paks);
	sortAscending(pxpaks);

	// Xash3D/PrimeXT mounts loose directories first, then pxpak archives,
	// then pak archives; later files override earlier ones. With a first-match
	// HLAM search list this becomes: directory, pxpak descending, pak descending.
	auto mountList = [&](const std::vector<Candidate>& candidates)
	{
		for (auto it = candidates.rbegin(); it != candidates.rend(); ++it)
		{
			const std::string archivePath = PathToUtf8(it->Path);
			std::error_code existsError;
			if (!std::filesystem::exists(it->Path, existsError) || existsError)
			{
				continue;
			}

			try
			{
				auto archive = pak::MountedArchive::Open(it->Path);
				SearchEntry newEntry;
				newEntry.Path = archivePath;
				newEntry.AbsolutePath = NormalizeAbsolutePath(archivePath);
				newEntry.MountRoot = directoryAbsolute;
				newEntry.Archive = std::move(archive);
				newEntry.Automatic = true;
				_searchEntries.push_back(std::move(newEntry));
			}
			catch (const AssetException& e)
			{
				_mountWarnings.push_back(e.what());
			}
		}
	};

	mountList(pxpaks);
	mountList(paks);
}

void FileSystem::RemoveSearchPath(std::string_view path)
{
	if (path.empty())
	{
		return;
	}

	const std::string normalized = NormalizeAbsolutePath(path);

	_searchEntries.erase(std::remove_if(_searchEntries.begin(), _searchEntries.end(),
		[&](const SearchEntry& entry)
		{
			if (entry.Archive == nullptr)
			{
				return IsSamePath(entry.Path, path) || IsSamePath(entry.AbsolutePath, normalized);
			}

			// Auto-mounted archives belong to their game directory search path.
			return entry.Automatic && entry.MountRoot == normalized;
		}), _searchEntries.end());
}

void FileSystem::RemoveAllSearchPaths()
{
	_searchEntries.clear();
	_mountWarnings.clear();
}

bool FileSystem::AddArchiveSearchPath(std::string&& archivePath)
{
	if (archivePath.empty())
	{
		return false;
	}

	const std::string absolutePath = NormalizeAbsolutePath(archivePath);
	if (HasArchiveSearchPath(absolutePath))
	{
		return true;
	}

	try
	{
		auto archive = pak::MountedArchive::Open(std::filesystem::u8path(absolutePath));
		SearchEntry newEntry;
		newEntry.Path = absolutePath;
		newEntry.AbsolutePath = absolutePath;
		newEntry.MountRoot = NormalizeAbsolutePath(
			PathToUtf8(std::filesystem::u8path(absolutePath).parent_path()));
		newEntry.Archive = std::move(archive);
		newEntry.Automatic = false;
		_searchEntries.push_back(std::move(newEntry));
		return true;
	}
	catch (const AssetException& e)
	{
		_mountWarnings.push_back(e.what());
		return false;
	}
}

void FileSystem::RemoveArchiveSearchPath(std::string_view archivePath)
{
	if (archivePath.empty())
	{
		return;
	}

	const std::string normalized = NormalizeAbsolutePath(archivePath);

	_searchEntries.erase(std::remove_if(_searchEntries.begin(), _searchEntries.end(),
		[&](const SearchEntry& entry)
		{
			return entry.Archive != nullptr
				&& (IsSamePath(entry.Path, archivePath) || IsSamePath(entry.AbsolutePath, normalized));
		}), _searchEntries.end());
}

bool FileSystem::HasArchiveSearchPath(std::string_view archivePath) const
{
	if (archivePath.empty())
	{
		return false;
	}

	const std::string normalized = NormalizeAbsolutePath(archivePath);

	for (const auto& entry : _searchEntries)
	{
		if (entry.Archive != nullptr && (IsSamePath(entry.Path, archivePath) || IsSamePath(entry.AbsolutePath, normalized)))
		{
			return true;
		}
	}

	return false;
}

std::vector<std::string> FileSystem::GetArchiveSearchPaths() const
{
	std::vector<std::string> result;

	for (const auto& entry : _searchEntries)
	{
		if (entry.Archive != nullptr)
		{
			result.push_back(entry.AbsolutePath);
		}
	}

	return result;
}

FilePtr FileSystem::TryOpenArchiveEntry(
	const std::shared_ptr<pak::MountedArchive>& archive, std::string_view internalPath, bool binary) const
{
	if (!archive)
	{
		return {};
	}

	const auto index = archive->FindEntry(internalPath);
	if (!index)
	{
		return {};
	}

	try
	{
		std::vector<std::byte> data = archive->ReadEntry(*index);
		(void)binary;
		return MakeReadOnlyMemoryFile(std::move(data));
	}
	catch (const AssetException&)
	{
		return {};
	}
}

std::vector<std::string> FileSystem::GetRelativeCandidates(const std::string& absoluteFileName) const
{
	std::vector<std::string> result;
	const std::filesystem::path inputPath = std::filesystem::u8path(absoluteFileName).lexically_normal();
	if (!inputPath.is_absolute())
	{
		return result;
	}

	auto addRelative = [&](const std::string& root)
	{
		if (root.empty())
		{
			return;
		}

		std::filesystem::path rootPath = std::filesystem::u8path(root).lexically_normal();
		const std::filesystem::path relative = inputPath.lexically_relative(rootPath);
		if (relative.empty() || relative.is_absolute())
		{
			return;
		}

		const auto firstComponent = relative.begin();
		if (firstComponent != relative.end() && *firstComponent == "..")
		{
			return;
		}

		const std::string normalized = NormalizeInternalPath(PathToUtf8(relative));
		if (!normalized.empty() && std::find(result.begin(), result.end(), normalized) == result.end())
		{
			result.push_back(normalized);
		}
	};

	for (const auto& entry : _searchEntries)
	{
		if (entry.Archive == nullptr)
		{
			addRelative(entry.AbsolutePath);
		}
		else
		{
			addRelative(entry.MountRoot);
		}
	}

	return result;
}

std::string FileSystem::GetAbsolutePath(std::string_view fileName)
{
	if (fileName.empty())
	{
		return {};
	}

	std::string candidate;

	for (const auto& entry : _searchEntries)
	{
		if (entry.Archive != nullptr)
		{
			continue;
		}

		candidate.clear();
		fmt::format_to(std::back_inserter(candidate), "{}/{}", entry.Path, fileName);

		std::string realFileName;
		if (TryFindFileName(candidate, realFileName))
		{
			return realFileName;
		}
	}

	// Archive entries have no disk path. Materialize only the requested entry
	// as a single read-only content cache file for APIs that require an
	// absolute path (sound playback).
	const std::string internalPath = NormalizeInternalPath(fileName);
	for (const auto& entry : _searchEntries)
	{
		if (!entry.Archive)
		{
			continue;
		}

		const auto entryIndex = entry.Archive->FindEntry(internalPath);
		if (!entryIndex)
		{
			continue;
		}

		std::vector<std::byte> data;
		try
		{
			data = entry.Archive->ReadEntry(*entryIndex);
		}
		catch (const AssetException&)
		{
			continue;
		}

		std::error_code error;
		auto tempDirectory = std::filesystem::temp_directory_path(error) / "hlam_mounted_entries";
		if (error)
		{
			return {};
		}
		std::filesystem::create_directories(tempDirectory, error);
		if (error)
		{
			return {};
		}

		const auto& details = entry.Archive->GetEntries()[*entryIndex];
		const std::size_t archiveHash = std::hash<std::string>{}(PathToUtf8(entry.Archive->GetArchivePath()));
		const std::size_t entryHash = std::hash<std::string>{}(details.OriginalPath);
		const std::string fileNamePart = SanitizeFileComponent(
			PathToUtf8(std::filesystem::u8path(details.Path).filename()));
		const std::string materializedName = fmt::format("{:016x}_{:016x}_{}_{}",
			archiveHash, entryHash, entry.Archive->GetCacheStamp(), fileNamePart);
		const std::filesystem::path target = tempDirectory / materializedName;

		std::ofstream output{target, std::ios::binary | std::ios::trunc};
		if (!output)
		{
			return {};
		}
		if (!data.empty())
		{
			output.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
		}
		output.close();
		if (!output)
		{
			return {};
		}

		return PathToUtf8(target);
	}

	return {};
}

bool FileSystem::FileExists(const std::string& fileName) const
{
	if (fileName.empty())
	{
		return false;
	}

	if (FILE* file = utf8_fopen(fileName.c_str(), "r"); file)
	{
		std::fclose(file);
		return true;
	}

	if (!_searchEntries.empty())
	{
		if (TryOpenAbsolute(fileName, true))
		{
			return true;
		}
	}

	return false;
}

FilePtr FileSystem::TryOpenDiskAbsolute(const std::string& fileName, bool binary, bool exclusive) const
{
	FilePtr file = TryOpenPhysicalFile(fileName, binary, exclusive);
	if (file)
	{
		return file;
	}

	std::string realFileName;
	return TryFindFileName(fileName, realFileName);
}

FilePtr FileSystem::TryOpenAbsolute(const std::string& fileName, bool binary, bool exclusive) const
{
	if (fileName.empty())
	{
		return {};
	}

	// Loose files always override archives, matching engine path priority.
	FilePtr diskFile = TryOpenDiskAbsolute(fileName, binary, exclusive);
	if (diskFile)
	{
		return diskFile;
	}

	const std::filesystem::path inputPath = std::filesystem::u8path(fileName);
	std::vector<std::string> candidates;

	if (inputPath.is_absolute())
	{
		candidates = GetRelativeCandidates(fileName);
	}
	else
	{
		candidates.push_back(NormalizeInternalPath(fileName));
	}

	for (const auto& candidate : candidates)
	{
		FilePtr file = TryOpen(candidate, binary, exclusive);
		if (file)
		{
			return file;
		}
	}

	return {};
}

FilePtr FileSystem::TryOpen(std::string_view fileName, bool binary, bool exclusive) const
{
	if (fileName.empty())
	{
		return {};
	}

	const std::string normalizedFileName = NormalizeInternalPath(fileName);
	std::string candidate;

	for (const auto& entry : _searchEntries)
	{
		if (entry.Archive == nullptr)
		{
			candidate.clear();
			fmt::format_to(std::back_inserter(candidate), "{}/{}", entry.Path, normalizedFileName);

			FilePtr file = TryOpenDiskAbsolute(candidate, binary, exclusive);
			if (file)
			{
				return file;
			}
			continue;
		}

		FilePtr archiveFile = TryOpenArchiveEntry(entry.Archive, normalizedFileName, binary);
		if (archiveFile)
		{
			return archiveFile;
		}
	}

	return {};
}

FilePtr FileSystem::TryFindFileName(const std::string& fileName, std::string& realFileName) const
{
	const std::filesystem::path absoluteFileName = std::filesystem::u8path(fileName);
	const std::filesystem::path absoluteDirectory = absoluteFileName.parent_path();
	const std::string baseFileName = PathToUtf8(absoluteFileName.filename());

	try
	{
		for (const auto& candidate : std::filesystem::directory_iterator(absoluteDirectory))
		{
			if (!candidate.is_regular_file() && !candidate.is_symlink())
			{
				continue;
			}

			const std::filesystem::path& candidatePath = candidate.path();
			const std::string candidateName = PathToUtf8(candidatePath.filename());

			if (0 == strcasecmp(baseFileName.c_str(), candidateName.c_str()))
			{
				const std::string candidateFileName = PathToUtf8(candidatePath);

				auto file = TryOpenPhysicalFile(candidateFileName, true, false);

				if (file)
				{
					realFileName = candidateFileName;
					return file;
				}
			}
		}
	}
	catch (const std::filesystem::filesystem_error&)
	{
		// Can't do anything about this. Maybe log the error?
	}

	realFileName.clear();

	return {};
}
