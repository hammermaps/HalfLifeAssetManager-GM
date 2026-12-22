#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "application/AssetIO.hpp"

#include "formats/studiomodel/StudioModelUtils.hpp"

#include "utility/Platform.hpp"
#include "utility/StringUtils.hpp"

namespace studiomdl
{
namespace
{
template<typename T>
static void ValidateMemoryAddress(const StudioPtr<T>& ptr, const void* address)
{
	if (address < ptr.get() || address > (reinterpret_cast<const std::byte*>(ptr.get()) + ptr.SizeInBytes))
	{
		throw AssetException("Invalid file offset in model");
	}
}

static std::vector<std::byte> ConvertIKErrorDataToEditable(const StudioModel& studioModel, int offset, int numFrames);

std::vector<std::unique_ptr<StudioBoneController>> ConvertBoneControllersToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioBoneController>> result;

	result.reserve(header->numbonecontrollers);

	for (int i = 0; i < header->numbonecontrollers; ++i)
	{
		auto source = header->GetBoneController(i);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioBoneController controller
		{
			source->type,
			source->start,
			source->end,
			source->rest,
			source->index,
			i
		};

		result.push_back(std::make_unique<StudioBoneController>(controller));
	}

	return result;
}

std::vector<std::unique_ptr<StudioBone>> ConvertBonesToEditable(
	const StudioModel& studioModel, std::vector<std::unique_ptr<StudioBoneController>>& boneControllers)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioBone>> result;

	result.reserve(header->numbones);

	for (int i = 0; i < header->numbones; ++i)
	{
		auto source = header->GetBone(i);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		std::array<StudioBoneAxisData, STUDIO_NUM_COORDINATE_AXES> axisData{};

		for (int j = 0; j < axisData.size(); ++j)
		{
			auto& data = axisData[j];

			if (source->bonecontroller[j] != -1)
			{
				data.Controller = boneControllers[source->bonecontroller[j]].get();
			}

			data.Value = source->value[j];
			data.Scale = source->scale[j];
		}

		StudioBone bone
		{
			source->name,
			nullptr,
			source->flags,
			axisData,
			i
		};

		result.push_back(std::make_unique<StudioBone>(bone));
	}

	//Patch up parent bones
	for (int i = 0; i < header->numbones; ++i)
	{
		auto source = header->GetBone(i);

		if (source->parent != -1)
		{
			result[i]->Parent = result[source->parent].get();
		}
	}

	return result;
}

std::vector<std::unique_ptr<StudioHitbox>> ConvertHitboxesToEditable(
	const StudioModel& studioModel, std::vector<std::unique_ptr<StudioBone>>& bones)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioHitbox>> result;

	result.reserve(header->numhitboxes);

	for (int i = 0; i < header->numhitboxes; ++i)
	{
		auto source = header->GetHitBox(i);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioHitbox hitbox
		{
			bones[source->bone].get(),
			source->group,
			source->bbmin,
			source->bbmax
		};

		result.push_back(std::make_unique<StudioHitbox>(hitbox));
	}

	return result;
}

std::vector<std::unique_ptr<StudioSequenceGroup>> ConvertSequenceGroupsToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioSequenceGroup>> result;

	//Only copy the first group (main file)
	const int numseqgroups = 1; //header->numseqgroups;

	result.reserve(numseqgroups);

	for (int i = 0; i < numseqgroups; ++i)
	{
		auto source = header->GetSequenceGroup(i);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioSequenceGroup group
		{
			source->label
		};

		result.push_back(std::make_unique<StudioSequenceGroup>(std::move(group)));
	}

	return result;
}

std::vector<std::unique_ptr<StudioSequenceEvent>> ConvertEventsToEditable(
	const StudioModel& studioModel, int numEvents, int eventIndex)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioSequenceEvent>> result;

	if (numEvents < 0)
	{
		throw AssetException("Invalid sequence event count");
	}

	result.reserve(numEvents);

	for (int i = 0; i < numEvents; ++i)
	{
		if (eventIndex <= 0)
		{
			throw AssetException("Invalid sequence event offset");
		}

		auto source = reinterpret_cast<const mstudioevent_t*>(header->GetData() + eventIndex) + i;

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioSequenceEvent event
		{
			source->frame,
			source->event,
			source->type,
			source->options
		};

		result.push_back(std::make_unique<StudioSequenceEvent>(std::move(event)));
	}

	return result;
}

std::vector<StudioSequencePivot> ConvertPivotsToEditable(
	const StudioModel& studioModel, const mstudioseqdesc_t& sequence)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<StudioSequencePivot> result;

	result.reserve(sequence.numpivots);

	for (int i = 0; i < sequence.numpivots; ++i)
	{
		auto source = reinterpret_cast<const mstudiopivot_t*>(header->GetData() + sequence.pivotindex) + i;

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioSequencePivot pivot
		{
			source->org,
			source->start,
			source->end
		};

		result.push_back(pivot);
	}

	return result;
}

std::vector<std::vector<StudioAnimation>> ConvertAnimationBlendsToEditable(
	const StudioModel& studioModel, int seqGroupIndex, int animIndex, int numBlends, int numFrames)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::vector<StudioAnimation>> result;

	if (numBlends <= 0)
	{
		return result;
	}

	result.reserve(numBlends);

	mstudioanim_t* source = nullptr;

	if (seqGroupIndex == 0)
	{
		const auto seqGroup = header->GetSequenceGroup(0);
		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), seqGroup);
		source = reinterpret_cast<mstudioanim_t*>(header->GetData() + seqGroup->unused2 + animIndex);
	}
	else
	{
		source = reinterpret_cast<mstudioanim_t*>(
			reinterpret_cast<std::byte*>(studioModel.GetSeqGroupHeader(seqGroupIndex - 1)) + animIndex);
	}

	const auto validateSequenceAddress = [&](const void* address)
	{
		if (seqGroupIndex == 0)
		{
			ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), address);
		}
		else
		{
			ValidateMemoryAddress(studioModel.GetSeqGroupHeaderPtr(seqGroupIndex - 1), address);
		}
	};

	validateSequenceAddress(source);

	for (int i = 0; i < numBlends; ++i)
	{
		std::vector<StudioAnimation> animations;

		animations.reserve(header->numbones);

		for (int b = 0; b < header->numbones; ++b, ++source)
		{
			StudioAnimation animation;

			for (int j = 0; j < STUDIO_NUM_COORDINATE_AXES; ++j)
			{
				if (source->offset[j] != 0)
				{
					std::vector<mstudioanimvalue_t> values;

					auto valuesStart = reinterpret_cast<const mstudioanimvalue_t*>((reinterpret_cast<std::byte*>(source) + source->offset[j]));
					auto valuesEnd = valuesStart;

					validateSequenceAddress(valuesStart);

					//Determine number of values
					if (numFrames > 0)
					{
						for (int f = 0; f < numFrames;)
						{
							f += valuesEnd->num.total;

							valuesEnd += 1 + valuesEnd->num.valid;

							validateSequenceAddress(valuesEnd);
						}
					}
					else
					{
						//Just the first count entry
						++valuesEnd;
					}

					values.insert(values.end(), valuesStart, valuesEnd);

					animation.Data[j] = std::move(values);
				}
			}

			animations.push_back(std::move(animation));
		}

		result.push_back(std::move(animations));
	}

	return result;
}

std::vector<std::unique_ptr<StudioSequence>> ConvertSequencesToEditable(const StudioModel& studioModel, bool isXashModel)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioSequence>> result;

	result.reserve(header->numseq);

	for (int i = 0; i < header->numseq; ++i)
	{
		auto* sequenceSource = header->GetSequence(i);
		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), sequenceSource);

		if (isXashModel)
		{
			const auto source = reinterpret_cast<const mstudioseqdescx_t*>(header->GetSequences()) + i;
			ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

			if (source->seqgroup < 0 || (source->seqgroup != 0 && (source->seqgroup - 1) >= studioModel.GetSeqGroupCount()))
			{
				throw AssetException("Invalid seqgroup value");
			}

			auto events = ConvertEventsToEditable(studioModel, source->numevents, source->eventindex);

			std::vector<StudioSequenceEvent*> sortedEvents;
			sortedEvents.reserve(events.size());
			std::transform(events.begin(), events.end(), std::back_inserter(sortedEvents), [](const auto& event)
				{
					return event.get();
				}
			);
			SortEventsList(sortedEvents);

			StudioSequence sequence{};
			sequence.Label = source->label;
			sequence.FPS = source->fps;
			sequence.Flags = source->flags;
			sequence.Activity = source->activity;
			sequence.ActivityWeight = source->actweight;
			sequence.Events = std::move(events);
			sequence.SortedEvents = std::move(sortedEvents);
			sequence.NumFrames = source->numframes;
			sequence.MotionType = source->motiontype;
			sequence.MotionBone = 0;
			sequence.LinearMovement = source->linearmovement;
			sequence.BBMin = source->bbmin;
			sequence.BBMax = source->bbmax;
			sequence.AnimationBlends = ConvertAnimationBlendsToEditable(
				studioModel, source->seqgroup, source->animindex, source->numblends, source->numframes);
			sequence.BlendData = {{
				{source->blendtype[0], source->blendstart[0], source->blendend[0]},
				{source->blendtype[1], source->blendstart[1], source->blendend[1]}
			}};
			sequence.EntryNode = source->entrynode;
			sequence.ExitNode = source->exitnode;
			sequence.NodeFlags = source->nodeflags;
			sequence.NextSequence = 0;

			sequence.GroupSize = {source->groupsize[0], source->groupsize[1]};
			sequence.CyclePoseIndex = source->cycleposeindex;
			sequence.FadeInTime = source->fadeintime;
			sequence.FadeOutTime = source->fadeouttime;
			sequence.PoseKeyIndex = source->posekeyindex;

			if (source->weightlistindex > 0 && header->numbones > 0)
			{
				const auto weights = reinterpret_cast<const float*>(header->GetData() + source->weightlistindex);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), weights);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), weights + header->numbones);
				sequence.BoneWeights.assign(weights, weights + header->numbones);
			}

			if (source->numautolayers > 0)
			{
				if (source->numautolayers > 64 || source->autolayerindex <= 0)
				{
					throw AssetException("Invalid sequence autolayer data in model");
				}

				const auto layers = reinterpret_cast<const mstudioautolayer_t*>(header->GetData() + source->autolayerindex);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), layers);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), layers + source->numautolayers);

				sequence.AutoLayers.reserve(source->numautolayers);
				for (int layer = 0; layer < source->numautolayers; ++layer)
				{
					sequence.AutoLayers.push_back(StudioAutoLayer{
						layers[layer].iSequence,
						layers[layer].iPose,
						layers[layer].flags,
						layers[layer].start,
						layers[layer].peak,
						layers[layer].tail,
						layers[layer].end
					});
				}
			}

			if (source->numiklocks > 0)
			{
				if (source->numiklocks > 64 || source->iklockindex <= 0)
				{
					throw AssetException("Invalid sequence IK lock data in model");
				}

				const auto locks = reinterpret_cast<const mstudioiklock_t*>(header->GetData() + source->iklockindex);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), locks);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), locks + source->numiklocks);

				sequence.IKLocks.reserve(source->numiklocks);
				for (int lock = 0; lock < source->numiklocks; ++lock)
				{
					sequence.IKLocks.push_back(StudioIKLock{
						locks[lock].chain,
						locks[lock].flPosWeight,
						locks[lock].flLocalQWeight,
						locks[lock].flags
					});
				}
			}

			if (source->posekeyindex > 0 && (source->groupsize[0] > 0 || source->groupsize[1] > 0))
			{
				const int poseKeyCount = source->groupsize[0] + source->groupsize[1];
				const auto poseKeys = reinterpret_cast<const float*>(header->GetData() + source->posekeyindex);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), poseKeys);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), poseKeys + poseKeyCount);
				sequence.PoseKeys.assign(poseKeys, poseKeys + poseKeyCount);
			}

			if (source->keyvalueindex > 0)
			{
				const std::size_t start = static_cast<std::size_t>(source->keyvalueindex);
				const auto& headerPtr = studioModel.GetStudioHeaderPtr();

				if (start >= headerPtr.SizeInBytes)
				{
					throw AssetException("Invalid sequence key-value offset in model");
				}

				const std::size_t maxLength = std::min<std::size_t>(headerPtr.SizeInBytes - start, 65536);
				const auto* data = header->GetData() + start;
				std::size_t length = 0;

				while (length < maxLength && data[length] != std::byte{0})
				{
					++length;
				}

				if (length < maxLength)
				{
					++length; // include the null terminator
				}

				sequence.KeyValues.assign(data, data + length);
			}

			if (source->animdescindex > 0 && source->numblends > 0)
			{
				if (source->numblends > 64)
				{
					throw AssetException("Invalid sequence animation count in model");
				}

				const auto animDescs = reinterpret_cast<const mstudioanimdesc_t*>(header->GetData() + source->animdescindex);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), animDescs);
				ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), animDescs + source->numblends);

				sequence.AnimationDescs.reserve(source->numblends);
				for (int blend = 0; blend < source->numblends; ++blend)
				{
					StudioAnimationDesc desc{};
					desc.Label = animDescs[blend].label;
					desc.FPS = animDescs[blend].fps;
					desc.Flags = animDescs[blend].flags;
					desc.NumFrames = animDescs[blend].numframes;
					desc.NumMovements = animDescs[blend].nummovements;
					desc.NumIKRules = animDescs[blend].numikrules;

					if (animDescs[blend].nummovements > 0)
					{
						if (animDescs[blend].nummovements > 256 || animDescs[blend].movementindex <= 0)
						{
							throw AssetException("Invalid animation movement data in model");
						}

						const auto movements = reinterpret_cast<const mstudiomovement_t*>(
							header->GetData() + animDescs[blend].movementindex);
						ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), movements);
						ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), movements + animDescs[blend].nummovements);
						desc.Movements.assign(movements, movements + animDescs[blend].nummovements);
					}

					if (animDescs[blend].numikrules > 0)
					{
						if (animDescs[blend].numikrules > 64 || animDescs[blend].ikruleindex <= 0)
						{
							throw AssetException("Invalid animation IK rule data in model");
						}

						const auto rules = reinterpret_cast<const mstudioikrule_t*>(
							header->GetData() + animDescs[blend].ikruleindex);
						ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), rules);
						ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), rules + animDescs[blend].numikrules);

						desc.IKRules.reserve(animDescs[blend].numikrules);
						for (int rule = 0; rule < animDescs[blend].numikrules; ++rule)
						{
							StudioIKRule stored{};
							stored.Rule = rules[rule];
							stored.Rule.ikerrorindex = 0;

							if (rules[rule].ikerrorindex > 0)
							{
								stored.ErrorData = ConvertIKErrorDataToEditable(
									studioModel, rules[rule].ikerrorindex, animDescs[blend].numframes);
							}

							desc.IKRules.push_back(std::move(stored));
						}
					}

					sequence.AnimationDescs.push_back(std::move(desc));
				}
			}

			result.push_back(std::make_unique<StudioSequence>(std::move(sequence)));
			continue;
		}

		auto source = sequenceSource;

		if (source->seqgroup < 0 || (source->seqgroup != 0 && (source->seqgroup - 1) >= studioModel.GetSeqGroupCount()))
		{
			throw AssetException("Invalid seqgroup value");
		}

		auto events = ConvertEventsToEditable(studioModel, source->numevents, source->eventindex);

		std::vector<StudioSequenceEvent*> sortedEvents;

		sortedEvents.reserve(events.size());

		std::transform(events.begin(), events.end(), std::back_inserter(sortedEvents), [](const auto& event)
			{
				return event.get();
			}
		);

		SortEventsList(sortedEvents);

		StudioSequence sequence
		{
			source->label,
			source->fps,
			source->flags,
			source->activity,
			source->actweight,
			std::move(events),
			std::move(sortedEvents),
			source->numframes,
			ConvertPivotsToEditable(studioModel, *source),
			source->motiontype,
			source->motionbone,
			source->linearmovement,
			source->bbmin,
			source->bbmax,
			ConvertAnimationBlendsToEditable(studioModel, source->seqgroup, source->animindex, source->numblends, source->numframes),
			{
				{
					{
						source->blendtype[0],
						source->blendstart[0],
						source->blendend[0]
					},
					{
						source->blendtype[1],
						source->blendstart[1],
						source->blendend[1]
					}
				}
			},
			source->entrynode,
			source->exitnode,
			source->nodeflags,
			source->nextseq
		};

		result.push_back(std::make_unique<StudioSequence>(std::move(sequence)));
	}

	return result;
}

std::vector<std::unique_ptr<StudioAttachment>> ConvertAttachmentsToEditable(
	const StudioModel& studioModel, std::vector<std::unique_ptr<StudioBone>>& bones)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioAttachment>> result;

	result.reserve(header->numattachments);

	for (int i = 0; i < header->numattachments; ++i)
	{
		auto source = header->GetAttachment(i);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioAttachment attachment
		{
			source->name,
			source->type,
			bones[source->bone].get(),
			source->org,
			{
				source->vectors[0],
				source->vectors[1],
				source->vectors[2]
			}
		};

		result.push_back(std::make_unique<StudioAttachment>(attachment));
	}

	return result;
}

std::vector<StudioMesh> ConvertMeshesToEditable(const StudioModel& studioModel, const mstudiomodel_t& model)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<StudioMesh> result;

	result.reserve(model.nummesh);

	for (int i = 0; i < model.nummesh; ++i)
	{
		auto source = reinterpret_cast<const mstudiomesh_t*>(header->GetData() + model.meshindex) + i;

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		auto cmdStart = reinterpret_cast<const short*>(header->GetData() + source->triindex);
		auto cmdEnd = cmdStart;

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), cmdStart);

		for (int i = std::abs(*cmdEnd++); i > 0; i = std::abs(*cmdEnd++))
		{
			cmdEnd += i * 4;
			ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), cmdEnd);
		}

		StudioMesh mesh
		{
			{cmdStart, cmdEnd},
			source->numtris,
			source->numnorms,
			source->skinref,
		};

		result.push_back(std::move(mesh));
	}

	return result;
}

std::vector<StudioModelVertexInfo> ConvertModelVertexInfoToEditable(
	const StudioModel& studioModel, std::vector<std::unique_ptr<StudioBone>>& bones,
	int vertexIndex, int vertexInfoIndex, int count, const int blendInfoIndex)
{
	auto header = studioModel.GetStudioHeader();

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), header->GetData() + vertexIndex);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(),
		header->GetData() + vertexIndex + sizeof(glm::vec3) * count);

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), header->GetData() + vertexInfoIndex);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(),
		header->GetData() + vertexInfoIndex + sizeof(std::uint8_t) * count);

	const mstudioboneweight_t* boneWeights = nullptr;

	if (blendInfoIndex > 0 && count > 0)
	{
		boneWeights = reinterpret_cast<const mstudioboneweight_t*>(header->GetData() + blendInfoIndex);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), boneWeights);
		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), boneWeights + count);
	}

	std::vector<StudioModelVertexInfo> result;

	result.reserve(count);

	for (int i = 0; i < count; ++i)
	{
		StudioModelVertexInfo info
		{
			reinterpret_cast<const glm::vec3*>(header->GetData() + vertexIndex)[i],
			bones[reinterpret_cast<std::uint8_t*>(header->GetData() + vertexInfoIndex)[i]].get()
		};

		if (boneWeights)
		{
			for (int j = 0; j < MaxStudioBoneWeights; ++j)
			{
				const int boneIndex = boneWeights[i].bone[j];

				// An entry with bone == -1 is an unused influence.
				if (boneIndex < 0 || static_cast<std::size_t>(boneIndex) >= bones.size())
				{
					continue;
				}

				info.Weights[info.NumWeights].Bone = bones[boneIndex].get();
				info.Weights[info.NumWeights].Weight = boneWeights[i].weight[j] / 255.0f;
				++info.NumWeights;
			}
		}

		result.push_back(info);
	}

	return result;
}

std::vector<StudioSubModel> ConvertModelsToEditable(
	const StudioModel& studioModel, std::vector<std::unique_ptr<StudioBone>>& bones, const mstudiobodyparts_t& bodypart)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<StudioSubModel> result;

	result.reserve(bodypart.nummodels);

	for (int i = 0; i < bodypart.nummodels; ++i)
	{
		auto source = reinterpret_cast<const mstudiomodel_t*>(header->GetData() + bodypart.modelindex) + i;

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioSubModel model
		{
			source->name,
			source->type,
			source->boundingradius,
			ConvertMeshesToEditable(studioModel, *source),
			ConvertModelVertexInfoToEditable(studioModel, bones, source->vertindex, source->vertinfoindex, source->numverts, source->blendvertinfoindex),
			ConvertModelVertexInfoToEditable(studioModel, bones, source->normindex, source->norminfoindex, source->numnorms, source->blendnorminfoindex)
		};

		result.push_back(std::move(model));
	}

	return result;
}

std::vector<std::unique_ptr<StudioBodypart>> ConvertBodypartsToEditable(
	const StudioModel& studioModel, std::vector<std::unique_ptr<StudioBone>>& bones)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioBodypart>> result;

	result.reserve(header->numbodyparts);

	for (int i = 0; i < header->numbodyparts; ++i)
	{
		auto source = header->GetBodypart(i);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);

		StudioBodypart bodypart
		{
			source->name,
			source->base,
			ConvertModelsToEditable(studioModel, bones, *source)
		};

		result.push_back(std::make_unique<StudioBodypart>(std::move(bodypart)));
	}

	return result;
}

// Dol differs only in texture storage
// Instead of pixels followed by RGB palette, it has a 32 byte texture name (name of file without extension),
// followed by an RGBA palette and pixels
std::vector<std::unique_ptr<StudioTexture>> ConvertDolTexturesToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetTextureHeader();

	std::vector<std::unique_ptr<StudioTexture>> result;

	result.reserve(header->numtextures);

	for (int i = 0; i < header->numtextures; ++i)
	{
		auto source = header->GetTexture(i);

		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), source);

		//Starts off with 32 byte texture name
		// TODO: don't arbitrarily reinterpret data
		const auto& sourcePalette = *reinterpret_cast<graphics::RGBAPalette*>(header->GetData() + source->index + 32);

		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), &sourcePalette);
		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), &sourcePalette + 1);

		graphics::RGBPalette palette;

		//Discard alpha value
		for (int e = 0; e < palette.size(); ++e)
		{
			palette[e] = sourcePalette[e];
		}

		const auto size = source->width * source->height;

		std::vector<std::byte> pixels;

		pixels.resize(size);

		auto pSourcePixels = header->GetData() + source->index + 32 + sourcePalette.GetSizeInBytes();

		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), pSourcePixels);
		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), pSourcePixels + size);

		for (int i = 0; i < size; ++i)
		{
			auto pixel = std::to_integer<int>(pSourcePixels[i]);

			auto masked = pixel & 0x1F;

			//Adjust the index to map to the correct palette entry
			if (masked >= 8)
			{
				if (masked >= 16)
				{
					if (masked < 24)
					{
						pixel -= 8;
					}
				}
				else
				{
					pixel += 8;
				}
			}

			pixels[i] = std::byte(pixel);
		}

		StudioTexture texture
		{
			source->name,
			source->flags,
			{
				source->width,
				source->height,
				std::move(pixels),
				palette
			}
		};

		result.push_back(std::make_unique<StudioTexture>(texture));
	}

	return result;
}

std::vector<std::unique_ptr<StudioTexture>> ConvertMdlTexturesToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetTextureHeader();

	std::vector<std::unique_ptr<StudioTexture>> result;

	result.reserve(header->numtextures);

	for (int i = 0; i < header->numtextures; ++i)
	{
		auto source = header->GetTexture(i);

		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), source);

		graphics::RGBPalette palette;

		const auto pixelsAddress = header->GetData() + source->index;
		const std::size_t size = source->width * source->height;
		const auto paletteAddress = header->GetData() + source->index + size;

		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), paletteAddress);
		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), paletteAddress + sizeof(palette));
		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), pixelsAddress);
		ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), pixelsAddress + size);

		std::memcpy(palette.AsByteArray(), paletteAddress, sizeof(palette));

		StudioTexture texture
		{
			source->name,
			source->flags,
			{
				source->width,
				source->height,
				{pixelsAddress, paletteAddress},
				palette
			}
		};

		result.push_back(std::make_unique<StudioTexture>(texture));
	}

	return result;
}

std::vector<std::unique_ptr<StudioTexture>> ConvertTexturesToEditable(const StudioModel& studioModel)
{
	if (studioModel.IsDol())
	{
		return ConvertDolTexturesToEditable(studioModel);
	}
	else
	{
		return ConvertMdlTexturesToEditable(studioModel);
	}
}

std::vector<std::vector<short>> ConvertSkinFamiliesToEditable(
	const StudioModel& studioModel, std::vector<std::unique_ptr<StudioTexture>>& textures)
{
	auto header = studioModel.GetTextureHeader();

	std::vector<std::vector<short>> result;

	result.reserve(header->numskinfamilies);

	auto source = header->GetSkins();

	ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), source);
	ValidateMemoryAddress(studioModel.GetTextureHeaderPtr(), source + (header->numskinfamilies * header->numskinref));

	for (int i = 0; i < header->numskinfamilies; ++i, source += header->numskinref)
	{
		result.emplace_back(source, source + header->numskinref);
	}

	return result;
}

std::vector<std::vector<std::uint8_t>> ConvertTransitionsToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::vector<std::uint8_t>> result;

	result.reserve(header->numtransitions);

	for (int i = 0; i < header->numtransitions; ++i)
	{
		auto source = header->GetTransitions() + (header->numtransitions * i);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);
		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source + header->numtransitions);

		std::vector<std::uint8_t> transitions;

		transitions.resize(header->numtransitions);

		std::memcpy(transitions.data(), source, header->numtransitions);

		result.push_back(std::move(transitions));
	}

	return result;
}

static glm::quat QuatFromEngine(const float* values)
{
	// Engine quaternions store x, y, z, w; glm stores w, x, y, z.
	return glm::quat{values[3], values[0], values[1], values[2]};
}

static void QuatToEngine(const glm::quat& quat, float* values)
{
	values[0] = quat.x;
	values[1] = quat.y;
	values[2] = quat.z;
	values[3] = quat.w;
}

/**
*	@brief Reads the extended bone info block stored right after the bone array
*	when the header carries StudioHasBoneInfo.
*/
std::vector<StudioBoneInfo> ConvertBoneInfoToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<StudioBoneInfo> result;

	if (!(header->flags & STUDIO_HAS_BONEINFO) || header->numbones <= 0)
	{
		return result;
	}

	const std::size_t offset = header->boneindex + sizeof(mstudiobone_t) * header->numbones;

	const auto boneInfo = reinterpret_cast<const mstudioboneinfo_t*>(header->GetData() + offset);

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), boneInfo);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), boneInfo + header->numbones);

	const auto& headerPtr = studioModel.GetStudioHeaderPtr();
	const std::size_t headerSize = headerPtr.SizeInBytes;

	auto validateBlock = [&](int blockOffset, std::size_t blockSize)
	{
		if (blockOffset <= 0 || static_cast<std::size_t>(blockOffset) >= headerSize
			|| blockSize > headerSize - static_cast<std::size_t>(blockOffset))
		{
			throw AssetException("Invalid procedural bone data offset in model");
		}
	};

	result.reserve(header->numbones);

	for (int i = 0; i < header->numbones; ++i)
	{
		StudioBoneInfo data{};

		std::memcpy(data.PoseToBone.data(), boneInfo[i].poseToBone, sizeof(boneInfo[i].poseToBone));

		{
			const float values[4]
			{
				boneInfo[i].qAlignment[0],
				boneInfo[i].qAlignment[1],
				boneInfo[i].qAlignment[2],
				boneInfo[i].qAlignment[3]
			};
			data.Alignment = QuatFromEngine(values);
		}

		data.ProcType = boneInfo[i].proctype;

		{
			const float values[4]
			{
				boneInfo[i].quat[0],
				boneInfo[i].quat[1],
				boneInfo[i].quat[2],
				boneInfo[i].quat[3]
			};
			data.AlignedQuat = QuatFromEngine(values);
		}

		std::memcpy(data.Reserved.data(), boneInfo[i].reserved, sizeof(boneInfo[i].reserved));

		data.Procedural.Type = data.ProcType;

		if (boneInfo[i].procindex > 0 && boneInfo[i].proctype > 0)
		{
			const int procOffset = boneInfo[i].procindex;

			switch (boneInfo[i].proctype)
			{
			case STUDIO_PROC_AXISINTERP:
			{
				validateBlock(procOffset, sizeof(mstudioaxisinterpbone_t));
				const auto source = reinterpret_cast<const mstudioaxisinterpbone_t*>(header->GetData() + procOffset);
				data.Procedural.AxisInterp = std::make_unique<mstudioaxisinterpbone_t>(*source);
				break;
			}

			case STUDIO_PROC_QUATINTERP:
			{
				validateBlock(procOffset, sizeof(mstudioquatinterpbone_t));
				const auto source = reinterpret_cast<const mstudioquatinterpbone_t*>(header->GetData() + procOffset);
				data.Procedural.QuatInterp = std::make_unique<mstudioquatinterpbone_t>(*source);

				if (source->numtriggers < 0 || source->numtriggers > 1024)
				{
					throw AssetException("Invalid procedural bone trigger count in model");
				}

				if (source->numtriggers > 0)
				{
					validateBlock(source->triggerindex, sizeof(mstudioquatinterpinfo_t) * source->numtriggers);
					const auto triggers = reinterpret_cast<const mstudioquatinterpinfo_t*>(header->GetData() + source->triggerindex);
					data.Procedural.QuatTriggers.assign(triggers, triggers + source->numtriggers);
				}

				break;
			}

			case STUDIO_PROC_AIMATBONE:
			case STUDIO_PROC_AIMATATTACH:
			{
				validateBlock(procOffset, sizeof(mstudioaimatbone_t));
				const auto source = reinterpret_cast<const mstudioaimatbone_t*>(header->GetData() + procOffset);
				data.Procedural.AimAt = std::make_unique<mstudioaimatbone_t>(*source);
				break;
			}

			case STUDIO_PROC_JIGGLE:
			{
				validateBlock(procOffset, sizeof(mstudiojigglebone_t));
				const auto source = reinterpret_cast<const mstudiojigglebone_t*>(header->GetData() + procOffset);
				data.Procedural.Jiggle = std::make_unique<mstudiojigglebone_t>(*source);
				break;
			}

			default:
				break;
			}
		}

		result.push_back(std::move(data));
	}

	return result;
}

std::vector<StudioPoseParameter> ConvertPoseParametersToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();
	const auto hdr2 = header->GetStudioHdr2();

	std::vector<StudioPoseParameter> result;

	if (!hdr2 || hdr2->numposeparameters <= 0)
	{
		return result;
	}

	if (hdr2->numposeparameters > 256)
	{
		throw AssetException("Invalid pose parameter count in model");
	}

	const auto source = header->GetPoseParameters();

	if (!source)
	{
		return result;
	}

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), source + hdr2->numposeparameters);

	result.reserve(hdr2->numposeparameters);

	for (int i = 0; i < hdr2->numposeparameters; ++i)
	{
		result.push_back(StudioPoseParameter{
			source[i].name,
			source[i].flags,
			source[i].start,
			source[i].end,
			source[i].loop
		});
	}

	return result;
}

std::vector<StudioIKChain> ConvertIKChainsToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();
	const auto hdr2 = header->GetStudioHdr2();

	std::vector<StudioIKChain> result;

	if (!hdr2 || hdr2->numikchains <= 0)
	{
		return result;
	}

	if (hdr2->numikchains > 256)
	{
		throw AssetException("Invalid IK chain count in model");
	}

	const auto chains = header->GetIKChains();

	if (!chains)
	{
		return result;
	}

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), chains);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), chains + hdr2->numikchains);

	result.reserve(hdr2->numikchains);

	for (int i = 0; i < hdr2->numikchains; ++i)
	{
		StudioIKChain chain{chains[i].name, chains[i].linktype, {}};

		if (chains[i].numlinks < 0 || chains[i].numlinks > 64)
		{
			throw AssetException("Invalid IK chain link count in model");
		}

		if (chains[i].numlinks > 0)
		{
			if (chains[i].linkindex <= 0)
			{
				throw AssetException("Invalid IK chain link offset in model");
			}

			const auto links = reinterpret_cast<const mstudioiklink_t*>(header->GetData() + chains[i].linkindex);
			ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), links);
			ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), links + chains[i].numlinks);

			chain.Links.reserve(chains[i].numlinks);

			for (int j = 0; j < chains[i].numlinks; ++j)
			{
				chain.Links.push_back(StudioIKChainLink{links[j].bone, links[j].kneeDir});
			}
		}

		result.push_back(std::move(chain));
	}

	return result;
}

std::vector<StudioIKLock> ConvertIKAutoplayLocksToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();
	const auto hdr2 = header->GetStudioHdr2();

	std::vector<StudioIKLock> result;

	if (!hdr2 || hdr2->numikautoplaylocks <= 0)
	{
		return result;
	}

	if (hdr2->numikautoplaylocks > 256)
	{
		throw AssetException("Invalid IK autoplay lock count in model");
	}

	const auto locks = header->GetIKAutoplayLocks();

	if (!locks)
	{
		return result;
	}

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), locks);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), locks + hdr2->numikautoplaylocks);

	result.reserve(hdr2->numikautoplaylocks);

	for (int i = 0; i < hdr2->numikautoplaylocks; ++i)
	{
		result.push_back(StudioIKLock{
			locks[i].chain,
			locks[i].flPosWeight,
			locks[i].flLocalQWeight,
			locks[i].flags
		});
	}

	return result;
}

static std::vector<std::byte> ConvertIKErrorDataToEditable(const StudioModel& studioModel, int offset, int numFrames)
{
	auto header = studioModel.GetStudioHeader();
	const auto& headerPtr = studioModel.GetStudioHeaderPtr();
	const std::size_t headerSize = headerPtr.SizeInBytes;

	if (offset <= 0 || static_cast<std::size_t>(offset) >= headerSize)
	{
		return {};
	}

	if (sizeof(mstudioikerror_t) > headerSize - static_cast<std::size_t>(offset))
	{
		throw AssetException("Invalid IK error block in model");
	}

	mstudioikerror_t errorHeader{};
	std::memcpy(&errorHeader, header->GetData() + offset, sizeof(errorHeader));

	std::size_t blockEnd = offset + sizeof(mstudioikerror_t);
	const int trackedFrames = std::max(1, numFrames);

	for (int axis = 0; axis < 6; ++axis)
	{
		if (errorHeader.offset[axis] == 0)
		{
			continue;
		}

		const std::size_t axisOffset =
			static_cast<std::size_t>(offset) + static_cast<std::size_t>(errorHeader.offset[axis]);

		if (axisOffset >= headerSize)
		{
			throw AssetException("Invalid IK error axis offset in model");
		}

		auto values = reinterpret_cast<const mstudioanimvalue_t*>(header->GetData() + axisOffset);
		auto end = values;

		const auto validateEnd = [&](const mstudioanimvalue_t* ptr)
		{
			if (reinterpret_cast<const std::byte*>(ptr) < header->GetData()
				|| reinterpret_cast<const std::byte*>(ptr) > header->GetData() + headerSize)
			{
				throw AssetException("Invalid IK error data in model");
			}
		};

		validateEnd(values);

		int frame = 0;
		int iterations = 0;

		while (frame < trackedFrames && iterations < 4096)
		{
			if (end->num.total == 0)
			{
				break;
			}

			frame += end->num.total;
			end += 1 + end->num.valid;
			validateEnd(end);
			++iterations;
		}

		const std::size_t endOffset = reinterpret_cast<const std::byte*>(end) - header->GetData();

		if (endOffset > blockEnd)
		{
			blockEnd = endOffset;
		}
	}

	if (blockEnd > headerSize)
	{
		throw AssetException("Invalid IK error block size in model");
	}

	return {header->GetData() + offset, header->GetData() + blockEnd};
}

std::vector<std::byte> ConvertKeyValuesToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();
	const auto hdr2 = header->GetStudioHdr2();

	if (!hdr2 || hdr2->keyvaluesize <= 0 || hdr2->keyvalueindex <= 0)
	{
		return {};
	}

	if (hdr2->keyvaluesize > 1024 * 1024)
	{
		throw AssetException("Invalid key-value block size in model");
	}

	const auto data = header->GetData() + hdr2->keyvalueindex;
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), data);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), data + hdr2->keyvaluesize);

	return {data, data + hdr2->keyvaluesize};
}

/**
*	@brief Reads the animated texture extension block, if present.
*/
std::vector<std::unique_ptr<StudioAnimatedTexture>> ConvertAnimatedTexturesToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();

	std::vector<std::unique_ptr<StudioAnimatedTexture>> result;

	const auto blockHeader = header->GetAnimatedTextureHeader();

	if (blockHeader == nullptr)
	{
		return result;
	}

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), blockHeader);

	if (blockHeader->magic != IDANIMTEXHEADER || blockHeader->version != STUDIO_ANIMTEX_VERSION
		|| blockHeader->numanimated <= 0 || blockHeader->numanimated > MAXSTUDIOANIMTEXTURES)
	{
		return result;
	}

	const auto descriptors = header->GetAnimatedTextures();

	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), descriptors);
	ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), descriptors + blockHeader->numanimated);

	result.reserve(blockHeader->numanimated);

	for (int i = 0; i < blockHeader->numanimated; ++i)
	{
		const auto& descriptor = descriptors[i];

		if (descriptor.numframes <= 0 || descriptor.numframes > MAXSTUDIOANIMFRAMES)
		{
			continue;
		}

		const int* frames = header->GetAnimatedTextureFrames(descriptor);

		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), frames);
		ValidateMemoryAddress(studioModel.GetStudioHeaderPtr(), frames + descriptor.numframes);

		auto animatedTexture = std::make_unique<StudioAnimatedTexture>();

		animatedTexture->FrameRate = descriptor.framerate;
		animatedTexture->TextureIndex = descriptor.textureindex;
		animatedTexture->Frames.assign(frames, frames + descriptor.numframes);

		result.push_back(std::move(animatedTexture));
	}

	return result;
}
}

static void ValidateCount(int count)
{
	if (count < 0)
	{
		throw AssetException("Negative data chunk count value");
	}
}

EditableStudioModel ConvertToEditable(const StudioModel& studioModel)
{
	auto header = studioModel.GetStudioHeader();
	auto textureHeader = studioModel.GetTextureHeader();

	const bool isXashModel = IsXashModel(studioModel);

	ValidateCount(header->numbones < 0);
	ValidateCount(header->numbonecontrollers < 0);
	ValidateCount(header->numhitboxes < 0);
	ValidateCount(header->numseq < 0);
	ValidateCount(header->numseqgroups < 0);

	// These can be 0 if there's a T.mdl.
	ValidateCount(textureHeader->numtextures < 0);
	ValidateCount(textureHeader->numskinfamilies < 0);
	ValidateCount(textureHeader->numskinref < 0);

	ValidateCount(header->numbodyparts < 0);
	ValidateCount(header->numattachments < 0);
	ValidateCount(header->numtransitions < 0);

	EditableStudioModel result;

	result.EyePosition = header->eyeposition;
	result.BoundingMin = header->min;
	result.BoundingMax = header->max;
	result.ClippingMin = header->bbmin;
	result.ClippingMax = header->bbmax;
	result.Flags = header->flags;

	result.BoneControllers = ConvertBoneControllersToEditable(studioModel);
	result.Bones = ConvertBonesToEditable(studioModel, result.BoneControllers);
	result.Hitboxes = ConvertHitboxesToEditable(studioModel, result.Bones);
	result.SequenceGroups = ConvertSequenceGroupsToEditable(studioModel);
	result.Sequences = ConvertSequencesToEditable(studioModel, isXashModel);
	result.Attachments = ConvertAttachmentsToEditable(studioModel, result.Bones);
	result.Bodyparts = ConvertBodypartsToEditable(studioModel, result.Bones);

	result.Textures = ConvertTexturesToEditable(studioModel);
	result.SkinFamilies = ConvertSkinFamiliesToEditable(studioModel, result.Textures);

	result.Transitions = ConvertTransitionsToEditable(studioModel);

	// Xash3D / PrimeXT extensions.
	result.HasBoneWeights = (header->flags & STUDIO_HAS_BONEWEIGHTS) != 0;
	result.HasBoneInfo = (header->flags & STUDIO_HAS_BONEINFO) != 0;
	result.BoneInfo = ConvertBoneInfoToEditable(studioModel);
	result.PoseParameters = ConvertPoseParametersToEditable(studioModel);
	result.IKChains = ConvertIKChainsToEditable(studioModel);
	result.IKAutoplayLocks = ConvertIKAutoplayLocksToEditable(studioModel);
	result.KeyValues = ConvertKeyValuesToEditable(studioModel);
	result.AnimatedTextures = ConvertAnimatedTexturesToEditable(studioModel);

	result.HasExternalTextureFile = studioModel.HasSeparateTextureHeader();

	result.IsXashModel = isXashModel;

	return result;
}

namespace
{
template<typename T>
T* AllocateBufferArray(std::vector<std::byte>& buffer, std::size_t count)
{
	const auto position = buffer.size();
	buffer.resize(position + sizeof(T) * count);

	return reinterpret_cast<T*>(buffer.data() + position);
}

static void WriteRawBytes(std::vector<std::byte>& buffer, const std::byte* data, std::size_t sizeInBytes)
{
	const auto position = buffer.size();
	buffer.resize(position + sizeInBytes);
	std::memcpy(buffer.data() + position, data, sizeInBytes);
}

template<typename T>
static void WriteBytes(std::vector<std::byte>& buffer, const T& data)
{
	WriteRawBytes(buffer, reinterpret_cast<const std::byte*>(&data), sizeof(data));
}

static void AlignBuffer(std::vector<std::byte>& buffer)
{
	const std::size_t remainder = buffer.size() % 4;

	if (remainder != 0)
	{
		//Align start of next data to a 4 byte boundary
		const std::size_t bytesToAdd = 4 - remainder;

		const std::byte pad[3]{};

		WriteRawBytes(buffer, pad, bytesToAdd);
	}
}

void ConvertBonesFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	assert(MAXSTUDIOCONTROLLERS >= studioModel.BoneControllers.size());

	std::array<int, MAXSTUDIOCONTROLLERS> boneControllerToBoneMap{};

	{
		header.numbones = studioModel.Bones.size();
		header.boneindex = buffer.size();

		auto bones = AllocateBufferArray<mstudiobone_t>(buffer, studioModel.Bones.size());

		for (int i = 0; i < header.numbones; ++i)
		{
			const auto& source = *studioModel.Bones[i];
			auto& dest = bones[i];

			UTIL_CopyString(dest.name, source.Name.c_str());
			dest.parent = source.Parent ? source.Parent->ArrayIndex : -1;
			dest.flags = source.Flags;

			for (int j = 0; j < STUDIO_NUM_COORDINATE_AXES; ++j)
			{
				const auto& axis = source.Axes[j];

				if (axis.Controller)
				{
					dest.bonecontroller[j] = axis.Controller->ArrayIndex;
					boneControllerToBoneMap[axis.Controller->ArrayIndex] = i;
				}
				else
				{
					dest.bonecontroller[j] = -1;
				}

				dest.value[j] = axis.Value;
				dest.scale[j] = axis.Scale;
			}
		}

		// Xash3D/PrimeXT stores the extended bone info immediately after the
		// bone array.
		if (studioModel.HasBoneInfo || studioModel.HasBoneWeights || !studioModel.BoneInfo.empty())
		{
			const std::size_t boneInfoOffset = buffer.size();

			AllocateBufferArray<mstudioboneinfo_t>(buffer, studioModel.Bones.size());

			std::vector<mstudioboneinfo_t> boneInfo(studioModel.Bones.size());

			for (int i = 0; i < header.numbones; ++i)
			{
				auto& dest = boneInfo[i];
				dest = mstudioboneinfo_t{};

				const bool hasSource = static_cast<std::size_t>(i) < studioModel.BoneInfo.size();
				const StudioBoneInfo* sourceInfo = hasSource ? &studioModel.BoneInfo[i] : nullptr;

				if (sourceInfo)
				{
					std::memcpy(dest.poseToBone, sourceInfo->PoseToBone.data(), sizeof(dest.poseToBone));
					QuatToEngine(sourceInfo->Alignment, dest.qAlignment);
					dest.proctype = sourceInfo->ProcType;
					QuatToEngine(sourceInfo->AlignedQuat, dest.quat);
					std::memcpy(dest.reserved, sourceInfo->Reserved.data(), sizeof(dest.reserved));
				}
				else
				{
					// Missing data: identity inverse bind pose.
					dest.poseToBone[0][0] = 1.0f;
					dest.poseToBone[1][1] = 1.0f;
					dest.poseToBone[2][2] = 1.0f;
					dest.qAlignment[3] = 1.0f;
					dest.quat[3] = 1.0f;
				}

				if (sourceInfo && sourceInfo->Procedural.Type > 0)
				{
					const auto& proc = sourceInfo->Procedural;

					switch (proc.Type)
					{
					case STUDIO_PROC_AXISINTERP:
					{
						if (proc.AxisInterp)
						{
							const std::size_t offset = buffer.size();
							auto block = AllocateBufferArray<mstudioaxisinterpbone_t>(buffer, 1);
							*block = *proc.AxisInterp;
							dest.procindex = static_cast<int>(offset);
							dest.proctype = proc.Type;
						}
						break;
					}

					case STUDIO_PROC_QUATINTERP:
					{
						if (proc.QuatInterp)
						{
							std::size_t triggerOffset = 0;

							if (!proc.QuatTriggers.empty())
							{
								triggerOffset = buffer.size();
								auto triggers = AllocateBufferArray<mstudioquatinterpinfo_t>(buffer, proc.QuatTriggers.size());
								std::memcpy(triggers, proc.QuatTriggers.data(), sizeof(mstudioquatinterpinfo_t) * proc.QuatTriggers.size());
							}

							const std::size_t offset = buffer.size();
							auto block = AllocateBufferArray<mstudioquatinterpbone_t>(buffer, 1);
							*block = *proc.QuatInterp;
							block->numtriggers = static_cast<int>(proc.QuatTriggers.size());
							block->triggerindex = static_cast<int>(triggerOffset);
							dest.procindex = static_cast<int>(offset);
							dest.proctype = proc.Type;
						}
						break;
					}

					case STUDIO_PROC_AIMATBONE:
					case STUDIO_PROC_AIMATATTACH:
					{
						if (proc.AimAt)
						{
							const std::size_t offset = buffer.size();
							auto block = AllocateBufferArray<mstudioaimatbone_t>(buffer, 1);
							*block = *proc.AimAt;
							dest.procindex = static_cast<int>(offset);
							dest.proctype = proc.Type;
						}
						break;
					}

					case STUDIO_PROC_JIGGLE:
					{
						if (proc.Jiggle)
						{
							const std::size_t offset = buffer.size();
							auto block = AllocateBufferArray<mstudiojigglebone_t>(buffer, 1);
							*block = *proc.Jiggle;
							dest.procindex = static_cast<int>(offset);
							dest.proctype = proc.Type;
						}
						break;
					}

					default:
						break;
					}
				}
			}

			std::memcpy(buffer.data() + boneInfoOffset, boneInfo.data(), boneInfo.size() * sizeof(mstudioboneinfo_t));

			header.flags |= STUDIO_HAS_BONEINFO;
		}
	}

	{
		header.numbonecontrollers = studioModel.BoneControllers.size();
		header.bonecontrollerindex = buffer.size();

		auto boneControllers = AllocateBufferArray<mstudiobonecontroller_t>(buffer, studioModel.BoneControllers.size());

		for (int i = 0; i < header.numbonecontrollers; ++i)
		{
			const auto& source = *studioModel.BoneControllers[i];
			auto& dest = boneControllers[i];

			dest.bone = boneControllerToBoneMap[i];
			dest.index = source.Index;
			dest.type = source.Type;
			dest.start = source.Start;
			dest.end = source.End;
		}

		AlignBuffer(buffer);
	}
}

void ConvertAttachmentsFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.numattachments = studioModel.Attachments.size();
	header.attachmentindex = buffer.size();

	auto attachments = AllocateBufferArray<mstudioattachment_t>(buffer, studioModel.Attachments.size());

	for (int i = 0; i < header.numattachments; ++i)
	{
		const auto& source = *studioModel.Attachments[i];
		auto& dest = attachments[i];

		UTIL_CopyString(dest.name, source.Name.c_str());
		dest.bone = source.Bone->ArrayIndex;
		dest.org = source.Origin;
		dest.type = source.Type;

		for (int j = 0; j < STUDIO_ATTACH_NUM_VECTORS; ++j)
		{
			dest.vectors[j] = source.Vectors[j];
		}
	}

	AlignBuffer(buffer);
}

void ConvertHitboxesFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.numhitboxes = studioModel.Hitboxes.size();
	header.hitboxindex = buffer.size();

	auto hitboxes = AllocateBufferArray<mstudiobbox_t>(buffer, studioModel.Hitboxes.size());

	for (int i = 0; i < header.numhitboxes; ++i)
	{
		const auto& source = *studioModel.Hitboxes[i];
		auto& dest = hitboxes[i];

		dest.bone = source.Bone->ArrayIndex;
		dest.group = source.Group;
		dest.bbmin = source.Min;
		dest.bbmax = source.Max;
	}

	AlignBuffer(buffer);
}

std::vector<std::size_t> ConvertAnimationsFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	std::vector<std::size_t> sequenceAnimationIndices;

	sequenceAnimationIndices.reserve(studioModel.Sequences.size());

	std::vector<mstudioanim_t> animations;

	for (std::size_t i = 0; i < studioModel.Sequences.size(); ++i)
	{
		const auto& source = *studioModel.Sequences[i];

		animations.resize(source.AnimationBlends.size() * studioModel.Bones.size());

		sequenceAnimationIndices.push_back(buffer.size());
		
		//Allocate the space for the offsets array, but don't write to it yet
		AllocateBufferArray<mstudioanim_t>(buffer, animations.size());

		AlignBuffer(buffer);

		for (std::size_t blend = 0; blend < source.AnimationBlends.size(); ++blend)
		{
			for (std::size_t bone = 0; bone < studioModel.Bones.size(); ++bone)
			{
				auto& destOffsets = animations[(blend * studioModel.Bones.size()) + bone];

				for (int axis = 0; axis < STUDIO_NUM_COORDINATE_AXES; ++axis)
				{
					const auto& sourceOffsets = source.AnimationBlends[blend][bone].Data[axis];

					if (sourceOffsets.size() == 0)
					{
						destOffsets.offset[axis] = 0;
					}
					else
					{
						//Offsets are relative to the current animation, not relative to start of the buffer
						destOffsets.offset[axis] = (buffer.size() - sequenceAnimationIndices.back())
							- (((blend * studioModel.Bones.size()) + bone) * sizeof(mstudioanim_t));

						WriteRawBytes(buffer, reinterpret_cast<const std::byte*>(sourceOffsets.data()), sourceOffsets.size() * sizeof(mstudioanimvalue_t));
					}
				}
			}
		}

		AlignBuffer(buffer);

		//Copy the finished animations array
		std::memcpy(buffer.data() + sequenceAnimationIndices.back(), animations.data(), animations.size() * sizeof(mstudioanim_t));
	}

	return sequenceAnimationIndices;
}

void ConvertSequencesXashFromEditable(const EditableStudioModel& studioModel,
	const std::vector<std::size_t>& sequenceAnimationIndices,
	studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.numseq = studioModel.Sequences.size();
	header.seqindex = buffer.size();

	AllocateBufferArray<mstudioseqdescx_t>(buffer, header.numseq);

	std::vector<mstudioseqdescx_t> sequences;
	sequences.reserve(header.numseq);

	for (int i = 0; i < header.numseq; ++i)
	{
		const auto& source = *studioModel.Sequences[i];

		mstudioseqdescx_t dest{};
		std::memset(&dest, 0, sizeof(dest));

		UTIL_CopyString(dest.label, source.Label.c_str());
		dest.numframes = source.NumFrames;
		dest.fps = source.FPS;
		dest.flags = source.Flags;
		dest.activity = source.Activity;
		dest.actweight = source.ActivityWeight;

		dest.numblends = source.AnimationBlends.size();
		for (std::size_t b = 0; b < SequenceBlendCount; ++b)
		{
			const auto& sourceBlend = source.BlendData[b];
			dest.blendtype[b] = sourceBlend.Type;
			dest.blendstart[b] = sourceBlend.Start;
			dest.blendend[b] = sourceBlend.End;
			dest.groupsize[b] = source.GroupSize[b];
		}

		dest.motiontype = source.MotionType;
		dest.linearmovement = source.LinearMovement;

		dest.bbmin = source.BBMin;
		dest.bbmax = source.BBMax;

		dest.numautolayers = static_cast<std::uint8_t>(std::min<std::size_t>(source.AutoLayers.size(), 255));
		dest.numiklocks = static_cast<std::uint8_t>(std::min<std::size_t>(source.IKLocks.size(), 255));
		dest.cycleposeindex = static_cast<std::uint8_t>(source.CyclePoseIndex);
		dest.fadeintime = static_cast<std::uint8_t>(source.FadeInTime);
		dest.fadeouttime = static_cast<std::uint8_t>(source.FadeOutTime);

		dest.seqgroup = 0;
		dest.entrynode = source.EntryNode;
		dest.exitnode = source.ExitNode;
		dest.nodeflags = static_cast<std::uint8_t>(source.NodeFlags);
		dest.animindex = sequenceAnimationIndices[i];

		{
			dest.eventindex = buffer.size();
			dest.numevents = source.SortedEvents.size();

			auto events = AllocateBufferArray<mstudioevent_t>(buffer, source.SortedEvents.size());
			for (std::size_t e = 0; e < source.SortedEvents.size(); ++e)
			{
				const auto& sourceEvent = *source.SortedEvents[e];
				auto& destEvent = events[e];
				destEvent.frame = sourceEvent.Frame;
				destEvent.event = sourceEvent.EventId;
				destEvent.type = sourceEvent.Type;
				UTIL_CopyString(destEvent.options, sourceEvent.Options.c_str());
			}
			AlignBuffer(buffer);
		}

		if (!source.BoneWeights.empty() && header.numbones > 0)
		{
			dest.weightlistindex = buffer.size();
			auto weights = AllocateBufferArray<float>(buffer, header.numbones);
			for (int b = 0; b < header.numbones; ++b)
			{
				weights[b] = static_cast<std::size_t>(b) < source.BoneWeights.size()
					? source.BoneWeights[b]
					: 1.0f;
			}
			AlignBuffer(buffer);
		}

		if (!source.AutoLayers.empty())
		{
			dest.autolayerindex = buffer.size();
			auto layers = AllocateBufferArray<mstudioautolayer_t>(buffer, source.AutoLayers.size());
			for (std::size_t l = 0; l < source.AutoLayers.size(); ++l)
			{
				const auto& layer = source.AutoLayers[l];
				layers[l].iSequence = static_cast<short>(layer.Sequence);
				layers[l].iPose = static_cast<short>(layer.Pose);
				layers[l].flags = layer.Flags;
				layers[l].start = layer.Start;
				layers[l].peak = layer.Peak;
				layers[l].tail = layer.Tail;
				layers[l].end = layer.End;
			}
			AlignBuffer(buffer);
		}

		if (!source.IKLocks.empty())
		{
			dest.iklockindex = buffer.size();
			auto locks = AllocateBufferArray<mstudioiklock_t>(buffer, source.IKLocks.size());
			for (std::size_t l = 0; l < source.IKLocks.size(); ++l)
			{
				const auto& lock = source.IKLocks[l];
				locks[l] = mstudioiklock_t{};
				locks[l].chain = lock.Chain;
				locks[l].flPosWeight = lock.PositionWeight;
				locks[l].flLocalQWeight = lock.LocalQuatWeight;
				locks[l].flags = lock.Flags;
			}
			AlignBuffer(buffer);
		}

		if (!source.PoseKeys.empty())
		{
			dest.posekeyindex = buffer.size();
			auto poseKeys = AllocateBufferArray<float>(buffer, source.PoseKeys.size());
			std::memcpy(poseKeys, source.PoseKeys.data(), source.PoseKeys.size() * sizeof(float));
			AlignBuffer(buffer);
		}

		if (!source.KeyValues.empty())
		{
			dest.keyvalueindex = buffer.size();
			auto keyValues = AllocateBufferArray<std::byte>(buffer, source.KeyValues.size());
			std::memcpy(keyValues, source.KeyValues.data(), source.KeyValues.size());
			AlignBuffer(buffer);
		}

		if (!source.AnimationDescs.empty())
		{
			std::vector<mstudioanimdesc_t> descs(source.AnimationDescs.size());

			for (std::size_t d = 0; d < source.AnimationDescs.size(); ++d)
			{
				const auto& desc = source.AnimationDescs[d];
				auto& destDesc = descs[d];
				destDesc = mstudioanimdesc_t{};
				UTIL_CopyString(destDesc.label, desc.Label.c_str());
				destDesc.fps = desc.FPS;
				destDesc.flags = desc.Flags;
				destDesc.numframes = desc.NumFrames;

				if (!desc.Movements.empty())
				{
					destDesc.nummovements = static_cast<int>(desc.Movements.size());
					destDesc.movementindex = static_cast<int>(buffer.size());
					auto movements = AllocateBufferArray<mstudiomovement_t>(buffer, desc.Movements.size());
					std::memcpy(movements, desc.Movements.data(), sizeof(mstudiomovement_t) * desc.Movements.size());
					AlignBuffer(buffer);
				}

				if (!desc.IKRules.empty())
				{
					std::vector<mstudioikrule_t> rules;
					rules.reserve(desc.IKRules.size());

					for (const auto& sourceRule : desc.IKRules)
					{
						mstudioikrule_t rule = sourceRule.Rule;
						rule.ikerrorindex = 0;

						if (!sourceRule.ErrorData.empty())
						{
							rule.ikerrorindex = static_cast<int>(buffer.size());
							auto errorData = AllocateBufferArray<std::byte>(buffer, sourceRule.ErrorData.size());
							std::memcpy(errorData, sourceRule.ErrorData.data(), sourceRule.ErrorData.size());
							AlignBuffer(buffer);
						}

						rules.push_back(rule);
					}

					destDesc.numikrules = static_cast<int>(rules.size());
					destDesc.ikruleindex = static_cast<int>(buffer.size());
					auto destRules = AllocateBufferArray<mstudioikrule_t>(buffer, rules.size());
					std::memcpy(destRules, rules.data(), sizeof(mstudioikrule_t) * rules.size());
					AlignBuffer(buffer);
				}
			}

			dest.animdescindex = buffer.size();
			auto descsBuffer = AllocateBufferArray<mstudioanimdesc_t>(buffer, descs.size());
			std::memcpy(descsBuffer, descs.data(), sizeof(mstudioanimdesc_t) * descs.size());
			AlignBuffer(buffer);
		}

		sequences.push_back(dest);
	}

	std::memcpy(buffer.data() + header.seqindex, sequences.data(), sequences.size() * sizeof(mstudioseqdescx_t));
}

void ConvertSequencesFromEditable(const EditableStudioModel& studioModel, const std::vector<std::size_t>& sequenceAnimationIndices,
	studiohdr_t& header, std::vector<std::byte>& buffer)
{
	if (studioModel.IsXashModel)
	{
		ConvertSequencesXashFromEditable(studioModel, sequenceAnimationIndices, header, buffer);
		return;
	}

	header.numseq = studioModel.Sequences.size();
	header.seqindex = buffer.size();

	std::vector<mstudioseqdesc_t> sequences;

	sequences.reserve(header.numseq);

	//Allocate the space for the sequences array, but don't write to it yet
	AllocateBufferArray<mstudioseqdesc_t>(buffer, header.numseq);

	for (int i = 0; i < header.numseq; ++i)
	{
		const auto& source = *studioModel.Sequences[i];

		mstudioseqdesc_t dest{};

		std::memset(&dest, 0, sizeof(dest));

		UTIL_CopyString(dest.label, source.Label.c_str());
		dest.numframes = source.NumFrames;
		dest.fps = source.FPS;
		dest.flags = source.Flags;

		dest.numblends = source.AnimationBlends.size();

		for (std::size_t b = 0; b < SequenceBlendCount; ++b)
		{
			const auto& sourceBlend = source.BlendData[b];

			dest.blendtype[b] = sourceBlend.Type;
			dest.blendstart[b] = sourceBlend.Start;
			dest.blendend[b] = sourceBlend.End;
		}

		dest.motiontype = source.MotionType;
		dest.motionbone = source.MotionBone;
		dest.linearmovement = source.LinearMovement;

		//Always in the main file
		dest.seqgroup = 0;

		dest.animindex = sequenceAnimationIndices[i];

		dest.activity = source.Activity;
		dest.actweight = source.ActivityWeight;

		dest.bbmin = source.BBMin;
		dest.bbmax = source.BBMax;

		dest.entrynode = source.EntryNode;
		dest.exitnode = source.ExitNode;
		dest.nodeflags = source.NodeFlags;

		dest.nextseq = source.NextSequence;

		{
			dest.eventindex = buffer.size();
			dest.numevents = source.SortedEvents.size();

			auto events = AllocateBufferArray<mstudioevent_t>(buffer, source.SortedEvents.size());

			for (std::size_t e = 0; e < source.SortedEvents.size(); ++e)
			{
				const auto& sourceEvent = *source.SortedEvents[e];
				auto& destEvent = events[e];

				destEvent.frame = sourceEvent.Frame;
				destEvent.event = sourceEvent.EventId;
				destEvent.type = sourceEvent.Type;
				UTIL_CopyString(destEvent.options, sourceEvent.Options.c_str());
			}

			AlignBuffer(buffer);
		}

		{
			dest.pivotindex = buffer.size();
			dest.numpivots = source.Pivots.size();

			auto pivots = AllocateBufferArray<mstudiopivot_t>(buffer, source.Pivots.size());

			for (std::size_t p = 0; p < source.Pivots.size(); ++p)
			{
				const auto& sourcePivot = source.Pivots[p];
				auto& destPivot = pivots[p];

				destPivot.org = sourcePivot.Origin;
				destPivot.start = sourcePivot.Start;
				destPivot.end = sourcePivot.End;
			}

			AlignBuffer(buffer);
		}

		sequences.push_back(dest);
	}

	//Copy the finished sequences array
	std::memcpy(buffer.data() + header.seqindex, sequences.data(), sequences.size() * sizeof(mstudioseqdesc_t));
}

void ConvertSequenceGroupsFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.numseqgroups = studioModel.SequenceGroups.size();
	header.seqgroupindex = buffer.size();

	auto groups = AllocateBufferArray<mstudioseqgroup_t>(buffer, studioModel.SequenceGroups.size());

	//Only one group will ever exist at this point
	for (int i = 0; i < header.numseqgroups; ++i)
	{
		const auto& source = *studioModel.SequenceGroups[i];
		auto& dest = groups[i];

		UTIL_CopyString(dest.label, source.Label.c_str());
		dest.name[0] = '\0';
		dest.unused1 = 0;
		dest.unused2 = 0;
	}

	AlignBuffer(buffer);
}

void ConvertTransitionsFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.numtransitions = studioModel.Transitions.size();
	header.transitionindex = buffer.size();

	auto transitions = AllocateBufferArray<std::byte>(buffer, studioModel.Transitions.size() * studioModel.Transitions.size());

	for (int i = 0; i < header.numtransitions; ++i)
	{
		const auto& source = studioModel.Transitions[i];
		
		std::memcpy(transitions + (i * header.numtransitions), source.data(), header.numtransitions);
	}

	AlignBuffer(buffer);
}

void ConvertBodypartsFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.numbodyparts = studioModel.Bodyparts.size();
	header.bodypartindex = buffer.size();

	//Allocate the space for the sequences array, but don't write to it yet
	AllocateBufferArray<mstudiobodyparts_t>(buffer, studioModel.Bodyparts.size());

	std::vector<mstudiobodyparts_t> bodyparts;

	bodyparts.reserve(header.numbodyparts);

	std::size_t modelsOffset = buffer.size();

	//Allocate the entire models array upfront to match the compiler
	{
		std::size_t modelsCount = 0;

		for (int i = 0; i < header.numbodyparts; ++i)
		{
			const auto& source = *studioModel.Bodyparts[i];
			modelsCount += source.Models.size();
		}

		AllocateBufferArray<mstudiomodel_t>(buffer, modelsCount);
	}

	for (int i = 0; i < header.numbodyparts; ++i)
	{
		const auto& source = *studioModel.Bodyparts[i];

		mstudiobodyparts_t bodypart{};

		UTIL_CopyString(bodypart.name, source.Name.c_str());

		bodypart.nummodels = source.Models.size();
		bodypart.base = source.Base;
		bodypart.modelindex = modelsOffset;

		modelsOffset += bodypart.nummodels * sizeof(mstudiomodel_t);

		std::vector<mstudiomodel_t> models;

		models.reserve(source.Models.size());

		for (std::size_t m = 0; m < source.Models.size(); ++m)
		{
			const auto& sourceModel = source.Models[m];
			mstudiomodel_t destModel{};

			UTIL_CopyString(destModel.name, sourceModel.Name.c_str());

			{
				destModel.numverts = sourceModel.Vertices.size();
				destModel.vertinfoindex = buffer.size();

				auto vertexInfo = AllocateBufferArray<std::uint8_t>(buffer, destModel.numverts);

				for (std::size_t j = 0; j < sourceModel.Vertices.size(); ++j)
				{
					vertexInfo[j] = sourceModel.Vertices[j].Bone->ArrayIndex;
				}

				AlignBuffer(buffer);
			}

			if (studioModel.HasBoneWeights)
			{
				destModel.blendvertinfoindex = buffer.size();

				auto vertexWeights = AllocateBufferArray<mstudioboneweight_t>(buffer, destModel.numverts);

				for (std::size_t j = 0; j < sourceModel.Vertices.size(); ++j)
				{
					const auto& sourceVertex = sourceModel.Vertices[j];

					for (int k = 0; k < MaxStudioBoneWeights; ++k)
					{
						if (k < sourceVertex.NumWeights)
						{
							const auto& weight = sourceVertex.Weights[k];

							vertexWeights[j].bone[k] = static_cast<std::int8_t>(weight.Bone->ArrayIndex);
							vertexWeights[j].weight[k] = static_cast<std::uint8_t>(
								std::clamp(weight.Weight, 0.0f, 1.0f) * 255.0f);
						}
						else
						{
							vertexWeights[j].bone[k] = -1;
							vertexWeights[j].weight[k] = 0;
						}
					}
				}

				AlignBuffer(buffer);
			}

			{
				destModel.numnorms = sourceModel.Normals.size();
				destModel.norminfoindex = buffer.size();

				auto normalInfo = AllocateBufferArray<std::uint8_t>(buffer, destModel.numnorms);

				for (std::size_t j = 0; j < sourceModel.Normals.size(); ++j)
				{
					normalInfo[j] = sourceModel.Normals[j].Bone->ArrayIndex;
				}

				AlignBuffer(buffer);
			}

			if (studioModel.HasBoneWeights)
			{
				destModel.blendnorminfoindex = buffer.size();

				auto normalWeights = AllocateBufferArray<mstudioboneweight_t>(buffer, destModel.numnorms);

				for (std::size_t j = 0; j < sourceModel.Normals.size(); ++j)
				{
					const auto& sourceNormal = sourceModel.Normals[j];

					for (int k = 0; k < MaxStudioBoneWeights; ++k)
					{
						if (k < sourceNormal.NumWeights)
						{
							const auto& weight = sourceNormal.Weights[k];

							normalWeights[j].bone[k] = static_cast<std::int8_t>(weight.Bone->ArrayIndex);
							normalWeights[j].weight[k] = static_cast<std::uint8_t>(
								std::clamp(weight.Weight, 0.0f, 1.0f) * 255.0f);
						}
						else
						{
							normalWeights[j].bone[k] = -1;
							normalWeights[j].weight[k] = 0;
						}
					}
				}

				AlignBuffer(buffer);
			}

			{
				destModel.vertindex = buffer.size();

				auto vertices = AllocateBufferArray<glm::vec3>(buffer, destModel.numverts);

				for (std::size_t j = 0; j < sourceModel.Vertices.size(); ++j)
				{
					vertices[j] = sourceModel.Vertices[j].Vertex;
				}

				AlignBuffer(buffer);
			}

			{
				destModel.normindex = buffer.size();

				auto normals = AllocateBufferArray<glm::vec3>(buffer, destModel.numnorms);

				for (std::size_t j = 0; j < sourceModel.Normals.size(); ++j)
				{
					normals[j] = sourceModel.Normals[j].Vertex;
				}

				AlignBuffer(buffer);
			}

			{
				destModel.nummesh = sourceModel.Meshes.size();
				destModel.meshindex = buffer.size();

				AllocateBufferArray<mstudiomesh_t>(buffer, destModel.nummesh);

				std::vector<mstudiomesh_t> meshes;

				meshes.reserve(destModel.nummesh);

				for (int mesh = 0; mesh < sourceModel.Meshes.size(); ++mesh)
				{
					const auto& sourceMesh = sourceModel.Meshes[mesh];

					mstudiomesh_t destMesh{};

					destMesh.numtris = sourceMesh.NumTriangles;
					destMesh.skinref = sourceMesh.SkinRef;
					destMesh.numnorms = sourceMesh.NumNorms;
					destMesh.normindex = 0;

					destMesh.triindex = buffer.size();

					auto trianglesCmdBuffer = AllocateBufferArray<short>(buffer, sourceMesh.Triangles.size());

					std::memcpy(trianglesCmdBuffer, sourceMesh.Triangles.data(), sourceMesh.Triangles.size() * sizeof(short));

					AlignBuffer(buffer);

					meshes.push_back(destMesh);
				}

				std::memcpy(buffer.data() + destModel.meshindex, meshes.data(), meshes.size() * sizeof(mstudiomesh_t));
			}

			models.push_back(destModel);
		}

		std::memcpy(buffer.data() + bodypart.modelindex, models.data(), models.size() * sizeof(mstudiomodel_t));

		bodyparts.push_back(bodypart);
	}

	AlignBuffer(buffer);

	//Copy the finished bodyparts array
	std::memcpy(buffer.data() + header.bodypartindex, bodyparts.data(), bodyparts.size() * sizeof(mstudiobodyparts_t));
}

void ConvertTexturesFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.numtextures = studioModel.Textures.size();
	header.textureindex = buffer.size();

	//Initialized below
	AllocateBufferArray<mstudiotexture_t>(buffer, studioModel.Textures.size());
	AlignBuffer(buffer);

	header.numskinfamilies = studioModel.SkinFamilies.size();
	header.numskinref = !studioModel.SkinFamilies.empty() ? studioModel.SkinFamilies[0].size() : 0;
	header.skinindex = buffer.size();

	for (std::size_t i = 0; i < studioModel.SkinFamilies.size(); ++i)
	{
		const auto& source = studioModel.SkinFamilies[i];

		auto skinref = AllocateBufferArray<short>(buffer, source.size());

		for (std::size_t j = 0; j < source.size(); ++j)
		{
			skinref[j] = source[j];
		}
	}

	AlignBuffer(buffer);

	header.texturedataindex = buffer.size();

	for (int i = 0; i < header.numtextures; ++i)
	{
		const auto& source = *studioModel.Textures[i];

		{
			auto& dest = *(reinterpret_cast<mstudiotexture_t*>(buffer.data() + header.textureindex) + i);

			UTIL_CopyString(dest.name, source.Name.c_str());
			dest.flags = source.Flags;
			dest.width = source.Data.Width;
			dest.height = source.Data.Height;
			dest.index = buffer.size();
		}

		auto textureData = AllocateBufferArray<std::byte>(buffer, source.Data.Pixels.size() + sizeof(source.Data.Palette));

		std::memcpy(textureData, source.Data.Pixels.data(), source.Data.Pixels.size());
		std::memcpy(textureData + source.Data.Pixels.size(), source.Data.Palette.AsByteArray(), sizeof(source.Data.Palette));
	}

	AlignBuffer(buffer);
}
}

/**
*	@brief The initial size of the buffer used for conversion. Matches the compiler, helps to avoid constant reallocations.
*/
constexpr std::size_t StudioModelBufferSize = 16 * 1024 * 1024;

namespace
{
/**
*	@brief Writes the animated texture extension block (Xash3D).
*/
void ConvertAnimatedTexturesFromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	header.animextindex = 0;

	if (studioModel.AnimatedTextures.empty())
	{
		return;
	}

	header.animextindex = buffer.size();

	const std::size_t count = std::min<std::size_t>(studioModel.AnimatedTextures.size(),
		MAXSTUDIOANIMTEXTURES);

	// Allocate everything first: AllocateBufferArray may reallocate the buffer,
	// so the data is written through fresh offsets at the end.
	const std::size_t headerOffset = buffer.size();

	AllocateBufferArray<mstudioanimatedtextureheader_t>(buffer, 1);

	const std::size_t descriptorOffset = buffer.size();

	AllocateBufferArray<mstudioanimatedtexture_t>(buffer, count);

	std::vector<std::vector<int>> frameLists(count);
	std::vector<std::size_t> frameOffsets(count, 0);

	for (std::size_t i = 0; i < count; ++i)
	{
		frameLists[i] = studioModel.AnimatedTextures[i]->Frames;

		if (frameLists[i].size() > MAXSTUDIOANIMFRAMES)
		{
			frameLists[i].resize(MAXSTUDIOANIMFRAMES);
		}

		if (!frameLists[i].empty())
		{
			frameOffsets[i] = buffer.size();

			auto frameData = AllocateBufferArray<int>(buffer, frameLists[i].size());

			std::memcpy(frameData, frameLists[i].data(), sizeof(int) * frameLists[i].size());

			AlignBuffer(buffer);
		}
	}

	auto* blockHeader = reinterpret_cast<mstudioanimatedtextureheader_t*>(buffer.data() + headerOffset);

	blockHeader->magic = IDANIMTEXHEADER;
	blockHeader->version = STUDIO_ANIMTEX_VERSION;
	blockHeader->numanimated = static_cast<int>(count);

	auto* descriptors = reinterpret_cast<mstudioanimatedtexture_t*>(buffer.data() + descriptorOffset);

	for (std::size_t i = 0; i < count; ++i)
	{
		const auto& source = *studioModel.AnimatedTextures[i];

		descriptors[i] = mstudioanimatedtexture_t{};
		descriptors[i].framerate = source.FrameRate;
		descriptors[i].numframes = static_cast<int>(frameLists[i].size());
		descriptors[i].frameoffset = static_cast<int>(frameOffsets[i]);
		descriptors[i].textureindex = source.TextureIndex;
	}
}
} // namespace

void ConvertStudioHdr2FromEditable(const EditableStudioModel& studioModel, studiohdr_t& header, std::vector<std::byte>& buffer)
{
	if (!studioModel.IsXashModel && studioModel.PoseParameters.empty()
		&& studioModel.IKChains.empty() && studioModel.KeyValues.empty())
	{
		return;
	}

	studiohdr2_t hdr2{};
	hdr2 = studiohdr2_t{};

	if (!studioModel.PoseParameters.empty())
	{
		hdr2.numposeparameters = static_cast<int>(studioModel.PoseParameters.size());
		hdr2.poseparamindex = static_cast<int>(buffer.size());

		auto descs = AllocateBufferArray<mstudioposeparamdesc_t>(buffer, studioModel.PoseParameters.size());

		for (std::size_t i = 0; i < studioModel.PoseParameters.size(); ++i)
		{
			const auto& source = studioModel.PoseParameters[i];
			descs[i] = mstudioposeparamdesc_t{};
			UTIL_CopyString(descs[i].name, source.Name.c_str());
			descs[i].flags = source.Flags;
			descs[i].start = source.Start;
			descs[i].end = source.End;
			descs[i].loop = source.Loop;
		}

		AlignBuffer(buffer);
	}

	if (!studioModel.IKChains.empty())
	{
		std::vector<mstudioikchain_t> chains(studioModel.IKChains.size());

		for (std::size_t i = 0; i < studioModel.IKChains.size(); ++i)
		{
			const auto& source = studioModel.IKChains[i];
			auto& chain = chains[i];
			chain = mstudioikchain_t{};
			UTIL_CopyString(chain.name, source.Name.c_str());
			chain.linktype = source.LinkType;
			chain.numlinks = static_cast<int>(source.Links.size());

			if (!source.Links.empty())
			{
				chain.linkindex = static_cast<int>(buffer.size());
				auto links = AllocateBufferArray<mstudioiklink_t>(buffer, source.Links.size());
				for (std::size_t j = 0; j < source.Links.size(); ++j)
				{
					links[j] = mstudioiklink_t{};
					links[j].bone = source.Links[j].Bone;
					links[j].kneeDir = source.Links[j].KneeDir;
				}
				AlignBuffer(buffer);
			}
		}

		hdr2.numikchains = static_cast<int>(chains.size());
		hdr2.ikchainindex = static_cast<int>(buffer.size());
		auto destChains = AllocateBufferArray<mstudioikchain_t>(buffer, chains.size());
		std::memcpy(destChains, chains.data(), chains.size() * sizeof(mstudioikchain_t));
		AlignBuffer(buffer);
	}

	if (!studioModel.IKAutoplayLocks.empty())
	{
		hdr2.numikautoplaylocks = static_cast<int>(studioModel.IKAutoplayLocks.size());
		hdr2.ikautoplaylockindex = static_cast<int>(buffer.size());
		auto locks = AllocateBufferArray<mstudioiklock_t>(buffer, studioModel.IKAutoplayLocks.size());

		for (std::size_t i = 0; i < studioModel.IKAutoplayLocks.size(); ++i)
		{
			const auto& source = studioModel.IKAutoplayLocks[i];
			locks[i] = mstudioiklock_t{};
			locks[i].chain = source.Chain;
			locks[i].flPosWeight = source.PositionWeight;
			locks[i].flLocalQWeight = source.LocalQuatWeight;
			locks[i].flags = source.Flags;
		}

		AlignBuffer(buffer);
	}

	if (!studioModel.KeyValues.empty())
	{
		hdr2.keyvaluesize = static_cast<int>(studioModel.KeyValues.size());
		hdr2.keyvalueindex = static_cast<int>(buffer.size());
		auto keyValues = AllocateBufferArray<std::byte>(buffer, studioModel.KeyValues.size());
		std::memcpy(keyValues, studioModel.KeyValues.data(), studioModel.KeyValues.size());
		AlignBuffer(buffer);
	}

	header.soundtable = static_cast<int>(buffer.size());
	auto destHeader = AllocateBufferArray<studiohdr2_t>(buffer, 1);
	*destHeader = hdr2;
}

StudioModel ConvertFromEditable(const std::filesystem::path& fileName, const EditableStudioModel& studioModel)
{
	//Use a local header until all data is written, then write the header to the start of the buffer
	//This avoids having to reacquire the header pointer every time the buffer is reallocated
	studiohdr_t header{};

	std::memset(&header, 0, sizeof(header));

	std::vector<std::byte> buffer;

	buffer.reserve(StudioModelBufferSize);

	//Write dummy header
	WriteBytes(buffer, header);

	std::memcpy(&header.id, STUDIOMDL_HDR_ID, sizeof(header.id));
	header.version = STUDIO_VERSION;

	//Store only the filename itself. It's never used for file loading so it's not terribly important
	UTIL_CopyString(header.name, reinterpret_cast<const char*>(fileName.filename().u8string().c_str()));

	header.eyeposition = studioModel.EyePosition;
	header.min = studioModel.BoundingMin;
	header.max = studioModel.BoundingMax;
	header.bbmin = studioModel.ClippingMin;
	header.bbmax = studioModel.ClippingMax;
	header.flags = studioModel.Flags;

	if (studioModel.HasBoneWeights)
	{
		header.flags |= STUDIO_HAS_BONEWEIGHTS;
	}

	ConvertBonesFromEditable(studioModel, header, buffer);
	ConvertAttachmentsFromEditable(studioModel, header, buffer);
	ConvertHitboxesFromEditable(studioModel, header, buffer);

	{
		const auto animationIndices = ConvertAnimationsFromEditable(studioModel, header, buffer);
		ConvertSequencesFromEditable(studioModel, animationIndices, header, buffer);
	}

	ConvertSequenceGroupsFromEditable(studioModel, header, buffer);
	ConvertTransitionsFromEditable(studioModel, header, buffer);
	ConvertBodypartsFromEditable(studioModel, header, buffer);
	ConvertTexturesFromEditable(studioModel, header, buffer);
	ConvertAnimatedTexturesFromEditable(studioModel, header, buffer);
	ConvertStudioHdr2FromEditable(studioModel, header, buffer);

	header.length = buffer.size();

	//Copy completed header into buffer
	std::memcpy(buffer.data(), &header, sizeof(header));

	//Create standalone copy for transfer
	auto studioHeader = std::make_unique<std::byte[]>(buffer.size());

	std::memcpy(studioHeader.get(), buffer.data(), buffer.size());

	return StudioModel{StudioPtr<studiohdr_t>
	{
		reinterpret_cast<studiohdr_t*>(studioHeader.release()), buffer.size()},
		{},
		{},
		false
	};
}

bool IsXashModel(const StudioModel& studioModel)
{
	const auto header = studioModel.GetStudioHeader();

	// Xash models store the offset to the second header in this variable.
	// If it's not zero this is a Xash model.
	return header->soundtable != 0;
}

const char* ControlToString(const int iControl)
{
	switch (iControl)
	{
	case STUDIO_X:		return "X";
	case STUDIO_Y:		return "Y";
	case STUDIO_Z:		return "Z";
	case STUDIO_XR:		return "XR";
	case STUDIO_YR:		return "YR";
	case STUDIO_ZR:		return "ZR";
	case STUDIO_LX:		return "LX";
	case STUDIO_LY:		return "LY";
	case STUDIO_LZ:		return "LZ";
	case STUDIO_AX:		return "AX";
	case STUDIO_AY:		return "AY";
	case STUDIO_AZ:		return "AZ";
	case STUDIO_AXR:	return "AXR";
	case STUDIO_AYR:	return "AYR";
	case STUDIO_AZR:	return "AZR";

	default:			return nullptr;
	}
}

const char* ControlToStringDescription(const int iControl)
{
	switch (iControl)
	{
	case STUDIO_X:		return "Sequence motiontype flag: Zeroes out movement in the X axis\nBone controller type flag: Sets X offset";
	case STUDIO_Y:		return "Sequence motiontype flag: Zeroes out movement in the Y axis\nBone controller type flag: Sets Y offset";
	case STUDIO_Z:		return "Sequence motiontype flag: Zeroes out movement in the Z axis\nBone controller type flag: Sets Z offset";
	case STUDIO_XR:		return "Bone controller type flag: Sets X rotation\nSequence blendtype: Controls blending range clamping in the X axis";
	case STUDIO_YR:		return "Bone controller type flag: Sets Y rotation\nSequence blendtype: Controls blending range clamping in the Y axis";
	case STUDIO_ZR:		return "Bone controller type flag: Sets Z rotation\nSequence blendtype: Controls blending range clamping in the Z axis";
	case STUDIO_LX:		return "StudioMdl Compiler flag: Sets the sequence's last frame's X axis position to the first frame's position";
	case STUDIO_LY:		return "StudioMdl Compiler flag: Sets the sequence's last frame's Y axis position to the first frame's position";
	case STUDIO_LZ:		return "StudioMdl Compiler flag: Sets the sequence's last frame's Z axis position to the first frame's position";
	case STUDIO_AX:		return "StudioMdl Compiler flag: Extract relative movement distance between the first and current frame in the X axis (Unused)";
	case STUDIO_AY:		return "StudioMdl Compiler flag: Extract relative movement distance between the first and current frame in the Y axis (Unused)";
	case STUDIO_AZ:		return "StudioMdl Compiler flag: Extract relative movement distance between the first and current frame in the Z axis (Unused)";
	case STUDIO_AXR:	return "StudioMdl Compiler flag: Extract relative rotation distance between the first and current frame around the X axis (Unused)";
	case STUDIO_AYR:	return "StudioMdl Compiler flag: Extract relative rotation distance between the first and current frame around the Y axis (Unused)";
	case STUDIO_AZR:	return "StudioMdl Compiler flag: Extract relative rotation distance between the first and current frame around the Z axis (Unused)";

	default:			return nullptr;
	}
}

int StringToControl(const char* const pszString)
{
	assert(pszString);

	if (strcasecmp(pszString, "X") == 0) return STUDIO_X;
	if (strcasecmp(pszString, "Y") == 0) return STUDIO_Y;
	if (strcasecmp(pszString, "Z") == 0) return STUDIO_Z;
	if (strcasecmp(pszString, "XR") == 0) return STUDIO_XR;
	if (strcasecmp(pszString, "YR") == 0) return STUDIO_YR;
	if (strcasecmp(pszString, "ZR") == 0) return STUDIO_ZR;
	if (strcasecmp(pszString, "LX") == 0) return STUDIO_LX;
	if (strcasecmp(pszString, "LY") == 0) return STUDIO_LY;
	if (strcasecmp(pszString, "LZ") == 0) return STUDIO_LZ;
	if (strcasecmp(pszString, "AX") == 0) return STUDIO_AX;
	if (strcasecmp(pszString, "AY") == 0) return STUDIO_AY;
	if (strcasecmp(pszString, "AZ") == 0) return STUDIO_AZ;
	if (strcasecmp(pszString, "AXR") == 0) return STUDIO_AXR;
	if (strcasecmp(pszString, "AYR") == 0) return STUDIO_AYR;
	if (strcasecmp(pszString, "AZR") == 0) return STUDIO_AZR;

	return -1;
}
}
