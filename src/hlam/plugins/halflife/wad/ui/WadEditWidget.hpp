#pragma once

#include <string>
#include <vector>

#include <QMetaObject>
#include <QWidget>

class AssetManager;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace wad
{
class WadAsset;
class WadAssetProvider;

class WadEditWidget final : public QWidget
{
	Q_OBJECT

public:
	explicit WadEditWidget(AssetManager* application, WadAssetProvider* provider);
	~WadEditWidget();

	void SetAsset(WadAsset* asset);

	void ImportImages();
	void ImportFolder();

	void ExportSelectedTextures();
	void ExportAllTextures();

protected:
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;

private slots:
	void OnArchiveChanged();
	void OnSelectionChanged();
	void OnMipLevelChanged(int index);
	void OnFilterChanged();
	void OnSortChanged();

	void OnRename();
	void OnDuplicate();
	void OnDelete();
	void OnReplace();
	void OnEditPalette();
	void OnRegenerateMipmaps();

private:
	void RebuildList();
	void RefreshDetails();
	void RefreshWarnings();
	void UpdateActions();
	void UpdatePreviewPixmap(int mipLevel);
	void ImportFiles(const QStringList& files);
	void ExportLumps(const std::vector<int>& indices);

	int GetCurrentLumpIndex() const;
	std::vector<int> GetSelectedLumpIndices() const;
	void SelectLumpByName(const std::string& name);

	AssetManager* const _application;
	WadAssetProvider* const _provider;
	WadAsset* _asset = nullptr;
	QMetaObject::Connection _archiveConnection;

	QLineEdit* _filterEdit = nullptr;
	QComboBox* _sortCombo = nullptr;
	QListWidget* _list = nullptr;
	QLabel* _warningsLabel = nullptr;

	QLabel* _infoLabel = nullptr;
	QComboBox* _mipCombo = nullptr;
	QLabel* _previewLabel = nullptr;
	QPushButton* _paletteButton = nullptr;
	QPushButton* _mipButton = nullptr;
	QLabel* _palettePreviewLabel = nullptr;

	QPushButton* _importButton = nullptr;
	QPushButton* _importFolderButton = nullptr;
	QPushButton* _exportSelectedButton = nullptr;
	QPushButton* _exportAllButton = nullptr;
	QPushButton* _renameButton = nullptr;
	QPushButton* _replaceButton = nullptr;
	QPushButton* _duplicateButton = nullptr;
	QPushButton* _deleteButton = nullptr;

	int _lastPreviewLumpIndex = -1;
	int _lastPreviewMipLevel = 0;
};
}
