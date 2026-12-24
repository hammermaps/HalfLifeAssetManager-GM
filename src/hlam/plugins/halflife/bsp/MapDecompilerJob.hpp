#pragma once

#include <memory>

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include "plugins/halflife/bsp/MapDecompilerOptions.hpp"
#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"

class AssetManager;

/**
*\t@brief Runs the map decompiler for one BSP file and streams its output.
*\tOne process per file on purpose: the tool buffers its log per job when it is given
*\tmultiple files and prints it only after the job finished, which would break the live
*\tlog and per-file cancellation.
*/
class MapDecompilerJob final : public QObject
{
	Q_OBJECT

public:
	explicit MapDecompilerJob(AssetManager* application, QObject* parent = nullptr);
	~MapDecompilerJob();

	/**
	*\t@brief Starts decompiling one file.
	*\t@param program Resolved program, see @ref FindMapDecompilerProgram.
	*\t@param options Options for this run. An empty destination means "next to the BSP".
	*\t@param bspFileName Absolute path of the file to decompile.
	*\t@return false if the run could not be started; @ref GetLastError has the reason.
	*/
	bool Start(const MapDecompilerProgram& program, const MapDecompilerOptions& options, const QString& bspFileName);

	/**
	*\t@brief Terminates the running process and discards its partial output.
	*/
	void Cancel();

	bool IsRunning() const;

	const QString& GetBspFileName() const { return _bspFileName; }

	const QString& GetLastError() const { return _lastError; }

signals:
	/** @brief One line of tool output (stdout and stderr are merged). */
	void LineReceived(const QString& line);

	/**
	*\t@brief Emitted once per run, also when it failed or was cancelled.
	*\t@param mapFileName Path of the written map file, empty if none was written.
	*\t@param wadFileName Path of the written texture WAD, empty if none was written.
	*/
	void Finished(bool success, const QString& mapFileName, const QString& wadFileName, const QString& errorMessage);

private slots:
	void OnReadyReadStandardOutput();

	void OnProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);

	void OnProcessError(QProcess::ProcessError error);

private:
	/**
	*	@brief The tool can't read packed maps, it gets an unpacked copy.
	*	@return File to decompile, empty if it could not be unpacked.
	*/
	QString GetReadableBspFileName();

	void EmitBufferedLines(bool flush);

	AssetManager* const _application;

	QProcess* const _process;

	MapDecompilerProgram _program;

	MapDecompilerOptions _options;

	QString _bspFileName;

	std::unique_ptr<QTemporaryDir> _unpackDirectory;

	QString _destinationDirectory;

	QString _lastError;

	QString _buffer;

	bool _cancelled{false};

	bool _started{false};
};
