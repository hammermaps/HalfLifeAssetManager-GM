target_sources(HLAM
	PRIVATE
		BspAsset.cpp
		BspAsset.hpp
		BspAssetProvider.cpp
		BspAssetProvider.hpp
		MapDecompilerDialog.cpp
		MapDecompilerDialog.hpp
		MapDecompilerJob.cpp
		MapDecompilerJob.hpp
		MapDecompilerOptions.hpp
		MapDecompilerProgram.cpp
		MapDecompilerProgram.hpp
		MapDecompilerSettings.cpp
		MapDecompilerSettings.hpp)

add_subdirectory(options)
