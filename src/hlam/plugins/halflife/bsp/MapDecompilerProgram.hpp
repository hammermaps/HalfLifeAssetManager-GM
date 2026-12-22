#pragma once

#include <QString>
#include <QStringList>

#include "plugins/halflife/bsp/MapDecompilerOptions.hpp"

/**
*\t@brief Locates the bundled map decompiler and builds its command line.
*\tNo QObject involved: this is checked by a standalone test (tests/mapdecompiler_args_test.cpp).
*/
struct MapDecompilerProgram
{
	/** @brief Program to launch: "dotnet" for framework-dependent builds, the exe otherwise. */
	QString Executable;

	/** @brief The .dll (framework-dependent) or .exe (self-contained) to run. */
	QString ProgramPath;

	/** @brief True when the program has to be launched through the .NET runtime. */
	bool RequiresRuntime{false};

	bool IsValid() const { return !Executable.isEmpty() && !ProgramPath.isEmpty(); }

	QString GetDisplayName() const;
};

/**
*\t@brief Finds the decompiler program.
*\tSearch order: explicit override, then tools/mapdecompiler next to the HLAM binary
*\t(build tree and portable/Windows install), then the Linux install location under
*\tshare/Half-Life Asset Manager/Half-Life Asset Manager/tools/mapdecompiler.
*\t@param overridePath User configured path to MapDecompilerCmdLine.dll or .exe. May be empty.
*\t@return The resolved program, or a program with empty fields if nothing was found.
*/
MapDecompilerProgram FindMapDecompilerProgram(const QString& overridePath);

/**
*\t@brief Builds the arguments for one decompilation run.
*\tThe file is placed directly after the strategy verb and before the options; the tool's
*\tpositional file list is variadic so options have to come last.
*\t@param options Options to encode. @ref MapDecompilerOptions::DestinationDirectory is only
*\tadded when not empty.
*\t@param bspFileName Absolute path to the BSP file.
*/
QStringList BuildMapDecompilerArguments(const MapDecompilerOptions& options, const QString& bspFileName);

/**
*\t@brief Splits a user supplied wildcard list ("trigger_*, func_*") into its entries.
*/
QStringList SplitMapDecompilerWildcards(const QString& text);

/**
*\t@brief Joins wildcard entries back into the editable string form.
*/
QString JoinMapDecompilerWildcards(const QStringList& wildcards);
