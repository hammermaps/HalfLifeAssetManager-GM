/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*
*	This product contains software technology licensed from Id
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc.
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/

#pragma once

#include <cstddef>
#include <cstdint>

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/gtc/packing.hpp>

/*
==============================================================================

STUDIO MODELS

Studio models are position independent, so the cache manager can move them.
==============================================================================
*/

enum
{
	MAXSTUDIOTRIANGLES = 20000,	// TODO: tune this
	MAXSTUDIOVERTS = 16384,		// PrimeXT limit
	MAXSTUDIOSEQUENCES = 2048,	// total animation sequences -- KSH incremented
	MAXSTUDIOSKINS = 256,		// total textures
	MAXSTUDIOSRCBONES = 512,		// bones allowed at source movement
	MAXSTUDIOBONES = 128,		// total bones actually used
	MAXSTUDIOMODELS = 256,		// sub-models per model
	MAXSTUDIOBODYPARTS = 32,
	MAXSTUDIOGROUPS = 16,
	MAXSTUDIOANIMATIONS = 2048,
	MAXSTUDIOMESHES = 1024,
	MAXSTUDIOEVENTS = 1024,
	MAXSTUDIOPIVOTS = 256,
	MAXSTUDIOCONTROLLERS = 32,
	MAXSTUDIOATTACHMENTS = 64,
	MAXSTUDIOPOSEPARAM = 24,
	STUDIO_VERSION = 10,

	/**
	*	Maximum length for the event options string.
	*/
	STUDIO_MAX_EVENT_OPTIONS_LENGTH = 64,

	/**
	*	@brief Number of axes that coordinate data operates on
	*
	*	3 linear axes and 3 rotation axes
	*/
	STUDIO_NUM_COORDINATE_AXES = 6,

	STUDIO_ATTACH_NUM_VECTORS = 3
};

/**
*	@brief Number of blends that a sequence can have
*	X and Y axis
*/
constexpr int SequenceBlendCount{2};
constexpr int ControllerCount{4};

constexpr int SequenceBlendXIndex{0};
constexpr int SequenceBlendYIndex{1};

constexpr int MaxBoneNameBytes{32};
constexpr int MaxAttachmentNameBytes{32};
constexpr int MaxTextureNameBytes{64};
constexpr int MaxModelNameBytes{64};

/**
*	@brief studiohdr_t::flags values
*	@see studiohdr_t::flags
*/
enum
{
	EF_ROCKET = 1,			//! leave a trail
	EF_GRENADE = 2,			//! leave a trail
	EF_GIB = 4,			//! leave a trail
	EF_ROTATE = 8,			//! rotate (bonus items)
	EF_TRACER = 16,			//! green split trail
	EF_ZOMGIB = 32,			//! small blood trail
	EF_TRACER2 = 64,			//! orange split trail + rotate
	EF_TRACER3 = 128,		//! purple trail
	EF_NOSHADELIGHT = 256,		//! No shade lighting
	EF_HITBOXCOLLISIONS = 512,		//! Use hitbox collisions
	EF_FORCESKYLIGHT = 1024,		//! Forces the model to be lit by skybox lighting
};

// header for demand loaded sequence group data
struct studioseqhdr_t
{
	int		id;
	int		version;

	char	name[64];
	int		length;
};

// bones
struct mstudiobone_t
{
	char	name[MaxBoneNameBytes];	// bone name for symbolic links
	int		parent;		// parent bone
	int		flags;		// ??
	int		bonecontroller[STUDIO_NUM_COORDINATE_AXES];	// bone controller index, -1 == none
	float	value[STUDIO_NUM_COORDINATE_AXES];	// default DoF values
	float	scale[STUDIO_NUM_COORDINATE_AXES];   // scale for delta DoF values
};

/**
*	@brief Per-vertex/perp-normal bone weights.
*
*	Xash3D FWGS extension, stored by the studio model when the header carries
*	StudioHasBoneWeights. Up to MaxStudioBoneWeights influences; unused entries
*	have bone == -1 so engines count influences as "bone[i] != -1".
*/
constexpr int MaxStudioBoneWeights{4};

struct mstudioboneweight_t
{
	std::uint8_t	weight[MaxStudioBoneWeights];
	std::int8_t		bone[MaxStudioBoneWeights];
};

static_assert(sizeof(mstudioboneweight_t) == 8, "Bone weight entries must be 8 bytes");

/**
*	@brief Extra per-bone data stored immediately after the bone array.
*
*	Xash3D FWGS extension, present when the header carries StudioHasBoneInfo.
*	poseToBone is the inverse bind pose (bone space to model space) used by the
*	engine to build its skinning matrices.
*/
struct mstudioboneinfo_t
{
	float		poseToBone[3][4];
	float		qAlignment[4];
	int			proctype;
	int			procindex;
	float		quat[4];
	int			reserved[10];
};

static_assert(sizeof(mstudioboneinfo_t) == 128, "Bone info entries must be 128 bytes");

/**
*	@brief Flags stored in studiohdr_t::flags for the Xash3D/PrimeXT extensions.
*/
enum
{
	STUDIO_HAS_BUMP = 1 << 16,		//! Load-time flag: model has bump/normal maps
	STUDIO_STATIC_PROP = 1 << 29,	//! Hint for the engine
	STUDIO_HAS_BONEINFO = 0x40000000,	//! Extra bone info (poseToBone) is present
	STUDIO_HAS_BONEWEIGHTS = static_cast<int>(0x80000000u),	//! Vertices have bone weights
};

//! Procedural bone types stored in mstudioboneinfo_t::proctype.
enum
{
	STUDIO_PROC_AXISINTERP = 1,
	STUDIO_PROC_QUATINTERP = 2,
	STUDIO_PROC_AIMATBONE = 3,
	STUDIO_PROC_AIMATATTACH = 4,
	STUDIO_PROC_JIGGLE = 5
};

//! Bone flags used by procedural and jiggle bones.
enum
{
	BONE_ALWAYS_PROCEDURAL = 0x0001,
	BONE_SCREEN_ALIGN_SPHERE = 0x0002,
	BONE_SCREEN_ALIGN_CYLINDER = 0x0004,
	BONE_JIGGLE_PROCEDURAL = 0x0008,
	BONE_FIXED_ALIGNMENT = 0x0010
};

enum
{
	JIGGLE_IS_FLEXIBLE = 0x01,
	JIGGLE_IS_RIGID = 0x02,
	JIGGLE_HAS_YAW_CONSTRAINT = 0x04,
	JIGGLE_HAS_PITCH_CONSTRAINT = 0x08,
	JIGGLE_HAS_ANGLE_CONSTRAINT = 0x10,
	JIGGLE_HAS_LENGTH_CONSTRAINT = 0x20,
	JIGGLE_HAS_BASE_SPRING = 0x40,
	JIGGLE_IS_BOING = 0x80
};

struct mstudioaxisinterpbone_t
{
	int			control;
	int			axis;
	glm::vec3	pos[6];
	glm::vec4	quat[6];
};

struct mstudioquatinterpinfo_t
{
	float		inv_tolerance;
	glm::vec4	trigger;
	glm::vec3	pos;
	glm::vec4	quat;
};

struct mstudioquatinterpbone_t
{
	int			control;
	int			numtriggers;
	int			triggerindex;
};

struct mstudioaimatbone_t
{
	int			parent;
	int			aim;
	glm::vec3	aimvector;
	glm::vec3	upvector;
	glm::vec3	basepos;
};

struct mstudiojigglebone_t
{
	int			flags;
	float		length;
	float		tipMass;
	float		yawStiffness;
	float		yawDamping;
	float		pitchStiffness;
	float		pitchDamping;
	float		alongStiffness;
	float		alongDamping;
	float		angleLimit;
	float		minYaw;
	float		maxYaw;
	float		yawFriction;
	float		yawBounce;
	float		minPitch;
	float		maxPitch;
	float		pitchFriction;
	float		pitchBounce;
	float		baseMass;
	float		baseStiffness;
	float		baseDamping;
	float		baseMinLeft;
	float		baseMaxLeft;
	float		baseLeftFriction;
	float		baseMinUp;
	float		baseMaxUp;
	float		baseUpFriction;
	float		baseMinForward;
	float		baseMaxForward;
	float		baseForwardFriction;
	float		boingImpactSpeed;
	float		boingImpactAngle;
	float		boingDampingRate;
	float		boingFrequency;
	float		boingAmplitude;
};

struct mstudioposeparamdesc_t
{
	char		name[32];
	int			flags;
	float		start;
	float		end;
	float		loop;
};

struct studiohdr2_t
{
	int			numposeparameters;
	int			poseparamindex;
	int			numikautoplaylocks;
	int			ikautoplaylockindex;
	int			numikchains;
	int			ikchainindex;
	int			keyvalueindex;
	int			keyvaluesize;
	int			numhitboxsets;
	int			hitboxsetindex;
	int			unused[6];
};

struct mstudioanimdesc_t
{
	char		label[32];
	float		fps;
	int			flags;
	int			numframes;
	int			nummovements;
	int			movementindex;
	int			numikrules;
	int			ikruleindex;
	int			unused[8];
};

struct mstudiomovement_t
{
	int			endframe;
	int			motionflags;
	float		v0;
	float		v1;
	float		angle;
	glm::vec3	vector;
	glm::vec3	position;
};

struct mstudioautolayer_t
{
	short		iSequence;
	short		iPose;
	int			flags;
	float		start;
	float		peak;
	float		tail;
	float		end;
};

enum
{
	STUDIO_AL_SPLINE = 0x0002,
	STUDIO_AL_XFADE = 0x0004,
	STUDIO_AL_NOBLEND = 0x0008,
	STUDIO_AL_LOCAL = 0x0010,
	STUDIO_AL_POSE = 0x0020
};

struct mstudioiklink_t
{
	int			bone;
	glm::vec3	kneeDir;
	glm::vec3	unused0;
};

struct mstudioikchain_t
{
	char		name[32];
	int			linktype;
	int			numlinks;
	int			linkindex;
};

struct mstudioiklock_t
{
	int			chain;
	float		flPosWeight;
	float		flLocalQWeight;
	int			flags;
	int			unused[4];
};

struct mstudioikerror_t
{
	float		scale[6];
	unsigned short offset[6];
};

struct mstudioikrule_t
{
	int			index;
	int			type;
	int			chain;
	int			bone;
	int			attachment;
	int			slot;
	float		height;
	float		radius;
	float		floor;
	glm::vec3	pos;
	glm::vec4	quat;
	int			ikerrorindex;
	int			iStart;
	float		start;
	float		peak;
	float		tail;
	float		end;
	float		contact;
	float		drop;
	float		top;
	int			unused[4];
};

enum
{
	IK_SELF = 1,
	IK_WORLD = 2,
	IK_GROUND = 3,
	IK_RELEASE = 4,
	IK_ATTACHMENT = 5,
	IK_UNLATCH = 6
};

struct mstudiohitboxset_t
{
	char		name[32];
	int			numhitboxes;
	int			hitboxindex;
};


// bone controllers
struct mstudiobonecontroller_t
{
	int		bone;	// -1 == 0
	int		type;	// X, Y, Z, XR, YR, ZR, M
	float	start;
	float	end;
	int		rest;	// byte index value at rest
	int		index;	// 0-3 user set controller, 4 mouth
};

// intersection boxes
struct mstudiobbox_t
{
	int			bone;
	int			group;			// intersection group
	glm::vec3	bbmin;		// bounding box
	glm::vec3	bbmax;
};

#if !defined( CACHE_USER ) && !defined( QUAKEDEF_H )
#define CACHE_USER
struct cache_user_t
{
	void* data;
};
#endif

//
// demand loaded sequence groups
//
struct mstudioseqgroup_t
{
	char	label[32];	// textual name
	char	name[64];	// file name
	int		unused1;    // was "cache"  - index pointer
	int		unused2;    // was "data" -  hack for group 0
};

// sequence descriptions
struct mstudioseqdesc_t
{
	char		label[32];	// sequence label

	float		fps;		// frames per second	
	int			flags;		// looping/non-looping flags

	int			activity;
	int			actweight;

	int			numevents;
	int			eventindex;

	int			numframes;	// number of frames per sequence

	int			numpivots;	// number of foot pivots
	int			pivotindex;

	int			motiontype;
	int			motionbone;
	glm::vec3	linearmovement;
	int			automoveposindex;
	int			automoveangleindex;

	glm::vec3	bbmin;		// per sequence bounding box
	glm::vec3	bbmax;

	int			numblends;
	int			animindex;		// mstudioanim_t pointer relative to start of sequence group data
								// [blend][bone][X, Y, Z, XR, YR, ZR]

	int			blendtype[SequenceBlendCount];	// X, Y, Z, XR, YR, ZR
	float		blendstart[SequenceBlendCount];	// starting value
	float		blendend[SequenceBlendCount];	// ending value
	int			blendparent;

	int			seqgroup;		// sequence group for demand loading

	int			entrynode;		// transition node at entry
	int			exitnode;		// transition node at exit
	int			nodeflags;		// transition rules

	int			nextseq;		// auto advancing sequences
};

// Xash3D / PrimeXT sequence description. Same size as the GoldSource layout
// below but several fields overlap with different meanings.
struct mstudioseqdescx_t
{
	char		label[32];
	float		fps;
	int			flags;
	int			activity;
	int			actweight;
	int			numevents;
	int			eventindex;
	int			numframes;
	int			weightlistindex;
	int			iklockindex;
	int			motiontype;
	int			posekeyindex;
	glm::vec3	linearmovement;
	int			autolayerindex;
	int			keyvalueindex;
	glm::vec3	bbmin;
	glm::vec3	bbmax;
	int			numblends;
	int			animindex;
	int			blendtype[SequenceBlendCount];
	float		blendstart[SequenceBlendCount];
	float		blendend[SequenceBlendCount];
	std::uint8_t groupsize[SequenceBlendCount];
	std::uint8_t numautolayers;
	std::uint8_t numiklocks;
	int			seqgroup;
	int			entrynode;
	int			exitnode;
	std::uint8_t nodeflags;
	std::uint8_t cycleposeindex;
	std::uint8_t fadeintime;
	std::uint8_t fadeouttime;
	int			animdescindex;
};

static_assert(sizeof(mstudioseqdescx_t) == 176, "PrimeXT sequence descriptions must be 176 bytes");

// events
struct mstudioevent_t
{
	int 	frame;
	int		event;
	int		type;
	char	options[STUDIO_MAX_EVENT_OPTIONS_LENGTH];
};

// pivots
struct mstudiopivot_t
{
	glm::vec3		org;	// pivot point
	int			start;
	int			end;
};

// attachment
struct mstudioattachment_t
{
	/**
	*	Name of this attachment. Unused in GoldSource.
	*/
	char name[MaxAttachmentNameBytes];

	/**
	*	Type of this attachment. Unused in GoldSource;
	*/
	int type;

	/**
	*	Index of the bone this is attached to.
	*/
	int bone;

	/**
	*	Offset from bone origin.
	*/
	glm::vec3 org;

	/**
	*	Directional vectors? Unused in GoldSource.
	*/
	glm::vec3 vectors[STUDIO_ATTACH_NUM_VECTORS];
};

struct mstudioanim_t
{
	unsigned short	offset[STUDIO_NUM_COORDINATE_AXES];
};

// animation frames
union mstudioanimvalue_t
{
	struct
	{
		std::uint8_t valid;
		std::uint8_t total;
	} num;
	short		value;
};

// body part index
struct mstudiobodyparts_t
{
	char	name[64];
	int		nummodels;
	int		base;
	int		modelindex; // index into models array
};

// skin info
struct mstudiotexture_t
{
	char	name[MaxTextureNameBytes];
	int		flags;
	int		width;
	int		height;
	int		index;
};


// skin families
// short	index[skinfamilies][skinref]

/**
*	@brief Animated texture extension (Xash3D FWGS).
*
*	A texture entry marked with STUDIO_NF_ANIMATED is driven by one of these
*	descriptors. The block lives at studiohdr_t::animextindex and is laid out as
*	[header][numanimated descriptors][per descriptor: int32 texture indices].
*/
enum
{
	MAXSTUDIOANIMTEXTURES = 256,	//! Total animated textures
	MAXSTUDIOANIMFRAMES = 32,		//! Frames per animated texture
	MAXSTUDIOANIMRATE = 1024,		//! Maximum playback rate (frames per second)
};

constexpr int IDANIMTEXHEADER{('A' << 24) + ('T' << 16) + ('A' << 8) + 'S'};	//! "SATA"
constexpr int STUDIO_ANIMTEX_VERSION{1};

struct mstudioanimatedtextureheader_t
{
	int		magic;		//! IDANIMTEXHEADER
	int		version;	//! STUDIO_ANIMTEX_VERSION
	int		numanimated;
};

struct mstudioanimatedtexture_t
{
	int		framerate;		//! Playback rate in frames per second, 1..MAXSTUDIOANIMRATE
	int		numframes;		//! Number of frames, 1..MAXSTUDIOANIMFRAMES
	int		frameoffset;	//! Offset to int32[numframes] texture indices, relative to the header
	int		textureindex;	//! Texture entry this animation drives (frames[0] must equal it)
	int		padding[4];		//! Reserved, must be zero
};

static_assert(sizeof(mstudioanimatedtexture_t) == 32, "Animated texture entries must be 32 bytes");

// studio models
struct mstudiomodel_t
{
	char	name[MaxModelNameBytes];

	int		type;

	float	boundingradius;

	int		nummesh;
	int		meshindex;

	int		numverts;		// number of unique vertices
	int		vertinfoindex;	// vertex bone info
	int		vertindex;		// vertex glm::vec3
	int		numnorms;		// number of unique surface normals
	int		norminfoindex;	// normal bone info
	int		normindex;		// normal glm::vec3

	// Xash3D: offsets to mstudioboneweight_t[numverts]/[numnorms] arrays.
	// In GoldSource these slots were "numgroups"/"groupindex" (deformation
	// groups), which the engine never used.
	int		blendvertinfoindex;
	int		blendnorminfoindex;

	bool HasBlendedVertices() const { return blendvertinfoindex != 0; }
	bool HasBlendedNormals() const { return blendnorminfoindex != 0; }
};


// glm::vec3	boundingbox[model][bone][2];	// complex intersection info


// meshes
struct mstudiomesh_t
{
	int		numtris;
	int		triindex;
	int		skinref;
	int		numnorms;		// per mesh normals
	int		normindex;		// normal glm::vec3
};

// triangles
#if 0
struct mstudiotrivert_t
{
	short	vertindex;		// index into vertex array
	short	normindex;		// index into normal array
	short	s, t;			// s,t position on skin
};
#endif

struct studiohdr_t
{
	int			id;
	int			version;

	char		name[64];
	int			length;

	glm::vec3	eyeposition;	// ideal eye position
	glm::vec3	min;			// ideal movement hull size
	glm::vec3	max;

	glm::vec3	bbmin;			// clipping bounding box
	glm::vec3	bbmax;

	int			flags;

	const	std::byte* GetData() const { return reinterpret_cast<const std::byte*>(this); }
	std::byte* GetData() { return reinterpret_cast<std::byte*>(this); }

	int			numbones;			// bones
	int			boneindex;

	const	mstudiobone_t* GetBones() const { return reinterpret_cast<const mstudiobone_t*>(GetData() + boneindex); }
	mstudiobone_t* GetBones() { return reinterpret_cast<mstudiobone_t*>(GetData() + boneindex); }

	const	mstudiobone_t* GetBone(const int iIndex) const { return GetBones() + iIndex; }
	mstudiobone_t* GetBone(const int iIndex) { return GetBones() + iIndex; }

	int			numbonecontrollers;		// bone controllers
	int			bonecontrollerindex;

	const	mstudiobonecontroller_t* GetBoneControllers() const { return reinterpret_cast<const mstudiobonecontroller_t*>(GetData() + bonecontrollerindex); }
	mstudiobonecontroller_t* GetBoneControllers() { return reinterpret_cast<mstudiobonecontroller_t*>(GetData() + bonecontrollerindex); }

	const	mstudiobonecontroller_t* GetBoneController(const int iIndex) const { return GetBoneControllers() + iIndex; }
	mstudiobonecontroller_t* GetBoneController(const int iIndex) { return GetBoneControllers() + iIndex; }

	int			numhitboxes;			// complex bounding boxes
	int			hitboxindex;

	const	mstudiobbox_t* GetHitBoxes() const { return reinterpret_cast<const mstudiobbox_t*>(GetData() + hitboxindex); }
	mstudiobbox_t* GetHitBoxes() { return reinterpret_cast<mstudiobbox_t*>(GetData() + hitboxindex); }

	const	mstudiobbox_t* GetHitBox(const int iIndex) const { return GetHitBoxes() + iIndex; }
	mstudiobbox_t* GetHitBox(const int iIndex) { return GetHitBoxes() + iIndex; }

	int			numseq;				// animation sequences
	int			seqindex;

	const	mstudioseqdesc_t* GetSequences() const { return reinterpret_cast<const mstudioseqdesc_t*>(GetData() + seqindex); }
	mstudioseqdesc_t* GetSequences() { return reinterpret_cast<mstudioseqdesc_t*>(GetData() + seqindex); }

	const	mstudioseqdesc_t* GetSequence(const int iIndex) const { return GetSequences() + iIndex; }
	mstudioseqdesc_t* GetSequence(const int iIndex) { return GetSequences() + iIndex; }

	int			numseqgroups;		// demand loaded sequences
	int			seqgroupindex;

	const	mstudioseqgroup_t* GetSequenceGroups() const { return reinterpret_cast<const mstudioseqgroup_t*>(GetData() + seqgroupindex); }
	mstudioseqgroup_t* GetSequenceGroups() { return reinterpret_cast<mstudioseqgroup_t*>(GetData() + seqgroupindex); }

	const	mstudioseqgroup_t* GetSequenceGroup(const int iIndex) const { return GetSequenceGroups() + iIndex; }
	mstudioseqgroup_t* GetSequenceGroup(const int iIndex) { return GetSequenceGroups() + iIndex; }

	int			numtextures;		// raw textures
	int			textureindex;
	int			texturedataindex;

	const	mstudiotexture_t* GetTextures() const { return reinterpret_cast<const mstudiotexture_t*>(GetData() + textureindex); }
	mstudiotexture_t* GetTextures() { return reinterpret_cast<mstudiotexture_t*>(GetData() + textureindex); }

	const	mstudiotexture_t* GetTexture(const int iIndex) const { return GetTextures() + iIndex; }
	mstudiotexture_t* GetTexture(const int iIndex) { return GetTextures() + iIndex; }

	int			numskinref;			// replaceable textures
	int			numskinfamilies;
	int			skinindex;

	const	short* GetSkins() const { return reinterpret_cast<const short*>(GetData() + skinindex); }
	short* GetSkins() { return reinterpret_cast<short*>(GetData() + skinindex); }

	const	short* GetSkin(const int iIndex) const { return GetSkins() + iIndex; }
	short* GetSkin(const int iIndex) { return GetSkins() + iIndex; }

	int			numbodyparts;
	int			bodypartindex;

	const	mstudiobodyparts_t* GetBodyparts() const { return reinterpret_cast<const mstudiobodyparts_t*>(GetData() + bodypartindex); }
	mstudiobodyparts_t* GetBodyparts() { return reinterpret_cast<mstudiobodyparts_t*>(GetData() + bodypartindex); }

	const	mstudiobodyparts_t* GetBodypart(const int iIndex) const { return GetBodyparts() + iIndex; }
	mstudiobodyparts_t* GetBodypart(const int iIndex) { return GetBodyparts() + iIndex; }

	int			numattachments;		// queryable attachable points
	int			attachmentindex;

	const	mstudioattachment_t* GetAttachments() const { return reinterpret_cast<const mstudioattachment_t*>(GetData() + attachmentindex); }
	mstudioattachment_t* GetAttachments() { return reinterpret_cast<mstudioattachment_t*>(GetData() + attachmentindex); }

	const	mstudioattachment_t* GetAttachment(const int iIndex) const { return GetAttachments() + iIndex; }
	mstudioattachment_t* GetAttachment(const int iIndex) { return GetAttachments() + iIndex; }

	//! Xash3D/PrimeXT: offset to studiohdr2_t (0 = none). Kept under the
	//! legacy GoldSource field name; Xash reuses this slot for studiohdr2index.
	int			soundtable;
	int			soundindex;
	int			soundgroups;
	//! Offset to the animated texture extension block (0 = none), was "soundgroupindex".
	int			animextindex;

	const studiohdr2_t* GetStudioHdr2() const
	{
		return soundtable > 0 && static_cast<std::size_t>(soundtable) < static_cast<std::size_t>(length)
			? reinterpret_cast<const studiohdr2_t*>(GetData() + soundtable)
			: nullptr;
	}

	const mstudioposeparamdesc_t* GetPoseParameters() const
	{
		const auto hdr2 = GetStudioHdr2();
		return hdr2 && hdr2->numposeparameters > 0 && hdr2->poseparamindex > 0
			? reinterpret_cast<const mstudioposeparamdesc_t*>(GetData() + hdr2->poseparamindex)
			: nullptr;
	}

	const mstudioikchain_t* GetIKChains() const
	{
		const auto hdr2 = GetStudioHdr2();
		return hdr2 && hdr2->numikchains > 0 && hdr2->ikchainindex > 0
			? reinterpret_cast<const mstudioikchain_t*>(GetData() + hdr2->ikchainindex)
			: nullptr;
	}

	const mstudioiklock_t* GetIKAutoplayLocks() const
	{
		const auto hdr2 = GetStudioHdr2();
		return hdr2 && hdr2->numikautoplaylocks > 0 && hdr2->ikautoplaylockindex > 0
			? reinterpret_cast<const mstudioiklock_t*>(GetData() + hdr2->ikautoplaylockindex)
			: nullptr;
	}

	const	mstudioanimatedtextureheader_t* GetAnimatedTextureHeader() const
	{
		return animextindex != 0
			? reinterpret_cast<const mstudioanimatedtextureheader_t*>(GetData() + animextindex)
			: nullptr;
	}

	const	mstudioanimatedtexture_t* GetAnimatedTextures() const
	{
		auto header = GetAnimatedTextureHeader();
		return header != nullptr
			? reinterpret_cast<const mstudioanimatedtexture_t*>(header + 1)
			: nullptr;
	}

	const	mstudioanimatedtexture_t* GetAnimatedTexture(const int iIndex) const
	{
		return GetAnimatedTextures() + iIndex;
	}

	const	int* GetAnimatedTextureFrames(const mstudioanimatedtexture_t& animatedTexture) const
	{
		return animatedTexture.numframes > 0
			? reinterpret_cast<const int*>(GetData() + animatedTexture.frameoffset)
			: nullptr;
	}

	int			numtransitions;		// animation node to animation node transition graph
	int			transitionindex;

	const	std::uint8_t* GetTransitions() const { return reinterpret_cast<const std::uint8_t*>(GetData() + attachmentindex); }
	std::uint8_t* GetTransitions() { return reinterpret_cast<std::uint8_t*>(GetData() + attachmentindex); }

	const	std::uint8_t* GetTransition(const int iIndex) const { return GetTransitions() + iIndex; }
	std::uint8_t* GetTransition(const int iIndex) { return GetTransitions() + iIndex; }
};

// lighting options (PrimeXT / Xash3D flag values)
enum
{
	STUDIO_NF_FLATSHADE = 0x0001,
	STUDIO_NF_CHROME = 0x0002,
	STUDIO_NF_FULLBRIGHT = 0x0004,
	STUDIO_NF_NOMIPS = 0x0008,			//! ignore mip-maps
	STUDIO_NF_ALPHATOCOVERAGE = 0x0010,	//! alpha-to-coverage instead of alpha blending
	STUDIO_NF_ADDITIVE = 0x0020,
	STUDIO_NF_MASKED = 0x0040,
	STUDIO_NF_NORMALMAP = 0x0080,
	STUDIO_NF_GLOSSMAP = 0x0100,
	STUDIO_NF_GLOSSPOWER = 0x0200,
	STUDIO_NF_LUMA = 0x0400,
	STUDIO_NF_SOLIDGEOM = 0x0800,		//! solid alpha-test geometry for collisions
	STUDIO_NF_TWOSIDE = 0x1000,			//! render mesh two-sided

	STUDIO_NF_NODRAW = 1 << 16,
	STUDIO_NF_NODLIGHT = 1 << 17,
	STUDIO_NF_NOSUNLIGHT = 1 << 18,

	STUDIO_NF_HAS_ALPHA = 1 << 20,
	STUDIO_NF_HAS_DETAIL = 1 << 21,

	//! Xash3D: this texture is driven by an animated texture descriptor.
	STUDIO_NF_ANIMATED = 0x01000000,
	STUDIO_NF_COLORMAP = 1 << 30,
	STUDIO_NF_UV_COORDS = 1 << 31,

	STUDIO_NF_HEIGHTMAP = 0x2000,
	STUDIO_NF_RENDER_FLAGS = STUDIO_NF_CHROME | STUDIO_NF_ADDITIVE | STUDIO_NF_MASKED | STUDIO_NF_FULLBRIGHT
};

// motion flags
enum
{
	STUDIO_X = 0x0001,
	STUDIO_Y = 0x0002,
	STUDIO_Z = 0x0004,
	STUDIO_XR = 0x0008,
	STUDIO_YR = 0x0010,
	STUDIO_ZR = 0x0020,
	STUDIO_LX = 0x0040,
	STUDIO_LY = 0x0080,
	STUDIO_LZ = 0x0100,
	STUDIO_AX = 0x0200,
	STUDIO_AY = 0x0400,
	STUDIO_AZ = 0x0800,
	STUDIO_AXR = 0x1000,
	STUDIO_AYR = 0x2000,
	STUDIO_AZR = 0x4000,
	STUDIO_BONECONTROLLER_TYPES = STUDIO_X | STUDIO_Y | STUDIO_Z | STUDIO_XR | STUDIO_YR | STUDIO_ZR,
	STUDIO_TYPES = 0x7FFF,
	STUDIO_CONTROL_FIRST = STUDIO_X,
	STUDIO_CONTROL_LAST = STUDIO_AZR,
	STUDIO_RLOOP = 0x8000	// controller that wraps shortest distance
};

// sequence flags
enum
{
	STUDIO_LOOPING = 0x0001,
	STUDIO_DELTA = 0x0004,
	STUDIO_AUTOPLAY = 0x0008,
	STUDIO_POST = 0x0010,
	STUDIO_BLENDPOSE = 0x0040,
	STUDIO_CYCLEPOSE = 0x0080,
	STUDIO_REALTIME = 0x0100,
	STUDIO_LOCAL = 0x0200,
	STUDIO_IKRULES = 0x0800,
	STUDIO_ACTIVITY = 0x1000,
	STUDIO_WORLD = 0x4000
};

// bone flags
enum
{
	STUDIO_HAS_NORMALS = 0x0001,
	STUDIO_HAS_VERTICES = 0x0002,
	STUDIO_HAS_BBOX = 0x0004,
	STUDIO_HAS_CHROME = 0x0008	// if any of the textures have chrome on them
};

//Constants
enum
{
	STUDIO_MAX_CONTROLLERS = 4,
	STUDIO_MOUTH_CONTROLLER = 4,
	STUDIO_MAX_BLENDERS = 2
};

#define RAD_TO_STUDIO		(32768.0/M_PI)
#define STUDIO_TO_RAD		(M_PI/32768.0)

// PrimeXT can store texture coordinates as IEEE half floats packed into the
// two 16-bit triangle command fields when STUDIO_NF_UV_COORDS is set.
inline float StudioHalfToFloat(short value)
{
	return glm::unpackHalf1x16(static_cast<std::uint16_t>(value));
}

inline short StudioFloatToHalf(float value)
{
	return static_cast<short>(glm::packHalf1x16(value));
}

/**
*	Id for studio headers (main and texture headers)
*/
#define STUDIOMDL_HDR_ID "IDST"

/**
*	Id for studio sequence groups
*/
#define STUDIOMDL_SEQ_ID "IDSQ"
