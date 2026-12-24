#include "application/AssetManager.hpp"
#include "application/Assets.hpp"

#include "plugins/halflife/HalfLifeAssetManagerPlugin.hpp"
#include "plugins/halflife/studiomodel/StudioModelAsset.hpp"
#include "plugins/halflife/studiomodel/StudioModelColors.hpp"

#include "plugins/halflife/studiomodel/options/OptionsPageStudioModel.hpp"
#include "plugins/halflife/studiomodel/settings/StudioModelSettings.hpp"

#include "plugins/halflife/bsp/BspAssetProvider.hpp"
#include "plugins/halflife/bsp/MapDecompilerSettings.hpp"

#include "plugins/halflife/studiomodel/ModelToolSettings.hpp"
#include "plugins/halflife/studiomodel/options/OptionsPageModelTools.hpp"
#include "plugins/halflife/bsp/options/OptionsPageMapDecompiler.hpp"

#include "plugins/halflife/pak/PakAssetProvider.hpp"
#include "plugins/halflife/spr/SpriteAssetProvider.hpp"
#include "plugins/halflife/wad/WadAssetProvider.hpp"

#include "settings/ApplicationSettings.hpp"
#include "settings/ColorSettings.hpp"
#include "settings/ExternalProgramSettings.hpp"

#include "ui/options/OptionsPageRegistry.hpp"

using namespace studiomodel;

bool HalfLifeAssetManagerPlugin::Initialize(AssetManager* application)
{
	auto settings = application->GetApplicationSettings();
	settings->GetExternalPrograms()->AddProgram(CrowbarFileNameKey, "Crowbar (De)compiler");
	settings->GetExternalPrograms()->AddProgram(XashModelViewerFileNameKey, "Xash Model Viewer");

	auto colorSettings = settings->GetColorSettings();

	colorSettings->Add(GroundColor, RGBA8888ToVector(216, 216, 175, 178));
	colorSettings->Add(BackgroundColor, RGB888ToVector(63, 127, 127));
	colorSettings->Add(CrosshairColor, RGB888ToVector(255, 0, 0));
	colorSettings->Add(SkyLightColor, RGB888ToVector(255, 255, 255));
	colorSettings->Add(WireframeColor, RGB888ToVector(255, 0, 0));
	colorSettings->Add(HitboxEdgeColor, RGBA8888ToVector(255, 0, 0, 128));
	colorSettings->Add(HitboxFaceColor, RGBA8888ToVector(128, 0, 0, 0));
	colorSettings->Add(SingleHitboxEdgeColor, RGBA8888ToVector(0, 255, 0, 128));
	colorSettings->Add(SingleHitboxFaceColor, RGBA8888ToVector(0, 128, 0, 128));

	const auto studioModelSettings{std::make_shared<StudioModelSettings>(settings->GetSettings())};

	settings->RegisterSettings(studioModelSettings.get());

	// Created before the provider so it can be handed to it.
	const auto modelToolSettings = std::make_shared<ModelToolSettings>(settings->GetSettings());

	settings->RegisterSettings(modelToolSettings.get());

	auto studioModelAssetProvider = std::make_unique<StudioModelAssetProvider>(
		application, studioModelSettings, modelToolSettings);

	// Captured before the provider is moved into the registry; the BSP viewer renders through it.
	auto* studioModelRenderer = studioModelAssetProvider->GetStudioModelRenderer();
	auto studioModelImportProvider = std::make_unique<StudioModelDolImportProvider>(
		application, studioModelAssetProvider.get());

	application->GetAssetProviderRegistry()->AddProvider(std::move(studioModelAssetProvider));
	application->GetAssetProviderRegistry()->AddProvider(std::move(studioModelImportProvider));

	application->GetAssetProviderRegistry()->AddProvider(std::make_unique<wad::WadAssetProvider>(application));
	application->GetAssetProviderRegistry()->AddProvider(std::make_unique<spr::SpriteAssetProvider>(application));
	application->GetAssetProviderRegistry()->AddProvider(std::make_unique<pak::PakAssetProvider>(application));

	// The map decompiler is a separate program with its own settings; it is exposed only
	// through the Half-Life Map provider so there is a single Tools entry for it.
	const auto mapDecompilerSettings = std::make_shared<MapDecompilerSettings>(settings->GetSettings());

	settings->RegisterSettings(mapDecompilerSettings.get());

	application->GetOptionsPageRegistry()->AddPage(
		std::make_unique<OptionsPageMapDecompiler>(mapDecompilerSettings));

	// BSP files are opened read-only for inspection; this provider also owns the
	// "Decompile Map..." actions because they act on BSP files.
	application->GetAssetProviderRegistry()->AddProvider(
		std::make_unique<bsp::BspAssetProvider>(application, mapDecompilerSettings,
			studioModelRenderer, studioModelSettings.get()));

	application->GetOptionsPageRegistry()->AddPage(std::make_unique<OptionsPageStudioModel>(studioModelSettings));
	application->GetOptionsPageRegistry()->AddPage(std::make_unique<OptionsPageModelTools>(modelToolSettings));

	return true;
}

void HalfLifeAssetManagerPlugin::Shutdown()
{
}
