#pragma once

#include <memory>

#include <QDialog>

#include "plugins/halflife/studiomodel/ModelToolProgram.hpp"

class AssetManager;
class ModelToolJob;
class ModelToolSettings;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

/**
*\t@brief Runs the vendored model tools on a single file.
*\tThe dialog owns one job at a time and shows the tool's output live.
*/
class ModelToolDialog final : public QDialog
{
	Q_OBJECT

public:
	/**
	*\t@param application Owning application, used for the main window.
	*\t@param settings Persistent program paths and defaults.
	*\t@param tool Tool to start with.
	*\t@param inputFileName File to prefill, may be empty.
	*/
	ModelToolDialog(AssetManager* application, ModelToolSettings* settings, ModelTool tool,
		const QString& inputFileName, QWidget* parent = nullptr);

	~ModelToolDialog();

protected:
	void accept() override;

private slots:
	void OnBrowseInput();

	void OnBrowseOutput();

	void OnModeChanged();

	void OnRun();

	void OnCancel();

	void OnLineReceived(const QString& line);

	void OnFinished(bool success, const QString& errorMessage);

private:
	void UpdateInputFilter();

	AssetManager* const _application;

	ModelToolSettings* const _settings;

	ModelToolJob* _job{};

	QComboBox* _modeCombo{};

	QLineEdit* _inputEdit{};

	QLineEdit* _outputEdit{};

	QPushButton* _inputBrowseButton{};

	QPushButton* _outputBrowseButton{};

	QPushButton* _runButton{};

	QPushButton* _cancelButton{};

	QPushButton* _closeButton{};

	QPlainTextEdit* _logView{};

	QLabel* _statusLabel{};
};
