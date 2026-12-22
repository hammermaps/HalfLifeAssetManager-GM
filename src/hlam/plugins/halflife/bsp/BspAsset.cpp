#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "application/AssetManager.hpp"
#include "utility/IOUtils.hpp"

#include "plugins/halflife/bsp/BspAsset.hpp"
#include "plugins/halflife/bsp/BspAssetProvider.hpp"

namespace bsp
{
namespace
{
QString ToQString(const std::string& text)
{
	return QString::fromStdString(text);
}
}

BspAsset::BspAsset(QString&& fileName, AssetManager* application, BspAssetProvider* provider, BspFile&& file)
	: Asset{std::move(fileName)}
	, _application{application}
	, _provider{provider}
	, _file{std::move(file)}
{
}

BspAsset::~BspAsset() = default;

QWidget* BspAsset::GetEditWidget()
{
	if (!_editWidget)
	{
		_editWidget = new BspInfoWidget{this};
	}

	return _editWidget;
}

bool BspAsset::TryRefresh()
{
	std::unique_ptr<FILE, decltype(&::fclose)> file{
		utf8_exclusive_read_fopen(GetFileName().toStdString().c_str(), true), &::fclose};

	if (!file)
	{
		return false;
	}

	try
	{
		_file = LoadBspFile(GetFileName().toStdString(), file.get());
	}
	catch (const std::exception&)
	{
		return false;
	}

	if (auto* widget = qobject_cast<BspInfoWidget*>(_editWidget); widget)
	{
		widget->Refresh();
	}

	return true;
}

BspInfoWidget::BspInfoWidget(BspAsset* asset, QWidget* parent)
	: QWidget{parent}
	, _asset{asset}
{
	_tabs = new QTabWidget{this};

	{
		auto* page = new QWidget{_tabs};

		_summaryLabel = new QLabel{page};
		_summaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
		_summaryLabel->setWordWrap(true);

		_lumpTable = new QTableWidget{page};
		_lumpTable->setColumnCount(4);
		_lumpTable->setHorizontalHeaderLabels(
			{QStringLiteral("Lump"), QStringLiteral("Offset"), QStringLiteral("Size"), QStringLiteral("Entries")});
		_lumpTable->verticalHeader()->setVisible(false);
		_lumpTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_lumpTable->setSelectionBehavior(QAbstractItemView::SelectRows);

		_warningList = new QListWidget{page};

		auto* layout = new QVBoxLayout{page};
		layout->addWidget(_summaryLabel);
		layout->addWidget(_lumpTable, 1);

		auto* warningsLabel = new QLabel{QStringLiteral("Warnings"), page};
		layout->addWidget(warningsLabel);
		layout->addWidget(_warningList, 1);

		_tabs->addTab(page, QStringLiteral("Overview"));
	}

	{
		_entityTree = new QTreeWidget{_tabs};
		_entityTree->setColumnCount(2);
		_entityTree->setHeaderLabels({QStringLiteral("Key"), QStringLiteral("Value")});
		_entityTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_entityTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);

		_tabs->addTab(_entityTree, QStringLiteral("Entities"));
	}

	{
		auto* page = new QWidget{_tabs};

		_textureTable = new QTableWidget{page};
		_textureTable->setColumnCount(4);
		_textureTable->setHorizontalHeaderLabels(
			{QStringLiteral("Name"), QStringLiteral("Size"), QStringLiteral("Mips"), QStringLiteral("Masked")});
		_textureTable->verticalHeader()->setVisible(false);
		_textureTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_textureTable->setSelectionBehavior(QAbstractItemView::SelectRows);

		auto* note = new QLabel{QStringLiteral(
			"Textures are stored as 8-bit mip data without a palette. Decompiling the map "
			"(Tools > Half-Life Map > Decompile Map...) writes the embedded textures to a "
			"separate _generated.wad."), page};
		note->setWordWrap(true);

		auto* layout = new QVBoxLayout{page};
		layout->addWidget(_textureTable, 1);
		layout->addWidget(note);

		_tabs->addTab(page, QStringLiteral("Textures"));
	}

	auto* layout = new QVBoxLayout{this};
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(_tabs);

	Refresh();
}

BspInfoWidget::~BspInfoWidget() = default;

void BspInfoWidget::Refresh()
{
	PopulateOverview();
	PopulateEntities();
	PopulateTextures();
}

void BspInfoWidget::PopulateOverview()
{
	const auto& file = _asset->GetFile();

	_summaryLabel->setText(QString{
		"Version: %1%2\n"
		"Entities: %3    Textures: %4    Models: %5\n"
		"Faces: %6    Nodes: %7    Leaves: %8    Clip nodes: %9\n"
		"Planes: %10    Vertices: %11    Edges: %12    Surf edges: %13"}
		.arg(file.Version)
		.arg(file.IsAlphaVersion() ? QStringLiteral(" (Half-Life Alpha)") : QString{})
		.arg(file.Entities.size())
		.arg(file.Textures.size())
		.arg(file.Models.size())
		.arg(file.FaceCount)
		.arg(file.NodeCount)
		.arg(file.LeafCount)
		.arg(file.ClipNodeCount)
		.arg(file.PlaneCount)
		.arg(file.VertexCount)
		.arg(file.EdgeCount)
		.arg(file.SurfEdgeCount));

	_lumpTable->setRowCount(HeaderLumpCount);

	for (int i = 0; i < HeaderLumpCount; ++i)
	{
		const auto index = static_cast<LumpIndex>(i);
		const auto& lump = file.Lumps[static_cast<std::size_t>(i)];

		QString entries;

		switch (index)
		{
		case LumpIndex::Entities: entries = QString::number(file.Entities.size()); break;
		case LumpIndex::Planes: entries = QString::number(file.PlaneCount); break;
		case LumpIndex::Textures: entries = QString::number(file.Textures.size()); break;
		case LumpIndex::Vertexes: entries = QString::number(file.VertexCount); break;
		case LumpIndex::Nodes: entries = QString::number(file.NodeCount); break;
		case LumpIndex::TexInfo: entries = QString::number(file.TexInfoCount); break;
		case LumpIndex::Faces: entries = QString::number(file.FaceCount); break;
		case LumpIndex::ClipNodes: entries = QString::number(file.ClipNodeCount); break;
		case LumpIndex::Leaves: entries = QString::number(file.LeafCount); break;
		case LumpIndex::MarkSurfaces: entries = QString::number(file.MarkSurfaceCount); break;
		case LumpIndex::Edges: entries = QString::number(file.EdgeCount); break;
		case LumpIndex::SurfEdges: entries = QString::number(file.SurfEdgeCount); break;
		case LumpIndex::Models: entries = QString::number(file.Models.size()); break;
		default: break;
		}

		_lumpTable->setItem(i, 0, new QTableWidgetItem{GetLumpDisplayName(index)});
		_lumpTable->setItem(i, 1, new QTableWidgetItem{QString::number(lump.FileOffset)});
		_lumpTable->setItem(i, 2, new QTableWidgetItem{QString::number(lump.FileLength)});
		_lumpTable->setItem(i, 3, new QTableWidgetItem{entries});
	}

	_lumpTable->resizeColumnsToContents();

	_warningList->clear();

	for (const auto& warning : file.Warnings)
	{
		_warningList->addItem(ToQString(warning));
	}

	if (file.Warnings.empty())
	{
		_warningList->addItem(QStringLiteral("No problems found."));
	}
}

void BspInfoWidget::PopulateEntities()
{
	const auto& file = _asset->GetFile();

	_entityTree->clear();

	int index = 0;

	for (const auto& entity : file.Entities)
	{
		const auto className = entity.GetClassName();

		auto* item = new QTreeWidgetItem{_entityTree};

		item->setText(0, QString{"%1: %2"}.arg(index).arg(
			className.empty() ? QStringLiteral("<no classname>") : ToQString(std::string{className})));
		item->setText(1, QString{"%1 keys"}.arg(entity.KeyValues.size()));

		for (const auto& [key, value] : entity.KeyValues)
		{
			auto* child = new QTreeWidgetItem{item};

			child->setText(0, ToQString(key));
			child->setText(1, ToQString(value));
		}

		++index;
	}

	if (file.Entities.empty())
	{
		new QTreeWidgetItem{_entityTree, {QStringLiteral("The map has no entities")}};
	}
}

void BspInfoWidget::PopulateTextures()
{
	const auto& file = _asset->GetFile();

	_textureTable->setRowCount(static_cast<int>(file.Textures.size()));

	for (int i = 0; i < static_cast<int>(file.Textures.size()); ++i)
	{
		const auto& texture = file.Textures[static_cast<std::size_t>(i)];

		_textureTable->setItem(i, 0, new QTableWidgetItem{
			texture.HasData() ? ToQString(texture.Name) : QString{"<unused slot %1>"}.arg(i)});
		_textureTable->setItem(i, 1, new QTableWidgetItem{
			texture.HasData() ? QString{"%1 x %2"}.arg(texture.Width).arg(texture.Height) : QString{}});
		_textureTable->setItem(i, 2, new QTableWidgetItem{
			texture.HasData() ? QString::number(texture.MipCount) : QString{}});
		_textureTable->setItem(i, 3, new QTableWidgetItem{
			texture.IsMasked() ? QStringLiteral("yes") : QString{}});
	}

	_textureTable->resizeColumnsToContents();
}
}
