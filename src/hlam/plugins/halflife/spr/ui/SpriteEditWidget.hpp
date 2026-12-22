#pragma once

#include <cstddef>
#include <functional>
#include <vector>

#include <QImage>
#include <QStringList>
#include <QMetaObject>
#include <QWidget>

#include "formats/spr/SpriteConversion.hpp"
#include "formats/spr/SpriteDocument.hpp"

class AssetManager;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QDragEnterEvent;
class QDropEvent;
class QKeyEvent;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QTimer;
class QTreeWidget;

namespace spr
{
class SpriteAsset;
class SpriteAssetProvider;

class SpriteEditWidget final : public QWidget
{
	Q_OBJECT

public:
	explicit SpriteEditWidget(AssetManager* application, SpriteAssetProvider* provider);
	~SpriteEditWidget();

	void SetAsset(SpriteAsset* asset);

	SpriteNewDocumentResult CreateSpriteFromImages(
		const std::vector<QImage>& images, const SpriteImportMetadata* metadata = nullptr,
		const QStringList& fileNames = {});

	void ImportImages();
	void ImportFolder();
	void ExportSelectedFrames();
	void ExportAllFrames();

protected:
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;

private slots:
	void OnDocumentChanged();
	void OnTreeSelectionChanged();
	void OnMetadataComboChanged();
	void OnMetadataSpinChanged();
	void OnOriginEdited();
	void OnDurationEdited();
	void OnPlayTimer();
	void OnPlayClicked();
	void OnFrameSliderChanged(int value);

	void OnReplaceFrame();
	void OnDuplicateFrame();
	void OnDeleteFrames();
	void OnMoveUp();
	void OnMoveDown();
	void OnMakeGroup();
	void OnSplitGroup();
	void OnCenterOrigins();
	void OnCenterHorizontally();
	void OnCenterVertically();
	void OnApplyOriginToAll();
	void OnRecomputeBounds();

private:
	struct FrameRef
	{
		std::size_t Entry = 0;
		std::size_t Frame = 0;

		bool operator==(const FrameRef& other) const
		{
			return Entry == other.Entry && Frame == other.Frame;
		}
	};

	struct PlaybackItem
	{
		FrameRef Ref;
		float Duration = 0.1f;
	};

	void RebuildTree();
	std::vector<FrameRef> FlattenFrames() const;
	bool IsValidRef(const FrameRef& ref) const;
	SpriteFrame* ResolveFrame(SpriteDocument& document, const FrameRef& ref) const;
	const SpriteFrame* ResolveFrame(const SpriteDocument& document, const FrameRef& ref) const;
	FrameRef GetPrimarySelectedFrame() const;
	std::vector<FrameRef> GetSelectedFrames(bool groupHeaderExpands = true) const;
	std::vector<std::pair<int, int>> GetSelectedKeys() const;
	void RestoreSelectedKeys(const std::vector<std::pair<int, int>>& keys);
	void SelectFrame(const FrameRef& ref);

	void ModifyDocument(const QString& text, const std::function<void(SpriteDocument&)>& mutator);
	void RefreshMetadata();
	void RefreshFrameProperties();
	void RefreshPalette();
	void RefreshPreview();
	void UpdateActions();
	void RebuildPlayback();
	void UpdateFrameSlider();
	void StopPlayback();
	void ImportFiles(const QStringList& files, const SpriteImportMetadata* metadata);
	void ReplaceFrameWithImage(const QString& fileName);
	void ExportFrameRefs(const std::vector<FrameRef>& refs);

	AssetManager* const _application;
	SpriteAssetProvider* const _provider;
	SpriteAsset* _asset = nullptr;
	QMetaObject::Connection _documentConnection;

	QTreeWidget* _tree = nullptr;
	QLabel* _infoLabel = nullptr;
	QLabel* _previewLabel = nullptr;
	QLabel* _previewInfoLabel = nullptr;
	QLabel* _palettePreviewLabel = nullptr;

	QPushButton* _importButton = nullptr;
	QPushButton* _importFolderButton = nullptr;
	QPushButton* _replaceButton = nullptr;
	QPushButton* _duplicateButton = nullptr;
	QPushButton* _deleteButton = nullptr;
	QPushButton* _moveUpButton = nullptr;
	QPushButton* _moveDownButton = nullptr;
	QPushButton* _makeGroupButton = nullptr;
	QPushButton* _splitGroupButton = nullptr;
	QPushButton* _exportSelectedButton = nullptr;
	QPushButton* _exportAllButton = nullptr;

	QPushButton* _playButton = nullptr;
	QSlider* _frameSlider = nullptr;
	QLabel* _frameLabel = nullptr;
	QDoubleSpinBox* _speedSpin = nullptr;
	QCheckBox* _approximateBlendCheck = nullptr;

	QComboBox* _typeCombo = nullptr;
	QComboBox* _formatCombo = nullptr;
	QComboBox* _syncCombo = nullptr;
	QDoubleSpinBox* _radiusSpin = nullptr;
	QSpinBox* _maxWidthSpin = nullptr;
	QSpinBox* _maxHeightSpin = nullptr;
	QDoubleSpinBox* _beamSpin = nullptr;
	QPushButton* _recomputeButton = nullptr;

	QSpinBox* _originXSpin = nullptr;
	QSpinBox* _originYSpin = nullptr;
	QDoubleSpinBox* _durationSpin = nullptr;
	QPushButton* _centerButton = nullptr;
	QPushButton* _centerHButton = nullptr;
	QPushButton* _centerVButton = nullptr;
	QPushButton* _applyOriginAllButton = nullptr;

	QTimer* _playTimer = nullptr;
	bool _playing = false;
	bool _updatingUi = false;
	std::size_t _playIndex = 0;
	float _playElapsed = 0.0f;
	FrameRef _previewRef;
	std::vector<PlaybackItem> _playback;
};
}
