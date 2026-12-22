#include <filesystem>
#include <utility>

#include <QMessageBox>
#include <QUndoCommand>

#include "application/AssetIO.hpp"
#include "application/AssetManager.hpp"
#include "formats/spr/SpriteIO.hpp"
#include "plugins/halflife/spr/SpriteAsset.hpp"
#include "plugins/halflife/spr/SpriteAssetProvider.hpp"
#include "plugins/halflife/spr/ui/SpriteEditWidget.hpp"
#include "ui/MainWindow.hpp"
#include "utility/IOUtils.hpp"

namespace spr
{
namespace
{
class SpriteDocumentChangeCommand final : public QUndoCommand
{
public:
	SpriteDocumentChangeCommand(SpriteAsset* asset, const QString& text, SpriteDocument&& oldDocument, SpriteDocument&& newDocument)
		: _asset(asset)
		, _oldDocument(std::move(oldDocument))
		, _newDocument(std::move(newDocument))
	{
		setText(text);
	}

	void undo() override
	{
		_asset->GetDocument() = _oldDocument;
		_asset->NotifyDocumentChanged();
	}

	void redo() override
	{
		_asset->GetDocument() = _newDocument;
		_asset->NotifyDocumentChanged();
	}

private:
	SpriteAsset* const _asset;
	SpriteDocument _oldDocument;
	SpriteDocument _newDocument;
};
}

SpriteAsset::SpriteAsset(QString&& fileName, AssetManager* application, SpriteAssetProvider* provider, SpriteDocument&& document)
	: Asset(std::move(fileName))
	, _application(application)
	, _provider(provider)
	, _document(std::move(document))
{
}

SpriteAsset::~SpriteAsset() = default;

QWidget* SpriteAsset::GetEditWidget()
{
	return _provider->GetEditWidget();
}

void SpriteAsset::Save()
{
	const auto filePath = std::filesystem::u8path(GetFileName().toStdString());
	SaveSpriteDocument(filePath, _document);
	GetUndoStack()->setClean();
}

bool SpriteAsset::TryRefresh()
{
	try
	{
		const auto filePathString = GetFileName().toStdString();
		FilePtr file{utf8_exclusive_read_fopen(filePathString.c_str(), true)};

		if (!file)
		{
			throw AssetException("Could not open asset: file no longer exists or is currently opened by another program");
		}

		auto newDocument = LoadSpriteDocument(std::filesystem::u8path(filePathString), file.get());

		_document = std::move(newDocument);
		GetUndoStack()->clear();
		emit DocumentChanged();

		return true;
	}
	catch (const AssetException& e)
	{
		QMessageBox::critical(nullptr, "Error",
			QString{"An error occurred while reloading the sprite \"%1\":\n%2"}.arg(GetFileName()).arg(e.what()));
		return false;
	}
}

void SpriteAsset::ApplyDocumentChange(const QString& text, SpriteDocument&& newDocument)
{
	SpriteDocument oldDocument = _document;
	AddUndoCommand(new SpriteDocumentChangeCommand(this, text, std::move(oldDocument), std::move(newDocument)));
}

void SpriteAsset::NotifyDocumentChanged()
{
	emit DocumentChanged();
}
}
