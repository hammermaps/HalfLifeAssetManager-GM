#pragma once

#include <memory>
#include <vector>

#include "filesystem/IFileSystem.hpp"

namespace pak
{
class MountedArchive;
}

/**
*	@ingroup FileSystem
*
*	@{
*/

class FileSystem final : public IFileSystem
{
public:
	FileSystem() = default;
	~FileSystem() = default;

	FileSystem(const FileSystem&) = delete;
	FileSystem& operator=(const FileSystem&) = delete;

	bool HasSearchPath(std::string_view path) const override final;

	void AddSearchPath(std::string&& path) override final;

	void RemoveSearchPath(std::string_view path) override final;

	void RemoveAllSearchPaths() override final;

	bool AddArchiveSearchPath(std::string&& archivePath) override final;

	void RemoveArchiveSearchPath(std::string_view archivePath) override final;

	bool HasArchiveSearchPath(std::string_view archivePath) const override final;

	std::vector<std::string> GetArchiveSearchPaths() const override final;

	std::string GetAbsolutePath(std::string_view fileName) override final;

	bool FileExists(const std::string& fileName) const override final;

	FilePtr TryOpenAbsolute(const std::string& fileName, bool binary, bool exclusive = false) const override final;

	FilePtr TryOpen(std::string_view fileName, bool binary, bool exclusive = false) const override final;

	/**
	*	@brief Returns warnings collected while auto-mounting package archives.
	*/
	const std::vector<std::string>& GetMountWarnings() const { return _mountWarnings; }

private:
	struct SearchEntry
	{
		std::string Path;
		std::string AbsolutePath;
		std::string MountRoot;
		std::shared_ptr<pak::MountedArchive> Archive;
		bool Automatic = false;
	};

	FilePtr TryFindFileName(const std::string& fileName, std::string& realFileName) const;
	FilePtr TryOpenDiskAbsolute(const std::string& fileName, bool binary, bool exclusive) const;
	void AddDirectoryEntry(std::string&& path, std::string&& absolutePath);
	void ScanDirectoryArchives(const std::string& directoryPath, const std::string& directoryAbsolute);
	FilePtr TryOpenArchiveEntry(const std::shared_ptr<pak::MountedArchive>& archive,
		std::string_view internalPath, bool binary) const;
	std::vector<std::string> GetRelativeCandidates(const std::string& absoluteFileName) const;
	static bool IsSamePath(std::string_view lhs, std::string_view rhs);
	static std::string NormalizeAbsolutePath(std::string_view path);
	static std::string NormalizeInternalPath(std::string_view path);

private:
	std::vector<SearchEntry> _searchEntries;
	std::vector<std::string> _mountWarnings;
};

/** @} */
