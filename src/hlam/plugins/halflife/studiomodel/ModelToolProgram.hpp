#pragma once

#include <QString>
#include <QStringList>

/**
*\t@brief The two vendored model tools.
*/
enum class ModelTool
{
	/** @brief DecompMDL: .mdl -> SMD + QC + bitmaps. */
	Decompile,

	/** @brief studiomdl: QC + SMD -> .mdl. */
	Compile,
};

/**
*\t@brief Locates one of the bundled model tools and builds its command line.
*\tNo QObject involved, so the argument building can be checked by a standalone test.
*/
struct ModelToolProgram
{
	/** @brief Absolute path of the native executable. */
	QString Executable;

	bool IsValid() const { return !Executable.isEmpty(); }

	QString GetDisplayName() const { return Executable; }
};

/**
*\t@brief File name of the tool's executable for the current platform.
*/
QString GetModelToolExecutableName(ModelTool tool);

/**
*\t@brief Finds a model tool.
*\tSearch order: explicit override, tools/<tool> next to the HLAM binary (build tree and
*\tportable/Windows install), the Linux install location under
*\tshare/Half-Life Asset Manager/Half-Life Asset Manager/tools/<tool>, then PATH.
*\t@param tool Tool to find.
*\t@param overridePath User configured path to the executable. May be empty.
*\t@return The found program, or a program with an empty executable if nothing was found.
*/
ModelToolProgram FindModelToolProgram(ModelTool tool, const QString& overridePath);

/**
*\t@brief Builds the command line for one run.
*\tDecompiling takes the model followed by the output directory, compiling takes only the QC.
*\t@param tool Tool to run.
*\t@param inputFileName Model file to decompile, or QC file to compile.
*\t@param outputDirectory Only used when decompiling; empty means "next to the model".
*/
QStringList BuildModelToolArguments(ModelTool tool, const QString& inputFileName, const QString& outputDirectory);

/**
*\t@brief Directory the tool has to run in.
*\tBoth tools resolve the paths inside their output relative to the current directory, and
*\tstudiomdl resolves the QC's $modelname against it, so this is always the input file's
*\tdirectory.
*/
QString GetModelToolWorkingDirectory(ModelTool tool, const QString& inputFileName);
