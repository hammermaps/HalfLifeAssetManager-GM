#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include "plugins/halflife/studiomodel/ModelToolProgram.hpp"

namespace
{
// Kept in sync with the install destinations in the root CMakeLists.txt.
constexpr auto InstalledToolsPath{"share/Half-Life Asset Manager/Half-Life Asset Manager/tools"};

QString GetToolBaseName(ModelTool tool)
{
	return tool == ModelTool::Decompile ? QStringLiteral("mdldec") : QStringLiteral("studiomdl");
}

QString GetToolDirectoryName(ModelTool tool)
{
	return tool == ModelTool::Decompile ? QStringLiteral("mdldec") : QStringLiteral("studiomdl");
}

ModelToolProgram TryPath(const QString& path)
{
	const QFileInfo info{path};

	if (!info.exists() || !info.isFile())
	{
		return {};
	}

	return {info.absoluteFilePath()};
}

ModelToolProgram TryDirectory(const QString& directory, ModelTool tool)
{
	return TryPath(QDir{directory}.filePath(GetModelToolExecutableName(tool)));
}
}

QString GetModelToolExecutableName(ModelTool tool)
{
#ifdef Q_OS_WIN
	return GetToolBaseName(tool) + QStringLiteral(".exe");
#else
	return GetToolBaseName(tool);
#endif
}

ModelToolProgram FindModelToolProgram(ModelTool tool, const QString& overridePath)
{
	if (!overridePath.isEmpty())
	{
		if (const auto program = TryPath(overridePath); program.IsValid())
		{
			return program;
		}
	}

	const QDir applicationDir{QCoreApplication::applicationDirPath()};
	const auto toolDirectory = GetToolDirectoryName(tool);

	// Build tree and portable/Windows install: staged inside the HLAM folder.
	if (const auto program = TryDirectory(applicationDir.filePath(QStringLiteral("tools/%1").arg(toolDirectory)),
		tool); program.IsValid())
	{
		return program;
	}

	// Linux install: <prefix>/share/.../tools/<tool>.
	for (const auto& prefix : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
	{
		const auto directory = QDir{prefix}.filePath(QString::fromLatin1(InstalledToolsPath));

		if (const auto program = TryDirectory(QDir{directory}.filePath(toolDirectory), tool); program.IsValid())
		{
			return program;
		}
	}

	// Last resort: an installation on PATH.
	const auto onPath = QStandardPaths::findExecutable(GetToolBaseName(tool));

	if (!onPath.isEmpty())
	{
		return {onPath};
	}

	return {};
}

QStringList BuildModelToolArguments(ModelTool tool, const QString& inputFileName, const QString& outputDirectory)
{
	QStringList arguments;

	arguments.append(QDir::toNativeSeparators(QFileInfo{inputFileName}.absoluteFilePath()));

	if (tool == ModelTool::Decompile && !outputDirectory.isEmpty())
	{
		arguments.append(QDir::toNativeSeparators(QFileInfo{outputDirectory}.absoluteFilePath()));
	}

	return arguments;
}

QString GetModelToolWorkingDirectory(ModelTool tool, const QString& inputFileName)
{
	// Both tools write relative to the current directory and studiomdl resolves the
	// QC's $modelname against it, so run in the input file's directory.
	return QFileInfo{inputFileName}.absolutePath();
}
