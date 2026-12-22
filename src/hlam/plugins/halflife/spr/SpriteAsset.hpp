#pragma once

#include <QWidget>

#include "application/AssetIO.hpp"
#include "application/Assets.hpp"

#include "formats/spr/SpriteDocument.hpp"

#include "plugins/halflife/spr/SpriteAssetProvider.hpp"

class AssetManager;

namespace spr
{
class SpriteAsset final : public Asset
{
	Q_OBJECT

	friend class SpriteAssetProvider;

public:
	SpriteAsset(QString&& fileName, AssetManager* application, SpriteAssetProvider* provider, SpriteDocument&& document);

	~SpriteAsset();

	SpriteAsset(const SpriteAsset&) = delete;
	SpriteAsset& operator=(const SpriteAsset&) = delete;

	SpriteAssetProvider* GetProvider() const override { return _provider; }

	QWidget* GetEditWidget() override;

	void Save() override;

	bool TryRefresh() override;

	bool CanTakeScreenshot() const override { return false; }

	void TakeScreenshot() override {}

	SpriteDocument& GetDocument() { return _document; }

	const SpriteDocument& GetDocument() const { return _document; }

	AssetManager* GetApplication() const { return _application; }

	void AddUndoCommand(QUndoCommand* command)
	{
		GetUndoStack()->push(command);
	}

	void ApplyDocumentChange(const QString& text, SpriteDocument&& newDocument);

	void NotifyDocumentChanged();

signals:
	void DocumentChanged();

private:
	AssetManager* const _application;
	SpriteAssetProvider* const _provider;
	SpriteDocument _document;
};
}
