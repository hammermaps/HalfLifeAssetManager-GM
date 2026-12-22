#pragma once

#include <vector>

#include <QDialog>
#include <QStringList>
#include <QImage>

#include "formats/spr/SpriteConversion.hpp"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;

namespace spr
{
class SpriteImportDialog final : public QDialog
{
	Q_OBJECT

public:
	SpriteImportDialog(
		const SpriteDocument* existingDocument,
		const std::vector<QImage>& images,
		const SpriteImportMetadata* metadata,
		QWidget* parent = nullptr,
		const QStringList& fileNames = {});

	const SpriteImportOptions& GetOptions() const { return _options; }
	const std::vector<QImage>& GetImages() const { return _orderedImages; }

private slots:
	void OnOptionChanged();
	void OnMoveUp();
	void OnMoveDown();

private:
	void RefreshPreview();
	void UpdateFormatNote();
	void RebuildOrderList();
	void UpdateOrderButtons();

	const SpriteDocument* const _existingDocument;
	const SpriteImportMetadata* const _metadata;
	std::vector<QImage> _orderedImages;
	QStringList _fileNames;

	SpriteImportOptions _options;

	QLabel* _previewLabel = nullptr;
	QLabel* _noteLabel = nullptr;
	QLabel* _resultInfoLabel = nullptr;
	QLabel* _palettePreviewLabel = nullptr;
	QListWidget* _orderList = nullptr;
	QPushButton* _upButton = nullptr;
	QPushButton* _downButton = nullptr;

	QComboBox* _formatCombo = nullptr;
	QComboBox* _orientationCombo = nullptr;
	QComboBox* _syncCombo = nullptr;
	QComboBox* _quantizationCombo = nullptr;
	QCheckBox* _ditherCheck = nullptr;
	QSpinBox* _alphaThresholdSpin = nullptr;

	QCheckBox* _resizeCheck = nullptr;
	QSpinBox* _maxDimensionSpin = nullptr;
	QCheckBox* _fitCanvasCheck = nullptr;
	QCheckBox* _centeredOriginsCheck = nullptr;
	QCheckBox* _oneGroupCheck = nullptr;
	QDoubleSpinBox* _groupIntervalSpin = nullptr;
};
}
