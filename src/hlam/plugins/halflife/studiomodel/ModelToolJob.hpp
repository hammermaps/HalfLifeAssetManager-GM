#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include "plugins/halflife/studiomodel/ModelToolProgram.hpp"

/**
*\t@brief Runs one model tool for one input file and streams its output.
*\tOne process per file, stdout and stderr merged, like the map decompiler job.
*/
class ModelToolJob final : public QObject
{
	Q_OBJECT

public:
	explicit ModelToolJob(QObject* parent = nullptr);
	~ModelToolJob();

	/**
	*\t@brief Starts the tool.
	*\t@param program Resolved program, see @ref FindModelToolProgram.
	*\t@param tool Tool to run.
	*\t@param inputFileName Model (decompile) or QC (compile) to process.
	*\t@param outputDirectory Output directory for decompiling; ignored when compiling.
	*\t@return false if the run could not be started; @ref GetLastError has the reason.
	*/
	bool Start(const ModelToolProgram& program, ModelTool tool, const QString& inputFileName,
		const QString& outputDirectory);

	/**
	*\t@brief Terminates the running process and discards its partial output.
	*/
	void Cancel();

	bool IsRunning() const;

	ModelTool GetTool() const { return _tool; }

	const QString& GetInputFileName() const { return _inputFileName; }

	const QString& GetLastError() const { return _lastError; }

signals:
	/** @brief One line of tool output (stdout and stderr are merged). */
	void LineReceived(const QString& line);

	/**
	*\t@brief Emitted once per run, also when it failed or was cancelled.
	*\t@param success True when the tool exited with code 0.
	*\t@param errorMessage Reason for a failure, empty on success.
	*/
	void Finished(bool success, const QString& errorMessage);

private slots:
	void OnReadyReadStandardOutput();

	void OnProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);

	void OnProcessError(QProcess::ProcessError error);

private:
	void EmitBufferedLines(bool flush);

	QProcess* const _process;

	ModelTool _tool{ModelTool::Decompile};

	QString _inputFileName;

	QString _lastError;

	QString _buffer;

	bool _cancelled{false};

	bool _started{false};
};
