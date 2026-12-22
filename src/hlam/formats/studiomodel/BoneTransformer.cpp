#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <glm/gtx/transform.hpp>

#include "formats/studiomodel/BoneTransformer.hpp"
#include "formats/studiomodel/EditableStudioModel.hpp"

#include "utility/mathlib.hpp"

namespace studiomdl
{
namespace
{
constexpr float Pi = 3.14159265358979323846f;

glm::vec3 Vec3FromVec4(const glm::vec4& v)
{
	return {v.x, v.y, v.z};
}

glm::quat QuatFromEngineVec4(const glm::vec4& v)
{
	// Engine quaternions are stored x, y, z, w; glm expects w, x, y, z.
	return glm::quat{v.w, v.x, v.y, v.z};
}

glm::quat QuatFromEngineArray(const float* v)
{
	return glm::quat{v[3], v[0], v[1], v[2]};
}

float SimpleSpline(float value)
{
	const float squared = value * value;
	return squared * (3.0f - (2.0f * value));
}

bool IsFiniteVec3(const glm::vec3& v)
{
	return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

glm::mat4x4 MatrixFromBasis(const glm::vec3& forward, const glm::vec3& right, const glm::vec3& up,
	const glm::vec3& origin = glm::vec3{0})
{
	glm::mat4x4 matrix{1.0f};
	matrix[0] = glm::vec4{forward, 0.0f};
	matrix[1] = glm::vec4{right, 0.0f};
	matrix[2] = glm::vec4{up, 0.0f};
	matrix[3] = glm::vec4{origin, 1.0f};
	return matrix;
}
}

const std::array<glm::mat4x4, MAXSTUDIOBONES>& BoneTransformer::SetUpBones(
	const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo)
{
	if (_lastModel != &studioModel)
	{
		_lastModel = &studioModel;

		for (auto& data : _jiggleData)
		{
			data = JiggleData{};
		}
	}

	int sequenceIndex = transformInfo.SequenceIndex;

	if (sequenceIndex != -1 && (sequenceIndex < -1 || sequenceIndex >= static_cast<int>(studioModel.Sequences.size())))
	{
		sequenceIndex = 0;
	}

	const StudioSequence emptySequence;

	TransformState& resultState = _transformStates[0];

	const StudioSequence* mainSequence = sequenceIndex != -1 ? studioModel.Sequences[sequenceIndex].get() : nullptr;

	if (mainSequence)
	{
		const float cycle = ComputeCycle(studioModel, transformInfo, *mainSequence);
		CalculateSequencePose(studioModel, transformInfo, *mainSequence, resultState, cycle);
		AccumulateAutoLayers(studioModel, transformInfo, *mainSequence, cycle, 1.0f, resultState, 0);
	}
	else
	{
		std::array<StudioAnimation, MAXSTUDIOBONES> dummyAnims;
		CalculateRotations(studioModel, transformInfo, emptySequence, dummyAnims.data(), resultState, 0, 0.0f);
	}

	// Autoplaying sequences are layered on top of the main pose.
	if (!studioModel.Sequences.empty() && sequenceIndex != -2)
	{
		for (std::size_t i = 0; i < studioModel.Sequences.size(); ++i)
		{
			const auto& sequence = *studioModel.Sequences[i];

			if (!(sequence.Flags & STUDIO_AUTOPLAY))
			{
				continue;
			}

			const float cps = sequence.NumFrames > 1
				? sequence.FPS / static_cast<float>(sequence.NumFrames - 1)
				: 0.0f;

			float cycle = transformInfo.Time * cps;
			cycle -= static_cast<float>(static_cast<int>(cycle));

			CalculateSequencePose(studioModel, transformInfo, sequence, _transformStates[1], cycle);
			AccumulateAutoLayers(studioModel, transformInfo, sequence, cycle, 1.0f, _transformStates[1], 0);
			AccumulateSequence(studioModel, sequence, _transformStates[1], resultState, 1.0f);
		}
	}

	for (std::size_t i = 0; i < studioModel.Bones.size(); ++i)
	{
		const auto& bone = *studioModel.Bones[i];

		const glm::mat4x4 bonematrix = glm::translate(resultState.Positions[i]) * glm::toMat4(resultState.Quaternions[i]);

		glm::mat4x4 world = bone.Parent
			? _modelBoneTransform[bone.Parent->ArrayIndex] * bonematrix
			: bonematrix;

		_modelBoneTransform[i] = world;

		if (studioModel.HasBoneInfo && i < studioModel.BoneInfo.size())
		{
			const auto& boneInfo = studioModel.BoneInfo[i];

			if ((bone.Flags & BONE_ALWAYS_PROCEDURAL)
				&& boneInfo.Procedural.Type != 0
				&& boneInfo.Procedural.Type != STUDIO_PROC_JIGGLE)
			{
				if (ApplyProceduralBone(studioModel, static_cast<int>(i), bone, boneInfo, _modelBoneTransform))
				{
					world = _modelBoneTransform[i];
				}
			}
			else if ((bone.Flags & BONE_JIGGLE_PROCEDURAL)
				&& boneInfo.ProcType == STUDIO_PROC_JIGGLE
				&& boneInfo.Procedural.Jiggle)
			{
				glm::mat4x4 boneMatrix = world;

				if (ApplyJiggleBone(transformInfo, static_cast<int>(i), boneInfo, world, boneMatrix))
				{
					_modelBoneTransform[i] = boneMatrix;
					world = boneMatrix;
				}
			}
		}

		// Apply scale to each root bone so only the model is scaled and mirrored, and not anything else in the scene.
		_boneTransform[i] = glm::scale(transformInfo.Scale) * _modelBoneTransform[i];
	}

	return _boneTransform;
}

float BoneTransformer::ComputeCycle(const EditableStudioModel& studioModel,
	const BoneTransformInfo& transformInfo, const StudioSequence& sequence)
{
	if (sequence.Flags & STUDIO_REALTIME)
	{
		const float cps = sequence.NumFrames > 1
			? sequence.FPS / static_cast<float>(sequence.NumFrames - 1)
			: 0.0f;
		float cycle = transformInfo.Time * cps;
		cycle -= std::floor(cycle);
		return cycle;
	}

	if (sequence.Flags & STUDIO_CYCLEPOSE)
	{
		const int poseIndex = sequence.CyclePoseIndex;

		if (transformInfo.PoseParameters && poseIndex >= 0 && poseIndex < transformInfo.NumPoseParameters)
		{
			float cycle = transformInfo.PoseParameters[poseIndex];

			if (sequence.Flags & STUDIO_LOOPING)
			{
				cycle -= std::floor(cycle);
			}

			return std::clamp(cycle, 0.0f, 1.0f);
		}

		return 0.0f;
	}

	float cycle = 0.0f;

	if (sequence.NumFrames > 1)
	{
		cycle = transformInfo.Frame / static_cast<float>(sequence.NumFrames - 1);
	}

	if (sequence.Flags & STUDIO_LOOPING)
	{
		cycle -= std::floor(cycle);
	}
	else
	{
		cycle = std::clamp(cycle, 0.0f, 1.0f);
	}

	return cycle;
}

void BoneTransformer::ComputeLocalPoseParameter(const EditableStudioModel& studioModel,
	const BoneTransformInfo& transformInfo, const StudioSequence& sequence,
	int localIndex, float& setting, int& index)
{
	setting = 0.0f;
	index = 0;

	if (!(sequence.Flags & STUDIO_BLENDPOSE))
	{
		if (localIndex >= 0 && localIndex < SequenceBlendCount)
		{
			setting = transformInfo.Blenders[localIndex] / 255.0f;
		}
		return;
	}

	if (localIndex < 0 || localIndex >= SequenceBlendCount)
	{
		return;
	}

	const int poseIndex = sequence.BlendData[localIndex].Type;

	if (poseIndex < 0 || poseIndex >= static_cast<int>(studioModel.PoseParameters.size())
		|| !transformInfo.PoseParameters || poseIndex >= transformInfo.NumPoseParameters)
	{
		return;
	}

	const auto& pose = studioModel.PoseParameters[poseIndex];

	float value = std::clamp(transformInfo.PoseParameters[poseIndex], 0.0f, 1.0f);

	const float range = pose.End - pose.Start;

	if (std::fabs(range) < 1e-6f)
	{
		return;
	}

	if (sequence.PoseKeyIndex == 0 || sequence.PoseKeys.empty()
		|| localIndex >= 2 || sequence.GroupSize[0] == 0)
	{
		const float localStart = (sequence.BlendData[localIndex].Start - pose.Start) / range;
		const float localEnd = (sequence.BlendData[localIndex].End - pose.Start) / range;
		const float localRange = localEnd - localStart;

		if (std::fabs(localRange) < 1e-6f)
		{
			setting = 0.0f;
			return;
		}

		setting = std::clamp((value - localStart) / localRange, 0.0f, 1.0f);

		const int groupSize = sequence.GroupSize[localIndex];

		if (groupSize > 2)
		{
			index = static_cast<int>(setting * (groupSize - 1));

			if (index >= groupSize - 1)
			{
				index = groupSize - 2;
			}

			if (index < 0)
			{
				index = 0;
			}

			setting = std::clamp(setting * (groupSize - 1) - index, 0.0f, 1.0f);
		}
		return;
	}

	// Piecewise linear pose keys. The engine indexes them as
	// poseKey[param * groupsize[0] + animation].
	const float localValue = value * range + pose.Start;
	const int groupSize = sequence.GroupSize[localIndex];
	const int stride = sequence.GroupSize[0];

	auto getKey = [&](int keyIndex) -> float
	{
		const std::size_t offset = static_cast<std::size_t>(localIndex * stride + keyIndex);

		if (offset < sequence.PoseKeys.size())
		{
			return sequence.PoseKeys[offset];
		}

		return localValue;
	};

	index = 0;

	if (groupSize > 1)
	{
		for (int i = 0; i < groupSize - 1; ++i)
		{
			const float a = getKey(i);
			const float b = getKey(i + 1);
			const float denom = b - a;

			if (denom != 0.0f && localValue <= b + 1e-6f)
			{
				index = i;
				setting = std::clamp((localValue - a) / denom, 0.0f, 1.0f);
				return;
			}
		}

		index = std::max(0, groupSize - 2);
		const float a = getKey(index);
		const float b = getKey(index + 1);
		const float denom = b - a;
		setting = denom != 0.0f ? std::clamp((localValue - a) / denom, 0.0f, 1.0f) : 1.0f;
	}
}

void BoneTransformer::CalculateSequencePose(
	const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
	const StudioSequence& sequence, TransformState& transformState, float cycle) const
{
	if (sequence.Flags & STUDIO_LOOPING)
	{
		cycle -= std::floor(cycle);
	}
	else
	{
		cycle = std::clamp(cycle, 0.0f, 1.0f);
	}

	int frame = 0;
	float s = 0.0f;

	if (sequence.NumFrames > 1)
	{
		const float frameValue = cycle * static_cast<float>(sequence.NumFrames - 1);
		frame = static_cast<int>(std::floor(frameValue));

		if (frame < 0)
		{
			frame = 0;
		}
		else if (frame > sequence.NumFrames - 1)
		{
			frame = sequence.NumFrames - 1;
		}

		s = frameValue - frame;

		if (frame >= sequence.NumFrames - 1)
		{
			s = 0.0f;
		}
	}

	std::array<StudioAnimation, MAXSTUDIOBONES> dummyAnims;

	auto calc = [&](std::size_t blendIndex, TransformState& state)
	{
		if (blendIndex < sequence.AnimationBlends.size())
		{
			CalculateRotations(studioModel, transformInfo, sequence,
				sequence.AnimationBlends[blendIndex].data(), state, frame, s);
		}
		else
		{
			CalculateRotations(studioModel, transformInfo, sequence, dummyAnims.data(), state, frame, s);
		}
	};

	const std::vector<float>* boneWeights = sequence.BoneWeights.empty() ? nullptr : &sequence.BoneWeights;

	if (sequence.AnimationBlends.empty())
	{
		CalculateRotations(studioModel, transformInfo, sequence, dummyAnims.data(), transformState, frame, s);
		return;
	}

	if (!(sequence.Flags & STUDIO_BLENDPOSE))
	{
		const std::size_t blendCount = sequence.AnimationBlends.size();

		if (blendCount == 9)
		{
			TransformState states[4]{};

			const double blendX = static_cast<double>(transformInfo.Blenders[0]);
			const double blendY = static_cast<double>(transformInfo.Blenders[1]);

			double interpolantX;
			double interpolantY;

			auto calc4 = [&](std::size_t a, std::size_t b, std::size_t c, std::size_t d)
			{
				calc(a, states[0]);
				calc(b, states[1]);
				calc(c, states[2]);
				calc(d, states[3]);
			};

			if (blendX > 127.0)
			{
				interpolantX = (blendX - 127.0) * 2;

				if (blendY > 127.0)
				{
					interpolantY = (blendY - 127.0) * 2;
					calc4(4, 5, 7, 8);
				}
				else
				{
					interpolantY = blendY * 2;
					calc4(1, 2, 4, 5);
				}
			}
			else
			{
				interpolantX = blendX * 2;

				if (blendY <= 127.0)
				{
					interpolantY = blendY * 2;
					calc4(0, 1, 3, 4);
				}
				else
				{
					interpolantY = (blendY - 127.0) * 2;
					calc4(3, 4, 6, 7);
				}
			}

			const float normalizedX = static_cast<float>(interpolantX / 255.0);
			SlerpBones(studioModel, normalizedX, states[1], states[0], boneWeights);
			SlerpBones(studioModel, normalizedX, states[3], states[2], boneWeights);

			const float normalizedY = static_cast<float>(interpolantY / 255.0);
			SlerpBones(studioModel, normalizedY, states[2], states[0], boneWeights);

			transformState = states[0];
			return;
		}

		TransformState state0{};
		TransformState state1{};
		TransformState state2{};
		TransformState state3{};

		calc(0, state0);

		if (blendCount > 1)
		{
			calc(1, state1);
			SlerpBones(studioModel, transformInfo.Blenders[0] / 255.0f, state1, state0, boneWeights);

			if (blendCount > 3)
			{
				calc(2, state2);
				calc(3, state3);

				SlerpBones(studioModel, transformInfo.Blenders[0] / 255.0f, state3, state2, boneWeights);
				SlerpBones(studioModel, transformInfo.Blenders[1] / 255.0f, state2, state0, boneWeights);
			}
		}

		transformState = state0;
		return;
	}

	// Source style pose parameter blending.
	float s0 = 0.0f;
	float s1 = 0.0f;
	int i0 = 0;
	int i1 = 0;

	ComputeLocalPoseParameter(studioModel, transformInfo, sequence, 0, s0, i0);
	ComputeLocalPoseParameter(studioModel, transformInfo, sequence, 1, s1, i1);

	const std::size_t blendCount = sequence.AnimationBlends.size();

	if (blendCount == 1)
	{
		calc(0, transformState);
		return;
	}

	const int groupSizeX = sequence.GroupSize[0] > 0 ? sequence.GroupSize[0] : 2;
	const int groupSizeY = sequence.GroupSize[1] > 0 ? sequence.GroupSize[1] : 1;

	auto animIndex = [&](int x, int y) -> std::size_t
	{
		x = std::clamp(x, 0, groupSizeX - 1);
		y = std::clamp(y, 0, groupSizeY - 1);

		const int index = x + (groupSizeX * y);

		if (index < 0)
		{
			return 0;
		}

		return std::min<std::size_t>(static_cast<std::size_t>(index), blendCount - 1);
	};

	TransformState state0{};
	TransformState state1{};
	TransformState state2{};
	TransformState state3{};

	calc(animIndex(i0, i1), state0);

	if (s0 > 0.0001f || i0 + 1 < groupSizeX)
	{
		calc(animIndex(i0 + 1, i1), state1);
		SlerpBones(studioModel, s0, state1, state0, boneWeights);
	}

	if (s1 > 0.0001f || i1 + 1 < groupSizeY)
	{
		calc(animIndex(i0, i1 + 1), state2);

		if (s0 > 0.0001f || i0 + 1 < groupSizeX)
		{
			calc(animIndex(i0 + 1, i1 + 1), state3);
			SlerpBones(studioModel, s0, state3, state2, boneWeights);
		}

		SlerpBones(studioModel, s1, state2, state0, boneWeights);
	}

	transformState = state0;
}

void BoneTransformer::CalculateRotations(
	const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
	const StudioSequence& sequence, const StudioAnimation* anims, TransformState& transformState,
	int frame, float s)
{
	// add in programatic controllers
	std::array<float, MAXSTUDIOCONTROLLERS> boneAdjust{};
	CalculateBoneAdjust(studioModel, transformInfo, boneAdjust);

	const bool delta = (sequence.Flags & STUDIO_DELTA) != 0;

	for (std::size_t i = 0; i < studioModel.Bones.size(); ++i)
	{
		const auto& bone = *studioModel.Bones[i];
		const auto& anim = anims[i];

		const glm::quat* alignment = nullptr;

		if (studioModel.HasBoneInfo && i < studioModel.BoneInfo.size()
			&& (bone.Flags & BONE_FIXED_ALIGNMENT))
		{
			alignment = &studioModel.BoneInfo[i].Alignment;
		}

		CalculateBoneQuaternion(frame, s, bone, anim, boneAdjust, delta, alignment, transformState.Quaternions[i]);
		CalculateBonePosition(frame, s, bone, anim, boneAdjust, delta, transformState.Positions[i]);
	}

	if (sequence.MotionBone >= 0 && static_cast<std::size_t>(sequence.MotionBone) < studioModel.Bones.size())
	{
		if (sequence.MotionType & STUDIO_X)
		{
			transformState.Positions[sequence.MotionBone][0] = 0.0f;
		}

		if (sequence.MotionType & STUDIO_Y)
		{
			transformState.Positions[sequence.MotionBone][1] = 0.0f;
		}

		if (sequence.MotionType & STUDIO_Z)
		{
			transformState.Positions[sequence.MotionBone][2] = 0.0f;
		}
	}
}

void BoneTransformer::CalculateBoneAdjust(
	const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
	std::array<float, MAXSTUDIOCONTROLLERS>& boneAdjust)
{
	for (std::size_t j = 0; j < studioModel.BoneControllers.size() && j < boneAdjust.size(); ++j)
	{
		const auto& boneController = *studioModel.BoneControllers[j];

		const auto i = boneController.Index;

		float value;

		if (i <= 3)
		{
			// check for 360% wrapping
			if (boneController.Type & STUDIO_RLOOP)
			{
				value = transformInfo.Controllers[i] * (360.0 / 256.0) + boneController.Start;
			}
			else
			{
				value = std::clamp(transformInfo.Controllers[i] / 255.0, 0.0, 1.0);
				value = (1.0 - value) * boneController.Start + value * boneController.End;
			}
		}
		else
		{
			value = std::min(1.0, transformInfo.Mouth / 64.0);
			value = (1.0 - value) * boneController.Start + value * boneController.End;
		}

		switch (boneController.Type & STUDIO_TYPES)
		{
		case STUDIO_XR:
		case STUDIO_YR:
		case STUDIO_ZR:
			boneAdjust[j] = static_cast<float>(value * (Pi / 180.0));
			break;
		case STUDIO_X:
		case STUDIO_Y:
		case STUDIO_Z:
			boneAdjust[j] = static_cast<float>(value);
			break;
		}
	}
}

void BoneTransformer::CalculateBoneQuaternion(
	const int frame, const float s, const StudioBone& bone, const StudioAnimation& anim,
	const std::array<float, MAXSTUDIOCONTROLLERS>& boneAdjust, bool delta,
	const glm::quat* alignment, glm::quat& q)
{
	glm::vec3 angle1{}, angle2{};

	for (std::size_t j = 0; j < 3; ++j)
	{
		const auto& axis = bone.Axes[j + 3];

		const float defaultValue = delta ? 0.0f : axis.Value;

		if (anim.Data[j + 3].empty())
		{
			angle2[j] = angle1[j] = defaultValue;
		}
		else
		{
			auto panimvalue = anim.Data[j + 3].data();
			auto k = frame;

			while (panimvalue->num.total <= k)
			{
				k -= panimvalue->num.total;
				panimvalue += panimvalue->num.valid + 1;
			}

			// Bah, missing blend!
			if (panimvalue->num.valid > k)
			{
				angle1[j] = panimvalue[k + 1].value;

				if (panimvalue->num.valid > k + 1)
				{
					angle2[j] = panimvalue[k + 2].value;
				}
				else
				{
					if (panimvalue->num.total > k + 1)
					{
						angle2[j] = angle1[j];
					}
					else
					{
						angle2[j] = panimvalue[panimvalue->num.valid + 2].value;
					}
				}
			}
			else
			{
				angle1[j] = panimvalue[panimvalue->num.valid].value;

				if (panimvalue->num.total > k + 1)
				{
					angle2[j] = angle1[j];
				}
				else
				{
					angle2[j] = panimvalue[panimvalue->num.valid + 2].value;
				}
			}

			angle1[j] = defaultValue + angle1[j] * axis.Scale;
			angle2[j] = defaultValue + angle2[j] * axis.Scale;
		}

		if (axis.Controller)
		{
			angle1[j] += boneAdjust[axis.Controller->ArrayIndex];
			angle2[j] += boneAdjust[axis.Controller->ArrayIndex];
		}
	}

	if (!VectorCompare(angle1, angle2))
	{
		const glm::quat q1{angle1};
		const glm::quat q2{angle2};

		q = glm::slerp(q1, q2, s);
	}
	else
	{
		q = glm::quat{angle1};
	}

	if (alignment && glm::dot(q, *alignment) < 0.0f)
	{
		q = -q;
	}
}

void BoneTransformer::CalculateBonePosition(
	const int frame, const float s, const StudioBone& bone, const StudioAnimation& anim,
	const std::array<float, MAXSTUDIOCONTROLLERS>& boneAdjust, bool delta, glm::vec3& pos)
{
	for (std::size_t j = 0; j < 3; ++j)
	{
		const auto& axis = bone.Axes[j];

		pos[j] = delta ? 0.0f : axis.Value; // default

		if (!anim.Data[j].empty())
		{
			auto panimvalue = anim.Data[j].data();

			auto k = frame;

			// find span of values that includes the frame we want
			while (panimvalue->num.total <= k)
			{
				k -= panimvalue->num.total;
				panimvalue += panimvalue->num.valid + 1;
			}

			// if we're inside the span
			if (panimvalue->num.valid > k)
			{
				// and there's more data in the span
				if (panimvalue->num.valid > k + 1)
				{
					pos[j] += (panimvalue[k + 1].value * (1.0 - s) + s * panimvalue[k + 2].value) * axis.Scale;
				}
				else
				{
					pos[j] += panimvalue[k + 1].value * axis.Scale;
				}
			}
			else
			{
				// are we at the end of the repeating values section and there's another section with data?
				if (panimvalue->num.total <= k + 1)
				{
					pos[j] += (panimvalue[panimvalue->num.valid].value * (1.0 - s) + s * panimvalue[panimvalue->num.valid + 2].value) * axis.Scale;
				}
				else
				{
					pos[j] += panimvalue[panimvalue->num.valid].value * axis.Scale;
				}
			}
		}

		if (axis.Controller)
		{
			pos[j] += boneAdjust[axis.Controller->ArrayIndex];
		}
	}
}

void BoneTransformer::SlerpBones(
	const EditableStudioModel& studioModel, float s, const TransformState& fromState, TransformState& toState,
	const std::vector<float>* boneWeights)
{
	s = std::clamp(s, 0.0f, 1.0f);

	for (std::size_t i = 0; i < studioModel.Bones.size(); ++i)
	{
		float weight = s;

		if (boneWeights && i < boneWeights->size())
		{
			weight *= std::clamp((*boneWeights)[i], 0.0f, 1.0f);
		}

		if (weight <= 0.0f)
		{
			continue;
		}

		weight = std::clamp(weight, 0.0f, 1.0f);

		toState.Quaternions[i] = glm::slerp(toState.Quaternions[i], fromState.Quaternions[i], weight);
		toState.Positions[i] = toState.Positions[i] * (1.0f - weight) + fromState.Positions[i] * weight;
	}
}

void BoneTransformer::AccumulateSequence(
	const EditableStudioModel& studioModel, const StudioSequence& sequence,
	const TransformState& sourceState, TransformState& destinationState, float weight) const
{
	weight = std::clamp(weight, 0.0f, 1.0f);

	const std::vector<float>* boneWeights = sequence.BoneWeights.empty() ? nullptr : &sequence.BoneWeights;
	const bool delta = (sequence.Flags & STUDIO_DELTA) != 0;

	for (std::size_t i = 0; i < studioModel.Bones.size(); ++i)
	{
		float boneWeight = weight;

		if (boneWeights && i < boneWeights->size())
		{
			boneWeight *= std::clamp((*boneWeights)[i], 0.0f, 1.0f);
		}

		if (boneWeight <= 0.0f)
		{
			continue;
		}

		boneWeight = std::clamp(boneWeight, 0.0f, 1.0f);

		if (delta)
		{
			destinationState.Positions[i] += sourceState.Positions[i] * boneWeight;

			glm::quat sourceQ = sourceState.Quaternions[i];
			glm::quat destinationQ = destinationState.Quaternions[i];

			if (glm::dot(destinationQ, sourceQ) < 0.0f)
			{
				sourceQ = -sourceQ;
			}

			if (sequence.Flags & STUDIO_POST)
			{
				destinationState.Quaternions[i] = glm::normalize(destinationQ * glm::slerp(glm::quat{1, 0, 0, 0}, sourceQ, boneWeight));
			}
			else
			{
				destinationState.Quaternions[i] = glm::normalize(glm::mix(destinationQ, sourceQ, boneWeight));
			}
		}
		else
		{
			destinationState.Quaternions[i] = glm::slerp(destinationState.Quaternions[i], sourceState.Quaternions[i], boneWeight);
			destinationState.Positions[i] = glm::mix(destinationState.Positions[i], sourceState.Positions[i], boneWeight);
		}
	}
}

void BoneTransformer::AccumulateAutoLayers(
	const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
	const StudioSequence& sequence, float cycle, float weight, TransformState& state, int depth) const
{
	if (depth > 4)
	{
		return;
	}

	for (const auto& layer : sequence.AutoLayers)
	{
		if (layer.Sequence < 0 || layer.Sequence >= static_cast<int>(studioModel.Sequences.size()))
		{
			continue;
		}

		float layerCycle = cycle;
		float layerWeight = weight;

		if (layer.Start != layer.End)
		{
			float s = 1.0f;
			float index;

			if (!(layer.Flags & STUDIO_AL_POSE))
			{
				index = cycle;
			}
			else
			{
				const int poseIndex = layer.Pose;

				if (poseIndex >= 0 && poseIndex < static_cast<int>(studioModel.PoseParameters.size())
					&& transformInfo.PoseParameters && poseIndex < transformInfo.NumPoseParameters)
				{
					const auto& pose = studioModel.PoseParameters[poseIndex];
					const float poseValue = std::clamp(transformInfo.PoseParameters[poseIndex], 0.0f, 1.0f);
					index = poseValue * (pose.End - pose.Start) + pose.Start;
				}
				else
				{
					index = 0.0f;
				}
			}

			if (index < layer.Start || index >= layer.End)
			{
				continue;
			}

			if (index < layer.Peak && layer.Start != layer.Peak)
			{
				s = (index - layer.Start) / (layer.Peak - layer.Start);
			}
			else if (index > layer.Tail && layer.End != layer.Tail)
			{
				s = (layer.End - index) / (layer.End - layer.Tail);
			}

			s = std::clamp(s, 0.0f, 1.0f);

			if (layer.Flags & STUDIO_AL_SPLINE)
			{
				s = SimpleSpline(s);
			}

			if ((layer.Flags & STUDIO_AL_XFADE) && index > layer.Tail)
			{
				const float denom = 1.0f - weight + s * weight;
				layerWeight = denom > 1e-6f ? (s * weight) / denom : 0.0f;
			}
			else if (layer.Flags & STUDIO_AL_NOBLEND)
			{
				layerWeight = s;
			}
			else
			{
				layerWeight = weight * s;
			}

			if (!(layer.Flags & STUDIO_AL_POSE))
			{
				layerCycle = (cycle - layer.Start) / (layer.End - layer.Start);
			}
		}

		if (layerWeight <= 0.0f)
		{
			continue;
		}

		const auto& layerSequence = *studioModel.Sequences[layer.Sequence];

		TransformState layerState{};
		CalculateSequencePose(studioModel, transformInfo, layerSequence, layerState, layerCycle);

		TransformState layerWithLayers = layerState;
		if (depth + 1 <= 4)
		{
			AccumulateAutoLayers(studioModel, transformInfo, layerSequence, layerCycle, 1.0f, layerWithLayers, depth + 1);
		}

		AccumulateSequence(studioModel, layerSequence, layerWithLayers, state, layerWeight);
	}
}

bool BoneTransformer::ApplyProceduralBone(const EditableStudioModel& studioModel, int boneIndex,
	const StudioBone& bone, const StudioBoneInfo& boneInfo,
	std::array<glm::mat4x4, MAXSTUDIOBONES>& boneWorld) const
{
	const auto& proc = boneInfo.Procedural;

	switch (proc.Type)
	{
	case STUDIO_PROC_AXISINTERP:
	{
		if (!proc.AxisInterp)
		{
			return false;
		}

		const auto& axisInterp = *proc.AxisInterp;

		if (axisInterp.control < 0 || axisInterp.control >= static_cast<int>(studioModel.Bones.size())
			|| axisInterp.axis < 0 || axisInterp.axis > 2)
		{
			return false;
		}

		const auto& controlBone = *studioModel.Bones[axisInterp.control];
		glm::vec3 controlVector = Vec3FromVec4(boneWorld[boneIndex][axisInterp.axis]);

		if (controlBone.Parent)
		{
			const glm::mat3 parentRotation = glm::mat3(boneWorld[controlBone.Parent->ArrayIndex]);
			controlVector = glm::inverse(parentRotation) * controlVector;
		}

		float a1 = controlVector.x;
		float a2 = controlVector.y;
		float a3 = controlVector.z;

		int index1;
		if (a1 >= 0.0f) { index1 = 0; }
		else { a1 = -a1; index1 = 1; }

		int index2;
		if (a2 >= 0.0f) { index2 = 2; }
		else { a2 = -a2; index2 = 3; }

		int index3;
		if (a3 >= 0.0f) { index3 = 4; }
		else { a3 = -a3; index3 = 5; }

		if (a1 + a2 <= 0.0f)
		{
			return false;
		}

		const float total = a1 + a2 + a3;

		if (total <= 1e-8f)
		{
			return false;
		}

		const float t = 1.0f / total;

		const glm::quat q1 = QuatFromEngineVec4(axisInterp.quat[index1]);
		const glm::quat q2 = QuatFromEngineVec4(axisInterp.quat[index2]);
		const glm::quat q3 = QuatFromEngineVec4(axisInterp.quat[index3]);

		const glm::quat tmp = glm::slerp(q2, q1, a1 / (a1 + a2));
		glm::quat resultQuat = glm::slerp(tmp, q3, a3 * t);

		if (glm::dot(resultQuat, resultQuat) < 1e-12f)
		{
			resultQuat = glm::quat{1, 0, 0, 0};
		}
		else
		{
			resultQuat = glm::normalize(resultQuat);
		}

		const glm::vec3 resultPos =
			axisInterp.pos[index1] * (a1 * t) +
			axisInterp.pos[index2] * (a2 * t) +
			axisInterp.pos[index3] * (a3 * t);

		const glm::mat4x4 local = glm::translate(resultPos) * glm::toMat4(resultQuat);

		boneWorld[boneIndex] = bone.Parent
			? boneWorld[bone.Parent->ArrayIndex] * local
			: local;

		return true;
	}

	case STUDIO_PROC_QUATINTERP:
	{
		if (!proc.QuatInterp || proc.QuatTriggers.empty())
		{
			return false;
		}

		const auto& quatInterp = *proc.QuatInterp;

		if (quatInterp.control < 0 || quatInterp.control >= static_cast<int>(studioModel.Bones.size()))
		{
			return false;
		}

		const auto& controlBone = *studioModel.Bones[quatInterp.control];

		if (!controlBone.Parent)
		{
			return false;
		}

		const glm::mat4x4 controlMatrix =
			glm::inverse(boneWorld[controlBone.Parent->ArrayIndex]) * boneWorld[quatInterp.control];

		glm::quat source = glm::quat_cast(glm::mat3(controlMatrix));

		std::vector<float> weights(proc.QuatTriggers.size(), 0.0f);
		float scale = 0.0f;

		for (std::size_t i = 0; i < proc.QuatTriggers.size(); ++i)
		{
			const auto& trigger = proc.QuatTriggers[i];
			const glm::quat triggerQuat = QuatFromEngineVec4(trigger.trigger);

			const float dotValue = std::clamp(std::fabs(glm::dot(triggerQuat, source)), 0.0f, 1.0f);
			const float weight = std::max(0.0f, 1.0f - (2.0f * std::acos(dotValue) * trigger.inv_tolerance));
			weights[i] = weight;
			scale += weight;
		}

		if (scale <= 0.001f)
		{
			return false;
		}

		bool hasTrigger = false;

		for (const float weight : weights)
		{
			if (weight != 0.0f)
			{
				hasTrigger = true;
				break;
			}
		}

		if (!hasTrigger)
		{
			return false;
		}

		const float invScale = 1.0f / scale;

		glm::quat resultQuat{0, 0, 0, 0};
		glm::vec3 resultPos{0};

		for (std::size_t i = 0; i < proc.QuatTriggers.size(); ++i)
		{
			if (weights[i] == 0.0f)
			{
				continue;
			}

			const float s = weights[i] * invScale;
			const auto& trigger = proc.QuatTriggers[i];
			const glm::quat triggerQuat = QuatFromEngineVec4(trigger.quat);

			if (glm::dot(resultQuat, triggerQuat) < 0.0f)
			{
				resultQuat -= triggerQuat * s;
			}
			else
			{
				resultQuat += triggerQuat * s;
			}

			resultPos += trigger.pos * s;
		}

		if (glm::dot(resultQuat, resultQuat) < 1e-12f)
		{
			resultQuat = glm::quat{1, 0, 0, 0};
		}
		else
		{
			resultQuat = glm::normalize(resultQuat);
		}

		const glm::mat4x4 local = glm::translate(resultPos) * glm::toMat4(resultQuat);

		boneWorld[boneIndex] = bone.Parent
			? boneWorld[bone.Parent->ArrayIndex] * local
			: local;

		return true;
	}

	case STUDIO_PROC_AIMATBONE:
	case STUDIO_PROC_AIMATATTACH:
	{
		if (!proc.AimAt)
		{
			return false;
		}

		const auto& aimAt = *proc.AimAt;

		if (aimAt.parent < 0 || aimAt.parent >= static_cast<int>(studioModel.Bones.size()))
		{
			return false;
		}

		glm::vec3 aimAtWorldPosition;

		if (proc.Type == STUDIO_PROC_AIMATATTACH)
		{
			if (aimAt.aim < 0 || aimAt.aim >= static_cast<int>(studioModel.Attachments.size()))
			{
				return false;
			}

			const auto& attachment = *studioModel.Attachments[aimAt.aim];

			if (!attachment.Bone || attachment.Bone->ArrayIndex < 0
				|| attachment.Bone->ArrayIndex >= static_cast<int>(studioModel.Bones.size()))
			{
				return false;
			}

			aimAtWorldPosition = Vec3FromVec4(
				boneWorld[attachment.Bone->ArrayIndex] * glm::vec4{attachment.Origin, 1.0f});
		}
		else
		{
			if (aimAt.aim < 0 || aimAt.aim >= static_cast<int>(studioModel.Bones.size()))
			{
				return false;
			}

			aimAtWorldPosition = Vec3FromVec4(boneWorld[aimAt.aim][3]);
		}

		const glm::mat4x4 parentSpace = boneWorld[aimAt.parent];
		const glm::vec3 aimWorldPosition = Vec3FromVec4(parentSpace * glm::vec4{aimAt.basepos, 1.0f});

		const glm::vec3 userAimVector = aimAt.aimvector;
		const glm::vec3 userUpVector = aimAt.upvector;

		const glm::quat baseQuat = boneInfo.AlignedQuat;
		const glm::mat4x4 boneLocalToWorld = parentSpace * (glm::translate(aimAt.basepos) * glm::toMat4(baseQuat));

		glm::vec3 aimVector = aimAtWorldPosition - aimWorldPosition;
		const float aimLength = glm::length(aimVector);

		if (aimLength > 1e-8f)
		{
			aimVector /= aimLength;
		}
		else
		{
			aimVector = glm::vec3{0, 0, 1};
		}

		const glm::vec3 userAim = glm::length(userAimVector) > 1e-8f
			? glm::normalize(userAimVector)
			: glm::vec3{0, 0, 1};

		glm::vec3 axis = glm::cross(userAim, aimVector);
		const float axisLength = glm::length(axis);

		if (axisLength > 1e-8f)
		{
			axis /= axisLength;
		}
		else
		{
			axis = glm::vec3{1, 0, 0};
		}

		const float angle = std::acos(std::clamp(glm::dot(userAim, aimVector), -1.0f, 1.0f));
		const glm::quat aimRotation = glm::angleAxis(angle, axis);

		glm::quat boneRotation = aimRotation;

		if (1.0f - std::fabs(glm::dot(userUpVector, userAimVector)) > 1e-6f)
		{
			const glm::mat3 aimRotationMatrix = glm::mat3(glm::toMat4(aimRotation));
			const glm::vec3 tmpUp = aimRotationMatrix * userUpVector;
			glm::vec3 pUp = tmpUp - aimVector * glm::dot(aimVector, tmpUp);

			if (glm::length(pUp) > 1e-8f)
			{
				pUp = glm::normalize(pUp);
			}

			const glm::vec3 tmpParentUp = glm::mat3(boneLocalToWorld) * userUpVector;
			glm::vec3 pParentUp = tmpParentUp - aimVector * glm::dot(aimVector, tmpParentUp);

			if (glm::length(pParentUp) > 1e-8f)
			{
				pParentUp = glm::normalize(pParentUp);
			}

			float upAngle;
			glm::vec3 upAxis;

			if (1.0f - std::fabs(glm::dot(pUp, pParentUp)) > 1e-6f)
			{
				upAngle = std::acos(std::clamp(glm::dot(pUp, pParentUp), -1.0f, 1.0f));
				upAxis = glm::cross(pUp, pParentUp);
			}
			else
			{
				upAngle = 0.0f;
				upAxis = pUp;
			}

			const float upAxisLength = glm::length(upAxis);

			if (upAxisLength > 1e-8f)
			{
				upAxis /= upAxisLength;
			}
			else
			{
				upAxis = glm::vec3{1, 0, 0};
			}

			const glm::quat upRotation = glm::angleAxis(upAngle, upAxis);
			boneRotation = upRotation * aimRotation;
		}

		boneWorld[boneIndex] = glm::translate(aimWorldPosition) * glm::toMat4(boneRotation);

		return true;
	}

	default:
		return false;
	}
}

bool BoneTransformer::ApplyJiggleBone(const BoneTransformInfo& transformInfo, int boneIndex,
	const StudioBoneInfo& boneInfo, const glm::mat4x4& goalMatrix, glm::mat4x4& boneMatrix)
{
	const auto& jiggleInfo = *boneInfo.Procedural.Jiggle;

	const glm::vec3 goalBasePosition = Vec3FromVec4(goalMatrix[3]);
	const glm::vec3 goalForward = Vec3FromVec4(goalMatrix[2]);
	const glm::vec3 goalUp = Vec3FromVec4(goalMatrix[1]);
	const glm::vec3 goalLeft = Vec3FromVec4(goalMatrix[0]);
	const glm::vec3 goalTip = goalBasePosition + (jiggleInfo.length * goalForward);

	boneMatrix = goalMatrix;

	JiggleData& data = _jiggleData[boneIndex];

	auto initialize = [&]()
	{
		data.Initialized = true;
		data.Bone = boneIndex;
		data.LastUpdate = transformInfo.Time;
		data.BasePos = goalBasePosition;
		data.BaseLastPos = goalBasePosition;
		data.BaseVel = glm::vec3{0};
		data.BaseAccel = glm::vec3{0};
		data.TipPos = goalTip;
		data.TipVel = glm::vec3{0};
		data.TipAccel = glm::vec3{0};
		data.LastLeft = glm::vec3{0};
		data.LastBoingPos = goalBasePosition;
		data.BoingDir = glm::vec3{0, 0, 1};
		data.BoingVelDir = glm::vec3{0};
		data.BoingSpeed = 0.0f;
		data.BoingTime = 0.0f;
	};

	if (!data.Initialized || data.Bone != boneIndex || transformInfo.Time - data.LastUpdate > 0.5f
		|| transformInfo.Time < data.LastUpdate)
	{
		initialize();
	}

	const float deltaT = std::clamp(transformInfo.Time - data.LastUpdate, 0.001f, 0.0333f);
	data.LastUpdate = transformInfo.Time;

	if (jiggleInfo.flags & (JIGGLE_IS_FLEXIBLE | JIGGLE_IS_RIGID))
	{
		data.TipAccel.z -= jiggleInfo.tipMass;

		if (jiggleInfo.flags & JIGGLE_IS_FLEXIBLE)
		{
			const glm::vec3 error = goalTip - data.TipPos;

			const glm::vec3 localError
			{
				glm::dot(goalLeft, error),
				glm::dot(goalUp, error),
				glm::dot(goalForward, error)
			};

			glm::vec3 localVel
			{
				glm::dot(goalLeft, data.TipVel),
				glm::dot(goalUp, data.TipVel),
				glm::dot(goalForward, data.TipVel)
			};

			const float yawAccel = jiggleInfo.yawStiffness * localError.x - jiggleInfo.yawDamping * localVel.x;
			const float pitchAccel = jiggleInfo.pitchStiffness * localError.y - jiggleInfo.pitchDamping * localVel.y;

			if (jiggleInfo.flags & JIGGLE_HAS_LENGTH_CONSTRAINT)
			{
				data.TipAccel += yawAccel * goalLeft + pitchAccel * goalUp;
			}
			else
			{
				const float alongAccel = jiggleInfo.alongStiffness * localError.z - jiggleInfo.alongDamping * localVel.z;
				data.TipAccel += yawAccel * goalLeft + pitchAccel * goalUp + alongAccel * goalForward;
			}
		}

		data.TipVel += data.TipAccel * deltaT;
		data.TipPos += data.TipVel * deltaT;
		data.TipAccel = glm::vec3{0};

		if (jiggleInfo.flags & (JIGGLE_HAS_YAW_CONSTRAINT | JIGGLE_HAS_PITCH_CONSTRAINT))
		{
			const glm::vec3 along = data.TipPos - goalBasePosition;

			const glm::vec3 localAlong
			{
				glm::dot(goalLeft, along),
				glm::dot(goalUp, along),
				glm::dot(goalForward, along)
			};

			glm::vec3 localVel
			{
				glm::dot(goalLeft, data.TipVel),
				glm::dot(goalUp, data.TipVel),
				glm::dot(goalForward, data.TipVel)
			};

			if (jiggleInfo.flags & JIGGLE_HAS_YAW_CONSTRAINT)
			{
				const float yawError = std::atan2(localAlong.x, localAlong.z);

				bool isAtLimit = false;
				float yaw = 0.0f;

				if (yawError < jiggleInfo.minYaw)
				{
					isAtLimit = true;
					yaw = jiggleInfo.minYaw;
				}
				else if (yawError > jiggleInfo.maxYaw)
				{
					isAtLimit = true;
					yaw = jiggleInfo.maxYaw;
				}

				if (isAtLimit)
				{
					const float sy = std::sin(yaw);
					const float cy = std::cos(yaw);

					const glm::mat4x4 yawMatrix = MatrixFromBasis(
						glm::vec3{cy, 0, -sy}, glm::vec3{0, 1, 0}, glm::vec3{sy, 0, cy});

					const glm::mat4x4 limitMatrix = goalMatrix * yawMatrix;
					const glm::vec3 limitLeft = Vec3FromVec4(limitMatrix[0]);
					const glm::vec3 limitUp = Vec3FromVec4(limitMatrix[1]);
					const glm::vec3 limitForward = Vec3FromVec4(limitMatrix[2]);
					const glm::vec3 limitAlong
					{
						glm::dot(limitLeft, along),
						glm::dot(limitUp, along),
						glm::dot(limitForward, along)
					};

					data.TipPos = goalBasePosition + limitAlong.y * limitUp + limitAlong.z * limitForward;
					data.TipVel = glm::vec3{0};

					localVel = glm::vec3{0};
				}
			}

			if (jiggleInfo.flags & JIGGLE_HAS_PITCH_CONSTRAINT)
			{
				const glm::vec3 along = data.TipPos - goalBasePosition;
				const float pitchError = std::atan2(
					glm::dot(goalUp, along), glm::dot(goalForward, along));

				bool isAtLimit = false;
				float pitch = 0.0f;

				if (pitchError < jiggleInfo.minPitch)
				{
					isAtLimit = true;
					pitch = jiggleInfo.minPitch;
				}
				else if (pitchError > jiggleInfo.maxPitch)
				{
					isAtLimit = true;
					pitch = jiggleInfo.maxPitch;
				}

				if (isAtLimit)
				{
					const float sp = std::sin(pitch);
					const float cp = std::cos(pitch);

					const glm::mat4x4 pitchMatrix = MatrixFromBasis(
						glm::vec3{1, 0, 0}, glm::vec3{0, cp, -sp}, glm::vec3{0, sp, cp});

					const glm::mat4x4 limitMatrix = goalMatrix * pitchMatrix;
					const glm::vec3 limitLeft = Vec3FromVec4(limitMatrix[0]);
					const glm::vec3 limitUp = Vec3FromVec4(limitMatrix[1]);
					const glm::vec3 limitForward = Vec3FromVec4(limitMatrix[2]);
					const glm::vec3 limitAlong
					{
						glm::dot(limitLeft, along),
						glm::dot(limitUp, along),
						glm::dot(limitForward, along)
					};

					data.TipPos = goalBasePosition + limitAlong.x * limitLeft + limitAlong.z * limitForward;
					data.TipVel = glm::vec3{0};
				}
			}
		}

		glm::vec3 forward = data.TipPos - goalBasePosition;
		const float forwardLength = glm::length(forward);

		if (forwardLength > 1e-8f)
		{
			forward /= forwardLength;
		}
		else
		{
			forward = goalForward;
		}

		if (jiggleInfo.flags & JIGGLE_HAS_ANGLE_CONSTRAINT)
		{
			const float dotValue = std::clamp(glm::dot(forward, goalForward), -1.0f, 1.0f);
			float angleBetween = std::acos(dotValue);

			if (dotValue < 0.0f)
			{
				angleBetween = 2.0f * Pi - angleBetween;
			}

			if (angleBetween > jiggleInfo.angleLimit)
			{
				const float maxBetween = jiggleInfo.length * std::sin(jiggleInfo.angleLimit);
				glm::vec3 delta = goalTip - data.TipPos;
				const float deltaLength = glm::length(delta);

				if (deltaLength > 1e-8f)
				{
					delta /= deltaLength;
				}

				data.TipPos = goalTip - maxBetween * delta;
				forward = data.TipPos - goalBasePosition;
				const float newLength = glm::length(forward);
				forward = newLength > 1e-8f ? forward / newLength : goalForward;
			}
		}

		if (jiggleInfo.flags & JIGGLE_HAS_LENGTH_CONSTRAINT)
		{
			data.TipPos = goalBasePosition + jiggleInfo.length * forward;
			data.TipVel -= glm::dot(data.TipVel, forward) * forward;
		}

		glm::vec3 left = glm::cross(goalUp, forward);
		const float leftLength = glm::length(left);

		if (leftLength > 1e-8f)
		{
			left /= leftLength;
		}

		if (glm::dot(left, data.LastLeft) < 0.0f)
		{
			left = -left;
		}

		data.LastLeft = left;

		const glm::vec3 up = glm::cross(forward, left);

		boneMatrix = MatrixFromBasis(left, up, forward, goalBasePosition);
	}

	if (jiggleInfo.flags & JIGGLE_HAS_BASE_SPRING)
	{
		data.BaseAccel.z -= jiggleInfo.baseMass;

		const glm::vec3 error = goalBasePosition - data.BasePos;
		data.BaseAccel += jiggleInfo.baseStiffness * error - jiggleInfo.baseDamping * data.BaseVel;

		data.BaseVel += data.BaseAccel * deltaT;
		data.BasePos += data.BaseVel * deltaT;
		data.BaseAccel = glm::vec3{0};

		glm::vec3 localError
		{
			glm::dot(goalLeft, data.BasePos - goalBasePosition),
			glm::dot(goalUp, data.BasePos - goalBasePosition),
			glm::dot(goalForward, data.BasePos - goalBasePosition)
		};

		const glm::vec3 localVel
		{
			glm::dot(goalLeft, data.BaseVel),
			glm::dot(goalUp, data.BaseVel),
			glm::dot(goalForward, data.BaseVel)
		};

		if (localError.x < jiggleInfo.baseMinLeft)
		{
			localError.x = jiggleInfo.baseMinLeft;
			data.BaseAccel -= jiggleInfo.baseLeftFriction * (localVel.y * goalUp + localVel.z * goalForward);
		}
		else if (localError.x > jiggleInfo.baseMaxLeft)
		{
			localError.x = jiggleInfo.baseMaxLeft;
			data.BaseAccel -= jiggleInfo.baseLeftFriction * (localVel.y * goalUp + localVel.z * goalForward);
		}

		if (localError.y < jiggleInfo.baseMinUp)
		{
			localError.y = jiggleInfo.baseMinUp;
			data.BaseAccel -= jiggleInfo.baseUpFriction * (localVel.x * goalLeft + localVel.z * goalForward);
		}
		else if (localError.y > jiggleInfo.baseMaxUp)
		{
			localError.y = jiggleInfo.baseMaxUp;
			data.BaseAccel -= jiggleInfo.baseUpFriction * (localVel.x * goalLeft + localVel.z * goalForward);
		}

		if (localError.z < jiggleInfo.baseMinForward)
		{
			localError.z = jiggleInfo.baseMinForward;
			data.BaseAccel -= jiggleInfo.baseForwardFriction * (localVel.x * goalLeft + localVel.y * goalUp);
		}
		else if (localError.z > jiggleInfo.baseMaxForward)
		{
			localError.z = jiggleInfo.baseMaxForward;
			data.BaseAccel -= jiggleInfo.baseForwardFriction * (localVel.x * goalLeft + localVel.y * goalUp);
		}

		data.BasePos = goalBasePosition + localError.x * goalLeft + localError.y * goalUp + localError.z * goalForward;
		data.BaseVel = (data.BasePos - data.BaseLastPos) / deltaT;
		data.BaseLastPos = data.BasePos;

		if (!(jiggleInfo.flags & (JIGGLE_IS_FLEXIBLE | JIGGLE_IS_RIGID)))
		{
			boneMatrix = goalMatrix;
		}

		boneMatrix[3] = glm::vec4{data.BasePos, 1.0f};
	}
	else if (jiggleInfo.flags & JIGGLE_IS_BOING)
	{
		glm::vec3 vel = goalBasePosition - data.LastBoingPos;
		data.LastBoingPos = goalBasePosition;

		float speed = glm::length(vel);
		const float velLength = speed;

		if (speed < 0.00001f)
		{
			vel = glm::vec3{0, 0, 1};
			speed = 0.0f;
		}
		else
		{
			vel /= velLength;
			speed /= deltaT;
		}

		data.BoingTime += deltaT;

		const float minSpeed = 5.0f;
		const float minReBoingTime = 0.5f;

		if ((speed > minSpeed || data.BoingSpeed > minSpeed) && data.BoingTime > minReBoingTime)
		{
			if (std::fabs(data.BoingSpeed - speed) > jiggleInfo.boingImpactSpeed
				|| glm::dot(vel, data.BoingVelDir) < jiggleInfo.boingImpactAngle)
			{
				data.BoingTime = 0.0f;
				data.BoingDir = -vel;
			}
		}

		data.BoingVelDir = vel;
		data.BoingSpeed = speed;

		float damping = 1.0f - (jiggleInfo.boingDampingRate * data.BoingTime);

		if (damping < 0.01f)
		{
			boneMatrix = goalMatrix;
		}
		else
		{
			damping *= damping;
			damping *= damping;

			const float flex = jiggleInfo.boingAmplitude * std::cos(jiggleInfo.boingFrequency * data.BoingTime) * damping;
			const float squash = 1.0f + flex;
			const float stretch = 1.0f - flex;

			const glm::mat4x4 boneBasis = MatrixFromBasis(goalLeft, goalUp, goalForward);

			glm::vec3 boingSide;

			if (std::fabs(data.BoingDir.x) < 0.9f)
			{
				boingSide = glm::cross(data.BoingDir, glm::vec3{1, 0, 0});
			}
			else
			{
				boingSide = glm::cross(data.BoingDir, glm::vec3{0, 0, 1});
			}

			const float sideLength = glm::length(boingSide);
			boingSide = sideLength > 1e-8f ? boingSide / sideLength : glm::vec3{1, 0, 0};

			const glm::vec3 boingOtherSide = glm::cross(data.BoingDir, boingSide);

			const glm::mat4x4 toBoing = MatrixFromBasis(boingSide, boingOtherSide, data.BoingDir);
			const glm::mat4x4 fromBoing = toBoing;
			const glm::mat4x4 inverseToBoing = glm::transpose(toBoing);

			glm::mat4x4 boingScale{1.0f};
			boingScale[0][0] = squash;
			boingScale[1][1] = squash;
			boingScale[2][2] = stretch;

			const glm::mat4x4 xfrm = inverseToBoing * boingScale * fromBoing;

			boneMatrix = boneBasis * xfrm;
			boneMatrix[3] = glm::vec4{goalBasePosition, 1.0f};
		}
	}
	else if (!(jiggleInfo.flags & (JIGGLE_IS_FLEXIBLE | JIGGLE_IS_RIGID)))
	{
		boneMatrix = goalMatrix;
	}

	return true;
}
}
