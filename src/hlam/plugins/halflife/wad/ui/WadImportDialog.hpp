#pragma once

#include <QDialog>

#include <QImage>
#include <QString>

#include "formats/wad/WadTextureConversion.hpp"

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace wad
{
enum class WadImportConflictMode
{
	Ask = 0,
	AutoRename,
	Replace,
	Skip
};

class WadImportDialog final : public QDialog
{
	Q_OBJECT

public:
	WadImportDialog(
		const QImage& sourceImage,
		const QString& sourceFileName,
		bool replaceMode,
		const QString& fixedName,
		bool allowBatchOptions,
		QWidget* parent = nullptr);

	std::string GetTextureName() const;

	WadTextureImportOptions GetOptions() const;

	WadImportConflictMode GetConflictMode() const;

	bool ShouldApplyToAll() const;

	const WadTextureImportResult& GetResult() const { return _result; }

	bool IsReplaceMode() const { return _replaceMode; }

	void accept() override;

private slots:
	void UpdatePreview();

private:
	QImage _sourceImage;
	QString _sourceFileName;
	const bool _replaceMode;
	bool _updating = false;

	QLineEdit* _nameEdit = nullptr;
	QCheckBox* _maskedCheck = nullptr;
	QCheckBox* _resizeCheck = nullptr;
	QSpinBox* _maxDimensionSpin = nullptr;
	QComboBox* _quantizationCombo = nullptr;
	QCheckBox* _ditherCheck = nullptr;
	QComboBox* _conflictCombo = nullptr;
	QCheckBox* _applyToAllCheck = nullptr;
	QLabel* _originalPreview = nullptr;
	QLabel* _convertedPreview = nullptr;
	QLabel* _infoLabel = nullptr;
	QDialogButtonBox* _buttonBox = nullptr;

	WadTextureImportResult _result;
};
}
