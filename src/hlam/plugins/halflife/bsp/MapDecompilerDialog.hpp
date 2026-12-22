#pragma once

#include <QDialog>

#include "plugins/halflife/bsp/MapDecompilerOptions.hpp"
#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"

class AssetManager;
class MapDecompilerJob;
class MapDecompilerSettings;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

/**
*\t@brief Options dialog for decompiling a single BSP file.
*\tThe widget layout is built in code instead of a .ui file because the dialog is a
*\tstraight form; it keeps the code path for enabling/disabling tree-only options in one place.
*/
class MapDecompilerDialog final : public QDialog
{
	Q_OBJECT

public:
	explicit MapDecompilerDialog(AssetManager* application, MapDecompilerSettings* settings, QWidget* parent = nullptr);

	~MapDecompilerDialog();

	/**
	*\t@brief Preselects a map file to decompile.
	*/
	void SetMapFile(const QString& fileName);

private slots:
	void OnBrowseMapFile();

	void OnBrowseDestination();

	void OnDecompile();

	void OnCancel();

	void OnStrategyChanged();

	void OnJobLineReceived(const QString& line);

	void OnJobFinished(bool success, const QString& mapFileName, const QString& wadFileName,
		const QString& errorMessage);

private:
	MapDecompilerOptions GetOptions() const;

	void SetOptions(const MapDecompilerOptions& options);

	void UpdateTreeOnlyOptionsEnabled();

	void AppendLog(const QString& line);

	void UpdateProgramLabel();

	void SetRunning(bool running);

	bool _running{false};

	AssetManager* const _application;

	MapDecompilerSettings* const _settings;

	MapDecompilerJob* const _job;

	QLineEdit* _mapFileEdit{};

	QPushButton* _browseMapFileButton{};

	QLineEdit* _destinationEdit{};

	QPushButton* _browseDestinationButton{};

	QComboBox* _strategyCombo{};

	QCheckBox* _applyNullCheck{};

	QCheckBox* _originBrushesCheck{};

	QCheckBox* _mergeBrushesCheck{};

	QCheckBox* _includeLiquidsCheck{};

	QComboBox* _brushOptimizationCombo{};

	QLineEdit* _wildcardsEdit{};

	QCheckBox* _generateWadCheck{};

	QLabel* _programLabel{};

	QPlainTextEdit* _logView{};

	QPushButton* _decompileButton{};

	QPushButton* _cancelButton{};

	QPushButton* _closeButton{};
};
