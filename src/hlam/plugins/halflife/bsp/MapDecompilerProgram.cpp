#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include "plugins/halflife/bsp/MapDecompilerOptions.hpp"
#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"

namespace
{
constexpr auto CommandLineFileName{"MapDecompilerCmdLine.dll"};
constexpr auto CommandLineExeName{"MapDecompilerCmdLine.exe"};
// Kept in sync with the install destination in the root CMakeLists.txt.
constexpr auto InstalledToolsPath{"share/Half-Life Asset Manager/Half-Life Asset Manager/tools/mapdecompiler"};

QString BoolToString(bool value)
{
	return value ? QStringLiteral("true") : QStringLiteral("false");
}

MapDecompilerProgram MakeRuntimeProgram(const QString& dllPath)
{
	const QString dotnet = QStandardPaths::findExecutable(QStringLiteral("dotnet"));

	if (dotnet.isEmpty())
	{
		return {};
	}

	return {dotnet, dllPath, true};
}

MapDecompilerProgram MakeNativeProgram(const QString& exePath)
{
	return {exePath, exePath, false};
}

MapDecompilerProgram TryPath(const QString& path)
{
	const QFileInfo info{path};

	if (!info.exists() || !info.isFile())
	{
		return {};
	}

	if (info.suffix().compare(QStringLiteral("dll"), Qt::CaseInsensitive) == 0)
	{
		return MakeRuntimeProgram(info.absoluteFilePath());
	}

	return MakeNativeProgram(info.absoluteFilePath());
}
}

QString MapDecompilerProgram::GetDisplayName() const
{
	if (!IsValid())
	{
		return {};
	}

	return RequiresRuntime
		? QStringLiteral("%1 %2").arg(Executable, ProgramPath)
		: ProgramPath;
}

QString MapDecompilerStrategyToString(MapDecompilerStrategy value)
{
	switch (value)
	{
	case MapDecompilerStrategy::Tree: return QStringLiteral("Tree");
	case MapDecompilerStrategy::FaceToBrush: return QStringLiteral("FaceToBrush");
	}

	return QStringLiteral("Tree");
}

MapDecompilerStrategy MapDecompilerStrategyFromString(const QString& value)
{
	return value.compare(QStringLiteral("FaceToBrush"), Qt::CaseInsensitive) == 0
		? MapDecompilerStrategy::FaceToBrush
		: MapDecompilerStrategy::Tree;
}

QString MapDecompilerBrushOptimizationToString(MapDecompilerBrushOptimization value)
{
	switch (value)
	{
	case MapDecompilerBrushOptimization::BestTextureMatch: return QStringLiteral("BestTextureMatch");
	case MapDecompilerBrushOptimization::FewestBrushes: return QStringLiteral("FewestBrushes");
	}

	return QStringLiteral("BestTextureMatch");
}

MapDecompilerBrushOptimization MapDecompilerBrushOptimizationFromString(const QString& value)
{
	return value.compare(QStringLiteral("FewestBrushes"), Qt::CaseInsensitive) == 0
		? MapDecompilerBrushOptimization::FewestBrushes
		: MapDecompilerBrushOptimization::BestTextureMatch;
}

MapDecompilerProgram FindMapDecompilerProgram(const QString& overridePath)
{
	if (!overridePath.isEmpty())
	{
		if (const auto program = TryPath(overridePath); program.IsValid())
		{
			return program;
		}
	}

	const QDir applicationDir{QCoreApplication::applicationDirPath()};

	// Build tree and portable/Windows install: the tool is staged inside the HLAM folder.
	{
		const auto dll = applicationDir.filePath(QStringLiteral("tools/mapdecompiler/%1").arg(CommandLineFileName));

		if (const auto program = TryPath(dll); program.IsValid())
		{
			return program;
		}

		const auto exe = applicationDir.filePath(QStringLiteral("tools/mapdecompiler/%1").arg(CommandLineExeName));

		if (const auto program = TryPath(exe); program.IsValid())
		{
			return program;
		}
	}

	// Linux install: binary is in bin/, the tool lives in the data directory.
	{
		const auto dll = applicationDir.filePath(
			QStringLiteral("../%1/%2").arg(InstalledToolsPath, CommandLineFileName));

		if (const auto program = TryPath(dll); program.IsValid())
		{
			return program;
		}
	}

	return {};
}

QStringList BuildMapDecompilerArguments(const MapDecompilerOptions& options, const QString& bspFileName)
{
	QStringList arguments;

	arguments.append(MapDecompilerStrategyToString(options.Strategy));
	arguments.append(QDir::toNativeSeparators(bspFileName));

	if (!options.DestinationDirectory.isEmpty())
	{
		arguments.append(QStringLiteral("--destination"));
		arguments.append(QDir::toNativeSeparators(options.DestinationDirectory));
	}

	arguments.append(QStringLiteral("--generate-wad-file"));
	arguments.append(BoolToString(options.GenerateWadFile));

	// The FaceToBrush verb of the tool does not accept these options.
	if (options.Strategy == MapDecompilerStrategy::Tree)
	{
		arguments.append(QStringLiteral("--apply-null"));
		arguments.append(BoolToString(options.ApplyNullToGeneratedFaces));

		arguments.append(QStringLiteral("--generate-origin-brushes"));
		arguments.append(BoolToString(options.AlwaysGenerateOriginBrushes));

		arguments.append(QStringLiteral("--merge-brushes"));
		arguments.append(BoolToString(options.MergeBrushes));

		arguments.append(QStringLiteral("--include-liquids"));
		arguments.append(BoolToString(options.IncludeLiquids));

		arguments.append(QStringLiteral("--brush-optimization"));
		arguments.append(MapDecompilerBrushOptimizationToString(options.BrushOptimization));

		for (const auto& wildcard : options.TriggerEntityWildcards)
		{
			arguments.append(QStringLiteral("--trigger-wildcard"));
			arguments.append(wildcard);
		}
	}

	return arguments;
}

QStringList SplitMapDecompilerWildcards(const QString& text)
{
	QStringList wildcards;

	for (auto entry : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
	{
		entry = entry.trimmed();

		if (!entry.isEmpty() && !wildcards.contains(entry))
		{
			wildcards.append(entry);
		}
	}

	return wildcards;
}

QString JoinMapDecompilerWildcards(const QStringList& wildcards)
{
	return wildcards.join(QStringLiteral(", "));
}
