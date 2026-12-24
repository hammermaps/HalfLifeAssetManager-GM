#pragma once

#include <cstddef>
#include <functional>
#include <vector>

#include <QMetaObject>
#include <QStringList>
#include <QWidget>

#include "formats/pak/PakArchive.hpp"

class AssetManager;
class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

namespace pak
{
class PakAsset;
class PakAssetProvider;

class PakEditWidget final : public QWidget
{
	Q_OBJECT

public:
	explicit PakEditWidget(AssetManager* application, PakAssetProvider* provider);
	~PakEditWidget();

	void SetAsset(PakAsset* asset);

	void ImportFiles();
	void ImportFolder();
	void ExtractSelected();
	void ExtractAll();
	void ReplaceSelected();
	void RenameSelected();
	void MoveSelected();
	void DeleteSelected();
	void OpenSelected();
	void ToggleMountCurrentArchive();
	void ManageMountedArchives();

protected:
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;

private slots:
	void OnArchiveChanged();
	void OnSelectionChanged();
	void OnFilterChanged();
	void OnCompressionChanged();

private:
	void RebuildTree();
	void RefreshDetails();
	void RefreshPreview();
	void UpdateActions();
	void UpdateMountUi();
	void ModifyArchive(const QString& text, const std::function<void(PakArchive&)>& mutator);
	std::vector<std::size_t> GetSelectedEntryIndices(bool includeFolderChildren = true) const;
	std::size_t GetPrimaryEntryIndex() const;
	void ImportPaths(const QStringList& paths, const QString& root, const QString& baseDirectory);
	void ImportPathsInteractive(const QStringList& paths, const QString& baseDirectory, const QString& suggestedRoot);
	bool ImportOneFile(PakArchive& archive, const QString& filePath, const QString& archivePath, bool& cancelled);
	QString MakeUniqueArchivePath(const PakArchive& archive, const QString& desired) const;
	bool ExtractIndices(const std::vector<std::size_t>& indices);
	bool ExtractOneEntry(const PakEntry& entry, const QString& destination, bool& cancelAll);
	QStringList CollectFolderFiles(const QString& folder) const;

	AssetManager* const _application;
	PakAssetProvider* const _provider;
	PakAsset* _asset = nullptr;
	QMetaObject::Connection _archiveConnection;

	QLineEdit* _filterEdit = nullptr;
	QComboBox* _typeFilterCombo = nullptr;
	QSpinBox* _minSizeSpin = nullptr;
	QComboBox* _sortCombo = nullptr;
	QTreeWidget* _tree = nullptr;
	QLabel* _archiveInfoLabel = nullptr;
	QCheckBox* _compressCheck = nullptr;
	QComboBox* _compressMethodCombo = nullptr;

	QPushButton* _importFilesButton = nullptr;
	QPushButton* _importFolderButton = nullptr;
	QPushButton* _extractSelectedButton = nullptr;
	QPushButton* _extractAllButton = nullptr;
	QPushButton* _replaceButton = nullptr;
	QPushButton* _renameButton = nullptr;
	QPushButton* _moveButton = nullptr;
	QPushButton* _deleteButton = nullptr;
	QPushButton* _openButton = nullptr;
	QPushButton* _mountButton = nullptr;
	QPushButton* _manageMountsButton = nullptr;
	QLabel* _mountStatusLabel = nullptr;

	QLabel* _detailsLabel = nullptr;
	QLabel* _previewImageLabel = nullptr;
	QPlainTextEdit* _previewTextEdit = nullptr;

	bool _updatingUi = false;
};
}
